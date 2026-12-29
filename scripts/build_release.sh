#!/usr/bin/env bash
# Build one release executable from a clean tree. Packaging and systemd tests run on the host.
set -euo pipefail
profile=${1:?usage: build_release.sh integrated|full|minimal OUTPUT_DIR}
case "$profile" in integrated|full|minimal) ;; *) exit 2 ;; esac
mkdir -p "${2:?pass an output directory}"
out=$(cd "$2" && pwd)
sources=(xmake.lua xmake scripts src conf gateway tests benchmarks/pace_proxy.cpp)

work=$(mktemp -d "${TMPDIR:-/tmp}/pacend-release.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
tar cf - "${sources[@]}" | tar xf - -C "$work"
cd "$work"
export XMAKE_PKG_INSTALLDIR="$work/packages"

if [[ $(uname -s) == Linux ]]; then
    bash scripts/build_linux_release.sh "$profile" "$out"
elif [[ $(uname -s) == FreeBSD ]]; then
    bash scripts/build_release_binary.sh "$profile" "$out"
elif [[ $(uname -s) == Darwin ]]; then
    # Both the compiler and external build systems (OpenSSL, LuaJIT) need the target.
    # Do not reuse static libraries previously compiled against the host's deployment target.
    export MACOSX_DEPLOYMENT_TARGET=12.0
    if [[ $profile == minimal ]]; then export MACOSX_DEPLOYMENT_TARGET=11.0; fi
    bash scripts/build_release_binary.sh "$profile" "$out" --target_minver="$MACOSX_DEPLOYMENT_TARGET"
else
    echo "Unsupported build OS" >&2
    exit 2
fi
