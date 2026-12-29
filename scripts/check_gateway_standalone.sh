#!/bin/sh
# Build from a clean source subset against the published library and public headers.
set -eu
case "${1:-}" in minimal|full) ;; *) echo "usage: $0 minimal|full NEW_DIRECTORY" >&2; exit 2;; esac
out=${2:?pass a new directory}
profile=$1
shift 2
mkdir "$out"
mkdir "$out/src"
cp xmake.lua "$out/"
cp -R src/gateway "$out/src/"
cp -R gateway "$out/"
cd "$out"
# Keep xmake 3.1.2 from selecting the parent PACEND project in a nested build.
xmake f -P . -y -m release --gateway_profile="$profile" "$@"
xmake build -P . -y -j "${JOBS:-4}" pacend
xmake test -P .
