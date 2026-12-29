#!/usr/bin/env bash
# Build one release executable from a clean tree. Packaging and systemd tests run on the host.
set -euo pipefail
profile=${1:?usage: build_release.sh integrated|full|minimal OUTPUT_DIR}
case "$profile" in integrated|full|minimal) ;; *) exit 2 ;; esac
mkdir -p "${2:?pass an output directory}"
out=$(cd "$2" && pwd)
sources=(xmake.lua xmake scripts src conf gateway tests benchmarks/pace_proxy.cpp)

if [[ $(uname -s) == Linux ]]; then
    # GCC Toolset 14 on AlmaLinux 8 keeps both glibc and libstdc++ requirements low.
    case $(uname -m) in
        aarch64) image=quay.io/pypa/manylinux_2_28_aarch64@sha256:26d6f1dc5123defd732bff3c3684b6b641176f73f1fedd14bf232193169de671 ;;
        x86_64) image=quay.io/pypa/manylinux_2_28_x86_64@sha256:277f0f39fe27975b3e40beaab66f459089f574bd0429b84baa319052a9fada8a ;;
        *) echo "Unsupported Linux architecture" >&2; exit 2 ;;
    esac
    tar cf - "${sources[@]}" | "${CONTAINER_ENGINE:-docker}" run --rm -i -w /src -v "$out:/out" \
        -e XMAKE_ROOT=y -e JOBS="${JOBS:-4}" "$image" bash -ec '
            tar xf -
            test "$(getconf GNU_LIBC_VERSION)" = "glibc 2.28"
            dnf -y --setopt=install_weak_deps=False install perl-core ninja-build
            # EL8 ships a C-only void* conversion in ip6t_get_target, included by PACE.
            # Apply an explicit byte offset and cast only in this disposable image.
            header=linux/netfilter_ipv6/ip6_tables.h
            mkdir -p /usr/local/include/linux/netfilter_ipv6
            sed "s/return (void \*)e + e->target_offset;/return (struct xt_entry_target *)((char *)e + e->target_offset);/" \
                "/usr/include/$header" > "/usr/local/include/$header"
            curl -fsSL --retry 3 -o xmake.tar.gz https://github.com/xmake-io/xmake/releases/download/v3.1.2/xmake-v3.1.2.tar.gz
            echo "0e068e76c66dddd87573a31b77f37c8c4ebe7d50b0fb48d507dcb902c77e6cc4  xmake.tar.gz" | sha256sum -c -
            tar xzf xmake.tar.gz
            (cd xmake-3.1.2 && ./configure --prefix=/usr/local && make -j"$JOBS" && make install)
            bash scripts/build_release_binary.sh "$1" /out
            if [[ $1 == integrated ]]; then
                python3 -B tests/integration.py /out/pacend
            fi
        ' bash "$profile"
elif [[ $(uname -s) == Darwin ]]; then
    work=$(mktemp -d "${TMPDIR:-/tmp}/pacend-macos.XXXXXXXX")
    trap 'rm -rf "$work"' EXIT
    tar cf - "${sources[@]}" | tar xf - -C "$work"
    cd "$work"
    # Both the compiler and external build systems (OpenSSL, LuaJIT) need the target.
    # Do not reuse static libraries previously compiled against the host's deployment target.
    export XMAKE_PKG_INSTALLDIR="$work/packages"
    export MACOSX_DEPLOYMENT_TARGET=12.0
    if [[ $profile == minimal ]]; then export MACOSX_DEPLOYMENT_TARGET=11.0; fi
    bash scripts/build_release_binary.sh "$profile" "$out" --target_minver="$MACOSX_DEPLOYMENT_TARGET"
else
    echo "Unsupported build OS" >&2
    exit 2
fi
