#!/usr/bin/env bash
set -euo pipefail

if ! command -v uvx >/dev/null 2>&1; then
    echo "error: uvx not found in PATH (install uv to regenerate GLAD)" >&2
    exit 1
fi

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

uvx --from glad2 glad \
    --api=gl:core=4.5 \
    --extensions= \
    --out-path="$tmp" \
    c --loader

cp "$tmp/include/glad/gl.h" "$root/src/engine/glad/gl.h"
cp "$tmp/src/gl.c" "$root/src/engine/glad/gl.c"
