#!/bin/sh
# Adapted from PACE v1.4.1 (MIT, see gateway/licenses/pace.txt).
# From the project root. All arguments after the output directory describe
# the intended build, independently of the metadata reported by the binary.
set -eu
binary=${1:?pass a pacend executable}
out=${2:?pass the output directory}
shift 2
archive=$("${PYTHON:-python3}" -B scripts/package_gateway.py "$binary" --output "$out")
name=$(basename "$archive")
(
    cd "$out"
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum -c "$name.sha256"
    else
        shasum -a 256 -c "$name.sha256"
    fi
)
unpacked=$(mktemp -d "${TMPDIR:-/tmp}/pacend-test.XXXXXX")
trap 'rm -rf "$unpacked"' EXIT
tar -xzf "$archive" -C "$unpacked"
bundle="$unpacked/${name%.tar.gz}"
"$bundle/pacend" check -c "$bundle/pace.toml"
"$bundle/pacend" check -c "$bundle/static.toml"
"${PYTHON:-python3}" -B tests/gateway/pacend.py "$bundle/pacend" --bundle "$bundle" "$@"
