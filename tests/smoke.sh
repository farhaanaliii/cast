#!/usr/bin/env bash
set -euo pipefail

cast_bin="${1:?usage: smoke.sh <path-to-cast>}"
cast_bin="$(cd "$(dirname "$cast_bin")" && pwd)/$(basename "$cast_bin")"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

cd "$work"
"$cast_bin" new hello --c
cd hello
"$cast_bin" build
run_output="$("$cast_bin" run)"
grep -q "Hello, World!" <<<"$run_output"
info_output="$("$cast_bin" info --json)"
grep -q '"package_name": "hello"' <<<"$info_output"
echo "smoke ok"
