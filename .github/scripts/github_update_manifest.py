#!/usr/bin/env python3
"""Generate version.json for GitHub-hosted custom releases.

The upstream publisher merges artifacts into a server manifest with its own
download host. This fork serves the standardized CrossDesk-<version>-<platform>
assets straight from GitHub Releases, so clients can fetch the manifest at
releases/latest/download/version.json and download updates from the same tag.
"""

import argparse
import hashlib
import json
from pathlib import Path
import re
from urllib.parse import quote

from update_version_manifest import version_info


# Order matters: the virtual-desktop suffix must match before the plain one.
ASSET_PATTERNS = (
    ("windows-x64", re.compile(r"CrossDesk-v(?P<version>.+)-windows-x64-setup\.exe")),
    ("windows-x64-portable", re.compile(r"CrossDesk-v(?P<version>.+)-windows-x64-portable\.zip")),
    ("macos-x64", re.compile(r"CrossDesk-v(?P<version>.+)-macos-x64\.pkg")),
    ("macos-arm64", re.compile(r"CrossDesk-v(?P<version>.+)-macos-arm64\.pkg")),
    ("linux-amd64-virtual-desktop-xfce",
     re.compile(r"CrossDesk-v(?P<version>.+)-linux-x64-virtual-desktop\.deb")),
    ("linux-amd64", re.compile(r"CrossDesk-v(?P<version>.+)-linux-x64\.deb")),
    ("linux-arm64-virtual-desktop-xfce",
     re.compile(r"CrossDesk-v(?P<version>.+)-linux-arm64-virtual-desktop\.deb")),
    ("linux-arm64", re.compile(r"CrossDesk-v(?P<version>.+)-linux-arm64\.deb")),
    ("android-arm64", re.compile(r"CrossDesk-v(?P<version>.+)-android-arm64(?:-unsigned)?\.apk")),
    ("ios-arm64", re.compile(r"CrossDesk-v(?P<version>.+)-ios-arm64(?:-unsigned)?\.zip")),
)

DESKTOP_KEYS = ("windows-x64", "macos-x64", "macos-arm64",
                "linux-amd64", "linux-arm64",
                "linux-amd64-virtual-desktop-xfce",
                "linux-arm64-virtual-desktop-xfce")


def digest(path):
    hasher = hashlib.sha256()
    with path.open("rb") as artifact:
        for chunk in iter(lambda: artifact.read(65536), b""):
            hasher.update(chunk)
    return hasher.hexdigest()


def collect_downloads(directory, repository, tag, published_date):
    downloads = {}
    for path in sorted(Path(directory).iterdir()):
        if not path.is_file():
            continue
        for key, pattern in ASSET_PATTERNS:
            match = pattern.fullmatch(path.name)
            if not match:
                continue
            metadata = version_info(match.group("version"), published_date)
            if key in downloads:
                raise ValueError(f"Multiple release artifacts for {key}")
            url = (f"https://github.com/{repository}/releases/download/"
                   f"{quote(tag, safe='')}/{quote(path.name, safe='')}")
            downloads[key] = {
                "url": url,
                "filename": path.name,
                "version": metadata["version"],
                "releaseDate": metadata["releaseDate"],
                "size": path.stat().st_size,
                "sha256": digest(path),
            }
            break
    if not downloads:
        raise ValueError("No standardized CrossDesk release artifacts found")
    return downloads


def generate(release, downloads):
    tag = release["tagName"]
    desktop = {key: download for key, download in downloads.items()
               if key in DESKTOP_KEYS}
    if not desktop:
        raise ValueError("A custom release must contain at least one desktop artifact")
    # One release carries desktop artifacts built from the same version.
    versions = {download["version"] for download in desktop.values()}
    if len(versions) != 1:
        raise ValueError(f"Desktop artifacts disagree on the release version: {sorted(versions)}")
    version = versions.pop()
    metadata = version_info(version, release["publishedAt"][:10] or None)
    notes = release.get("body") or ""
    return {
        **metadata,
        "releaseName": release.get("name") or tag,
        "releaseNotes": notes[:60000],
        "tagName": tag,
        "downloads": downloads,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--release-json", required=True, type=Path)
    parser.add_argument("--artifacts", required=True, type=Path)
    parser.add_argument("--repository", required=True)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()

    release = json.loads(args.release_json.read_text())
    if release.get("isDraft") or release.get("isPrerelease"):
        raise ValueError("Only published stable releases produce version.json")
    published = release.get("publishedAt") or ""
    downloads = collect_downloads(args.artifacts, args.repository,
                                  release["tagName"], published[:10] or None)
    manifest = generate(release, downloads)
    args.output.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n")
    print(f"Wrote {args.output} for {manifest['latest_version']} "
          f"with {len(downloads)} downloads")


if __name__ == "__main__":
    main()
