#!/bin/sh
# Adapted from PACE v1.4.1 (MIT, see gateway/licenses/pace.txt).
# From the project root. All arguments after the output directory describe
# the intended build, independently of the metadata reported by the binary.
set -eu
binary=${1:?pass a pacend or paced executable}
out=${2:?pass the output directory}
shift 2
profile=
if [ "${1:-}" = --profile ]; then
    profile=${2:?pass the expected profile}
    shift 2
fi
archive=$("${PYTHON:-python3}" -B scripts/package_gateway.py "$binary" --output "$out" ${profile:+--profile="$profile"})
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
program=${name%%-*}
"$bundle/$program" check -c "$bundle/pace.toml"
"$bundle/$program" check -c "$bundle/static.toml"
if [ "$program" = pacend ]; then
    "$bundle/nginx" -t -p "$bundle/conf" -c nginx.conf
    "$bundle/openresty" -t -p "$bundle/conf" -c openresty.conf
    for suite in compat integration directives files fastcgi; do
        "${PYTHON:-python3}" -B "tests/$suite.py" "$bundle/pacend"
    done
fi
"${PYTHON:-python3}" -B tests/gateway/pacend.py "$bundle/$program" --bundle "$bundle" "$@"
