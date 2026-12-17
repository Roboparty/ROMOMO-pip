#!/bin/sh
# SPDX-License-Identifier: GPL-3.0
# Thin POSIX wrapper around scripts/prepare.py.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
if command -v python3 >/dev/null 2>&1; then
    exec python3 "$root/scripts/prepare.py" "$@"
elif command -v python >/dev/null 2>&1; then
    exec python "$root/scripts/prepare.py" "$@"
else
    echo "python3/python not found; install Python 3.10+ first" >&2
    exit 1
fi
