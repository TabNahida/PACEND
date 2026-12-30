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
if command -v cygpath >/dev/null 2>&1; then
    archive=$(cygpath -u "$(printf '%s' "$archive" | tr -d '\r')")
fi
name=$(basename "$archive")
(
    cd "$out"
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum -c "$name.sha256"
    elif command -v sha256 >/dev/null 2>&1; then
        sha256 -c "$(cut -d ' ' -f 1 "$name.sha256")" "$name"
    else
        shasum -a 256 -c "$name.sha256"
    fi
)
unpacked=$(mktemp -d "${TMPDIR:-/tmp}/pacend-test.XXXXXX")
trap 'rm -rf "$unpacked"' EXIT
program=${name%%-*}
case "$name" in
    *.zip)
        "${PYTHON:-python3}" -m zipfile -e "$archive" "$unpacked"
        bundle="$unpacked/${name%.zip}"
        program="$program.exe"
        ;;
    *.tar.gz)
        tar -xzf "$archive" -C "$unpacked"
        bundle="$unpacked/${name%.tar.gz}"
        ;;
    *) exit 2 ;;
esac
"$bundle/$program" check -c "$bundle/pace.toml"
"$bundle/$program" check -c "$bundle/static.toml"
if [ "$program" = pacend ]; then
    "$bundle/nginx" -t -p "$bundle/conf" -c nginx.conf
    "$bundle/openresty" -t -p "$bundle/conf" -c openresty.conf
    for suite in compat integration directives files fastcgi; do
        "${PYTHON:-python3}" -B "tests/$suite.py" "$bundle/pacend"
    done
    if [ "$(uname -s)" = Linux ]; then
        "${PYTHON:-python3}" -B tests/tls.py "$bundle/pacend" --skip-curl
    fi
fi
"${PYTHON:-python3}" -B tests/gateway/pacend.py "$bundle/$program" --bundle "$bundle" "$@"
