#!/bin/sh
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
destination=${1:-"$root/build/github-source"}
if [ -e "$destination" ]; then
    printf 'Destination already exists: %s\n' "$destination" >&2
    exit 1
fi

archive=$(mktemp)
trap 'rm -f "$archive"' EXIT HUP INT TERM
tar -C "$root" \
    --exclude='*.pdb' --exclude='*.o' --exclude='*.a' \
    --exclude='*.elf' --exclude='*.hex' --exclude='*.eep' \
    --exclude='*.map' --exclude='experiments/redboard/captures' \
    -cf "$archive" \
    .github .gitignore CMakeLists.txt CONTRIBUTING.md LICENSE README.md \
    benchmarks docs examples experiments include sim src tests tools
mkdir -p "$destination"
tar -C "$destination" -xf "$archive"
git -C "$destination" init -q
git -C "$destination" add -A
git -C "$destination" diff --cached --check
printf 'GitHub source tree staged at: %s\n' "$destination"
