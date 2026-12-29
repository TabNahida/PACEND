#!/bin/sh
set -eu
here=$(dirname "$0")/gateway_profiles
work=$(mktemp -d "${TMPDIR:-/tmp}/pacend-matrix.XXXXXX")
trap 'rm -rf "$work"' EXIT
go build -pgo=off -o "$work/traffic" "$here/traffic.go"
python3 -B "$here/matrix.py" "$work/traffic" "$@"
