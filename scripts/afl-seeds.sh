#!/usr/bin/env bash
# Prepare AFL++ seed corpus for a fuzz case: copy test/corpus/<case>/ if
# present, otherwise generate deterministic 1/16/64/256-byte fallback seeds.

set -euo pipefail

if [ "$#" -ne 2 ]; then
    echo "usage: $0 <case> <dst_dir>" >&2
    exit 2
fi

case_name="$1"
dst="$2"
corpus="test/corpus/$case_name"

mkdir -p "$dst"

if [ -d "$corpus" ] && [ -n "$(ls -A "$corpus" 2>/dev/null)" ]; then
    cp -f "$corpus"/* "$dst"/
    exit 0
fi

if [ -n "$(ls -A "$dst" 2>/dev/null)" ]; then
    exit 0
fi

gen_seed() {
    local name="$1" len="$2" init="$3" mul="$4" add="$5"
    LC_ALL=C awk -v len="$len" -v s="$init" -v mul="$mul" -v add="$add" \
        'BEGIN { for (i = 0; i < len; ++i) { s = (s * mul + add) % 256; printf "%c", s } }' \
        > "$dst/$name"
}

printf '\0' > "$dst/seed_0"
gen_seed seed_16  16  1   73 41
gen_seed seed_64  64  7  109 19
gen_seed seed_256 256 13 197 53
