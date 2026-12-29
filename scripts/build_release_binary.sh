#!/usr/bin/env bash
# Invoked inside the isolated build environment by build_release.sh.
set -euo pipefail
profile=$1
out=$2
shift 2
if [[ $profile == integrated ]]; then
    xmake f -y -m release --gateway_profile=integrated --nginx_compat=y --lua=y "$@"
    xmake build -j"${JOBS:-4}" -y
    xmake test
    binary=$(find build -type f -name pacend)
else
    scripts/check_gateway_standalone.sh "$profile" standalone "$@"
    binary=$(find standalone/build -type f -name paced)
fi
test -x "$binary"
install -m 755 "$binary" "$out/"
