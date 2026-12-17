#!/bin/sh
# SPDX-License-Identifier: GPL-3.0
# Apply portability patches to the pinned roboparty_motors submodule.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
sub="$root/roboparty_motors"

if [ ! -f "$sub/CMakeLists.txt" ]; then
    echo "missing submodule: run 'git submodule update --init --recursive'" >&2
    exit 1
fi

if [ ! -f "$sub/src/protocol/motors_frame.h" ]; then
    git -C "$sub" apply --whitespace=nowarn "$root/patches/0001-portability.patch"
    echo "applied 0001-portability.patch"
else
    echo "roboparty_motors: 0001 already applied"
fi

if ! grep -q "MOTORS_PORTABLE_BUILD" "$sub/CMakeLists.txt"; then
    git -C "$sub" apply --whitespace=nowarn "$root/patches/0002-portable-build.patch"
    echo "applied 0002-portable-build.patch"
else
    echo "roboparty_motors: 0002 already applied"
fi
