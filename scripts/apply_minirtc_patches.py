#!/usr/bin/env python3
"""Apply the CrossDesk patch queue to the pinned MiniRTC submodule.

The MiniRTC submodule points at upstream. Connectivity extensions that cannot
be upstreamed live in deps/patches/minirtc and are applied after checkout, so
every build target compiles the same reviewed source.
"""

import argparse
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
SUBMODULE = ROOT / "deps" / "submodules" / "minirtc"
PATCH_DIR = ROOT / "deps" / "patches" / "minirtc"


def git_apply(patch: pathlib.Path, extra: list[str]) -> subprocess.CompletedProcess:
    # The queue must apply byte-for-byte; a Windows checkout can otherwise add
    # CRLF and change the libnice patch digest verified by xmake.
    data = patch.read_bytes()
    if b"\r\n" in data:
        patch.write_bytes(data.replace(b"\r\n", b"\n"))
    return subprocess.run(
        [
            "git",
            "-C",
            str(SUBMODULE),
            "apply",
            "--whitespace=nowarn",
            *extra,
            str(patch),
        ],
        capture_output=True,
        text=True,
    )


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--check",
        action="store_true",
        help="verify that every patch applies without changing files",
    )
    args = parser.parse_args()

    if not (SUBMODULE / ".git").exists():
        print(f"MiniRTC submodule is not initialized: {SUBMODULE}", file=sys.stderr)
        return 1

    patches = sorted(PATCH_DIR.glob("*.patch"))
    if not patches:
        print(f"No MiniRTC patches found in {PATCH_DIR}", file=sys.stderr)
        return 1

    for patch in patches:
        if git_apply(patch, ["--reverse", "--check"]).returncode == 0:
            print(f"already applied: {patch.name}")
            continue
        result = git_apply(patch, ["--check"] if args.check else [])
        if result.returncode != 0:
            print(f"failed to apply {patch.name}:\n{result.stderr}", file=sys.stderr)
            return 1
        print(f"{'verified' if args.check else 'applied'}: {patch.name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
