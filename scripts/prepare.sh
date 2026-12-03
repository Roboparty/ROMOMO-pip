#!/bin/sh
# SPDX-License-Identifier: GPL-3.0
# Apply the portability patch to the pinned roboparty_motors submodule.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
sub="$root/roboparty_motors"
patch="$root/patches/0001-portability.patch"

if [ ! -f "$sub/CMakeLists.txt" ]; then
    echo "missing submodule: run 'git submodule update --init --recursive'" >&2
    exit 1
fi

if [ -f "$sub/src/protocol/motors_frame.h" ]; then
    echo "roboparty_motors already patched"
    exit 0
fi

git -C "$sub" apply --whitespace=nowarn "$patch"
echo "applied $(basename "$patch")"
