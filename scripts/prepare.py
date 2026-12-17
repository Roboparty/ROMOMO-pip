#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0
"""Apply portability patches to the pinned roboparty_motors submodule.

Cross-platform counterpart of scripts/prepare.sh.  Patches are applied in
filename order and are idempotent: already-applied patches are detected with
`git apply --reverse --check`.  If a direct apply fails because upstream context
shifted, a 3-way merge is attempted before failing with a clear message.
"""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path


def run_git(sub: Path, *args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        ["git", "-C", str(sub), *args],
        capture_output=True,
        text=True,
        check=False,
    )


def main() -> int:
    root = Path(__file__).resolve().parent.parent
    sub = root / "roboparty_motors"
    patches_dir = root / "patches"

    if not (sub / "CMakeLists.txt").is_file():
        print(
            "missing submodule: run 'git submodule update --init --recursive'",
            file=sys.stderr,
        )
        return 1

    probe = run_git(sub, "rev-parse", "--git-dir")
    if probe.returncode != 0:
        print(
            "roboparty_motors is not a git checkout; cannot manage patches safely",
            file=sys.stderr,
        )
        return 1

    status = run_git(sub, "status", "--porcelain")
    was_clean = status.returncode == 0 and not status.stdout.strip()

    def rollback_if_clean() -> None:
        if was_clean:
            run_git(sub, "reset", "--hard", "HEAD")
            run_git(sub, "clean", "-fd")

    for patch in sorted(patches_dir.glob("*.patch")):
        name = patch.name

        if run_git(sub, "apply", "--reverse", "--check", str(patch)).returncode == 0:
            print(f"already applied: {name}")
            continue

        if run_git(sub, "apply", "--check", str(patch)).returncode == 0:
            applied = run_git(sub, "apply", "--whitespace=nowarn", str(patch))
            if applied.returncode == 0:
                print(f"applied: {name}")
                continue

        print(f"direct apply failed for {name}; trying 3-way merge...", file=sys.stderr)
        merged = run_git(sub, "apply", "--3way", "--whitespace=nowarn", str(patch))
        conflicts = run_git(sub, "ls-files", "-u")
        if merged.returncode == 0 and not conflicts.stdout.strip():
            run_git(sub, "reset", "-q")
            print(f"applied (3-way): {name}")
            continue

        rollback_if_clean()
        print(f"ERROR: failed to apply {name}.", file=sys.stderr)
        print(
            "roboparty_motors may have changed; refresh patches in patches/ and retry.",
            file=sys.stderr,
        )
        return 1

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
