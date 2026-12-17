#!/bin/sh
# SPDX-License-Identifier: GPL-3.0
# Apply portability patches to the pinned roboparty_motors submodule.
#
# Patches are deliberately split by concern so an upstream update only affects
# the specific patch whose context changed.  Each patch is applied in filename
# order and is idempotent: an already-applied patch is detected with
# `git apply --reverse --check`.  If a direct apply fails due to upstream line
# shifts, a 3-way merge is attempted before giving up with a clear message.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
sub="$root/roboparty_motors"
patches_dir="$root/patches"

if [ ! -f "$sub/CMakeLists.txt" ]; then
    echo "missing submodule: run 'git submodule update --init --recursive'" >&2
    exit 1
fi

if ! git -C "$sub" rev-parse --git-dir >/dev/null 2>&1; then
    echo "roboparty_motors is not a git checkout; cannot manage patches safely" >&2
    exit 1
fi

was_clean=0
if [ -z "$(git -C "$sub" status --porcelain)" ]; then
    was_clean=1
fi

rollback_if_clean() {
    if [ "$was_clean" = "1" ]; then
        git -C "$sub" reset --hard HEAD >/dev/null 2>&1 || true
        git -C "$sub" clean -fd >/dev/null 2>&1 || true
    fi
}

for patch in "$patches_dir"/*.patch; do
    [ -e "$patch" ] || continue
    name=${patch##*/}

    if git -C "$sub" apply --reverse --check "$patch" >/dev/null 2>&1; then
        echo "already applied: $name"
        continue
    fi

    if git -C "$sub" apply --check "$patch" >/dev/null 2>&1; then
        git -C "$sub" apply --whitespace=nowarn "$patch"
        echo "applied: $name"
        continue
    fi

    echo "direct apply failed for $name; trying 3-way merge..." >&2
    if git -C "$sub" apply --3way --whitespace=nowarn "$patch" >/dev/null 2>&1 \
       && [ -z "$(git -C "$sub" ls-files -u)" ]; then
        git -C "$sub" reset -q >/dev/null 2>&1 || true
        echo "applied (3-way): $name"
        continue
    fi

    rollback_if_clean
    echo "ERROR: failed to apply $name." >&2
    echo "roboparty_motors may have changed; refresh patches in patches/ and retry." >&2
    exit 1
done
