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
"$cast_bin" run | grep -q "Hello, World!"
"$cast_bin" info --json | grep -q '"package_name": "hello"'
echo "smoke ok"
