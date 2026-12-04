#!/usr/bin/env python3
"""Stage build artifacts as stable CrossDesk release assets.

The build workflows upload native artifacts with platform-specific names.
This script collects them from a staging directory, renames them to the
documented CrossDesk-v<version>-<platform> scheme, generates version.json and
SHA256SUMS, and fails when a required platform is missing.
"""

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import sys

SCRIPT_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(SCRIPT_DIR))

from github_update_manifest import collect_downloads, generate  # noqa: E402


PLATFORM_NAMES = {
    "darwin-x64": "macos-x64",
    "darwin-arm64": "macos-arm64",
    "win32-x64": "windows-x64",
    "linux-x64": "linux-x64",
    "linux-arm64": "linux-arm64",
}


def require(matches, description):
    matches = sorted(matches)
    if not matches:
        raise SystemExit(f"Missing release artifact: {description}")
    return matches[0]


def copy(source, output, name):
    target = output / name
    shutil.copyfile(source, target)
    print(f"{source} -> {target.name}")


def digest(path):
    hasher = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(65536), b""):
            hasher.update(chunk)
    return hasher.hexdigest()


def stage(staging, output, repo_root, tag, release_json, repository):
    version = tag.removeprefix("custom-v")
    cli = json.loads((repo_root / "apps/cli/package.json").read_text())
    mcp = json.loads((repo_root / "apps/mcp/package.json").read_text())
    platforms = json.loads((repo_root / "apps/cli/npm/platforms.json").read_text())

    copy(require(staging.rglob(f"crossdesk-win-x64-v{version}.exe"),
                 "Windows installer"), output,
         f"CrossDesk-v{version}-windows-x64-setup.exe")
    copy(require(staging.rglob(f"crossdesk-win-x64-portable-v{version}.zip"),
                 "Windows portable"), output,
         f"CrossDesk-v{version}-windows-x64-portable.zip")
    macos_x64 = sorted(staging.rglob(f"crossdesk-macos-x64-v{version}.pkg"))
    if macos_x64:
        copy(macos_x64[0], output, f"CrossDesk-v{version}-macos-x64.pkg")
    else:
        print("warning: macOS x64 package is unavailable; publishing without it")
    macos_arm64 = sorted(staging.rglob(f"crossdesk-macos-arm64-v{version}.pkg"))
    if macos_arm64:
        copy(macos_arm64[0], output, f"CrossDesk-v{version}-macos-arm64.pkg")
    else:
        print("warning: macOS arm64 package is unavailable; publishing without it")
    copy(require(staging.rglob(f"crossdesk-linux-amd64-v{version}.deb"),
                 "Linux amd64"), output, f"CrossDesk-v{version}-linux-x64.deb")
    copy(require(staging.rglob(
        f"crossdesk-virtual-desktop-xfce-linux-amd64-v{version}.deb"),
        "Linux virtual-desktop amd64"), output,
        f"CrossDesk-v{version}-linux-x64-virtual-desktop.deb")

    signed_apks = [path for path in staging.rglob("*.apk")
                   if "android-arm64-signed" in str(path)]
    unsigned_apks = [path for path in staging.rglob("*.apk")
                     if "android-arm64-unsigned" in str(path)]
    if signed_apks:
        copy(sorted(signed_apks)[0], output,
             f"CrossDesk-v{version}-android-arm64.apk")
    else:
        copy(require(unsigned_apks, "Android APK"), output,
             f"CrossDesk-v{version}-android-arm64-unsigned.apk")

    ios_archives = [path for path in staging.rglob("*.zip")
                    if "ios-arm64-unsigned" in str(path)]
    copy(require(ios_archives, "iOS archive"), output,
         f"CrossDesk-v{version}-ios-arm64-unsigned.zip")

    for target, name in PLATFORM_NAMES.items():
        platform = platforms[target]
        package = platform["packageName"].lstrip("@").replace("/", "-")
        cli_name = f"CrossDesk-CLI-v{cli['version']}-{name}.tgz"
        if (output / cli_name).exists():
            print(f"reuse {cli_name}")
        else:
            cli_matches = sorted(staging.rglob(f"{package}-{cli['version']}.tgz"))
            if cli_matches:
                copy(cli_matches[0], output, cli_name)
            else:
                print(f"warning: CLI {target} is unavailable; publishing without it")
        mcp_name = f"CrossDesk-MCP-v{mcp['version']}-{name}.tgz"
        if (output / mcp_name).exists():
            print(f"reuse {mcp_name}")
        else:
            mcp_matches = sorted(staging.rglob(f"crossdesk-mcp-{target}/*.tgz"))
            if mcp_matches:
                copy(mcp_matches[0], output, mcp_name)
            else:
                print(f"warning: MCP {target} is unavailable; publishing without it")

    cli_base = f"CrossDesk-CLI-v{cli['version']}-base.tgz"
    if (output / cli_base).exists():
        print(f"reuse {cli_base}")
    else:
        cli_base_matches = sorted(
            staging.rglob(f"chunkdash-crossdesk-cli-{cli['version']}.tgz"))
        if cli_base_matches:
            copy(cli_base_matches[0], output, cli_base)
        else:
            print("warning: CLI entry package is unavailable; publishing without it")
    mcp_base = f"CrossDesk-MCP-v{mcp['version']}-base.tgz"
    if (output / mcp_base).exists():
        print(f"reuse {mcp_base}")
    else:
        mcp_base_matches = sorted(staging.rglob("mcp-package/*.tgz"))
        if mcp_base_matches:
            copy(mcp_base_matches[0], output, mcp_base)
        else:
            print("warning: MCP entry package is unavailable; publishing without it")
    copy(repo_root / ".github/signing/windows/crossdesk-custom.cer", output,
         "CrossDesk-Custom-CodeSigning.cer")

    release = json.loads(release_json.read_text())
    downloads = collect_downloads(output, repository, tag,
                                  (release.get("publishedAt") or "")[:10] or None)
    manifest = generate(release, downloads)
    (output / "version.json").write_text(
        json.dumps(manifest, ensure_ascii=False, indent=2) + "\n")

    files = sorted(path for path in output.iterdir()
                   if path.is_file() and path.name != "SHA256SUMS")
    with (output / "SHA256SUMS").open("w") as stream:
        for path in files:
            stream.write(f"{digest(path)}  {path.name}\n")
    print(f"Staged {len(files)} files for {manifest['latest_version']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--staging", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--repo-root", default=Path("."), type=Path)
    parser.add_argument("--tag", required=True)
    parser.add_argument("--release-json", required=True, type=Path)
    parser.add_argument("--repository", required=True)
    args = parser.parse_args()

    args.output.mkdir(parents=True, exist_ok=True)
    stage(args.staging, args.output, args.repo_root, args.tag,
          args.release_json, args.repository)


if __name__ == "__main__":
    main()
