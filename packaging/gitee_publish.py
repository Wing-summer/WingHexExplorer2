#!/usr/bin/env python3
# Copyright (C) 2026 WingSummer
# SPDX-License-Identifier: AGPL-3.0-only
"""Publish selected GitHub release assets with separate notes on Gitee."""

from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory
import time
from urllib.error import HTTPError
from urllib.parse import quote, urlencode
from urllib.request import Request, urlopen
from uuid import uuid4

from release import PACKAGING, checksum_table, command, gitee_candidates, prepare_gitee, version


def wait_for_tag(repository: str, tag: str, expected: str) -> None:
    """Wait for the configured Gitee repository mirror to deliver the tag."""
    ref = f"refs/tags/{tag}"
    peeled = ref + "^{}"
    for attempt in range(31):
        output = subprocess.check_output(
            ["git", "ls-remote", f"https://gitee.com/{repository}.git", ref, peeled],
            text=True, timeout=30)
        refs = {name: sha for sha, name in (line.split() for line in output.splitlines())}
        actual = refs.get(peeled, refs.get(ref))
        if actual == expected:
            return
        if actual is not None:
            raise ValueError(f"Gitee tag {tag} points to {actual}, expected {expected}")
        if attempt < 30:
            time.sleep(10)
    raise ValueError(f"Gitee tag {tag} has not arrived from the repository mirror")


def api(url: str, method: str = "GET", fields: dict[str, str] | None = None,
        *, missing_ok: bool = False) -> dict | list | None:
    """Read or write one Gitee API resource without printing credentials."""
    data = urlencode(fields).encode() if fields is not None else None
    try:
        with urlopen(Request(url, data=data, method=method), timeout=60) as response:
            return json.load(response)
    except HTTPError as error:
        if missing_ok and error.code == 404:
            return None
        raise RuntimeError(f"Gitee {method} failed with HTTP {error.code} for {url}") from None


def previous_stable_tag(releases: str, tag: str) -> str | None:
    """Find the preceding stable release published on Gitee."""
    current = tuple(map(int, version(tag).split("-", 1)[0].split(".")))
    previous = None
    page = 1
    while True:
        entries = api(f"{releases}?per_page=100&page={page}")
        for entry in entries:
            candidate = entry["tag_name"]
            match = re.fullmatch(r"v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)", candidate)
            if not match or entry.get("prerelease") or entry.get("draft"):
                continue
            number = tuple(map(int, match.groups()))
            if number < current and (previous is None or previous < number):
                previous = number
        if len(entries) < 100:
            break
        page += 1
    return "v" + ".".join(map(str, previous)) if previous is not None else None


def release_notes(releases: str, repository: str, tag: str, prerelease: bool,
                  github_release_url: str, checksum_file: Path) -> str:
    """Render the tag-specific or default Chinese release notes."""
    template = PACKAGING / "gitee-notes" / f"{tag}.md"
    if not template.is_file():
        template = PACKAGING / "gitee-notes.md"
    notes = template.read_text(encoding="utf-8")
    if "{{CHANGELOG}}" in notes:
        previous = previous_stable_tag(releases, tag)
        changelog = ""
        if previous is not None:
            comparison = f"https://gitee.com/{repository}/compare/{previous}...{tag}"
            changelog = f"**完整更新记录**: {comparison}"
        notes = notes.replace("{{CHANGELOG}}", changelog)
    if "{{SHA256SUMS}}" in notes:
        table = checksum_table(checksum_file, "文件")
        notes = notes.replace("{{SHA256SUMS}}", f"## SHA-256 校验和\n\n{table}" if table else "")
    status = "预发行版本" if prerelease else "正式版本"
    return (notes.replace("{{TAG}}", tag).replace("{{STATUS}}", status)
            .replace("{{GITHUB_RELEASE_URL}}", github_release_url).strip())


def upload(url: str, token: str, path: Path) -> dict:
    """Upload one quota-checked file using Gitee's multipart attachment API."""
    boundary = uuid4().hex
    prefix = (
        f"--{boundary}\r\nContent-Disposition: form-data; name=\"access_token\"\r\n\r\n"
        f"{token}\r\n--{boundary}\r\n"
        f"Content-Disposition: form-data; name=\"file\"; filename=\"{path.name}\"\r\n"
        f"Content-Type: application/octet-stream\r\n\r\n"
    ).encode()
    data = prefix + path.read_bytes() + f"\r\n--{boundary}--\r\n".encode()
    try:
        request = Request(url, data=data, headers={
            "Content-Type": f"multipart/form-data; boundary={boundary}"})
        with urlopen(request, timeout=300) as response:
            return json.load(response)
    except HTTPError as error:
        raise RuntimeError(f"Gitee upload failed for {path.name} with HTTP {error.code}") from None


def publish(event: dict, token: str, repository: str) -> None:
    """Publish Gitee's own notes and resume any previously uploaded attachments."""
    release = event["release"]
    tag = release["tag_name"]
    version(tag)
    if event["action"] != "published" or release["draft"]:
        raise ValueError("Gitee mirroring requires a published GitHub release")
    source = event["repository"]["full_name"]
    path = "/".join(quote(part, safe="") for part in repository.split("/"))
    releases = f"https://gitee.com/api/v5/repos/{path}/releases"
    with TemporaryDirectory(prefix="winghex-gitee-") as directory:
        root = Path(directory)
        incoming = root / "incoming"
        incoming.mkdir()
        download = ["gh", "release", "download", tag, "--repo", source, "--dir", str(incoming)]
        command(*download, "--pattern", "release.json")
        manifest = json.loads((incoming / "release.json").read_text(encoding="utf-8"))
        if (manifest["tag"] != tag or not re.fullmatch(r"[0-9a-f]{40}", manifest["sha"])
                or manifest["prerelease"] != release["prerelease"]):
            raise ValueError("Release manifest differs from the published GitHub release")

        names = []
        for item in gitee_candidates(manifest):
            name = item["file"]
            if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._+-]*", name):
                raise ValueError(f"Invalid release attachment name: {name}")
            names.extend(("--pattern", name))
        command(*download, *names)
        selected = root / "selected"
        prepare_gitee(incoming, selected, int(os.environ["GITEE_ASSET_LIMIT"]),
                      int(os.environ["GITEE_REMAINING_BUDGET"]))
        files = json.loads((selected / "release.json").read_text(encoding="utf-8"))["assets"]
        wait_for_tag(repository, tag, manifest["sha"])

        opaque_tag = quote(tag, safe="")
        current = api(f"{releases}/tags/{opaque_tag}", missing_ok=True)
        metadata = {
            "name": f"羽云十六进制浏览器 2 {tag}",
            "body": release_notes(releases, path, tag, release["prerelease"], release["html_url"],
                                  selected / "SHA256SUMS.txt"),
            "prerelease": release["prerelease"],
        }
        fields = {"access_token": token, "tag_name": tag, "name": metadata["name"],
                  "body": metadata["body"], "prerelease": str(metadata["prerelease"]).lower()}
        needs_update = (current is not None
                        and any(current.get(key) != value for key, value in metadata.items()))
        if current is None:
            current = api(releases, "POST", {**fields, "target_commitish": manifest["sha"]})
        release_id = int(current["id"])
        attachments = f"{releases}/{release_id}/attach_files"
        existing = api(attachments + "?per_page=100")
        for item in files:
            name = item["file"]
            matches = [asset for asset in existing if asset["name"] == name]
            if matches:
                if len(matches) != 1:
                    raise ValueError(f"Duplicate Gitee attachment: {name}")
                asset_id = int(matches[0]["id"])
                with urlopen(f"{attachments}/{asset_id}/download", timeout=300) as response:
                    actual = hashlib.file_digest(response, "sha256").hexdigest()
                if actual != item["sha256"]:
                    raise ValueError(f"Gitee attachment differs: {name}")
            else:
                uploaded = upload(attachments, token, selected / name)
                if uploaded.get("name") != name or uploaded.get("size") != (selected / name).stat().st_size:
                    raise ValueError(f"Gitee returned unexpected attachment metadata: {name}")
        if needs_update:
            api(f"{releases}/{release_id}", "PATCH", fields)

        summary = (selected / "RELEASE_NOTES.md").read_text(encoding="utf-8")
        print(summary, end="")
        with Path(os.environ["GITHUB_STEP_SUMMARY"]).open("a", encoding="utf-8") as stream:
            stream.write(f"[Gitee Release](https://gitee.com/{repository}/releases/tag/{opaque_tag})\n\n")
            stream.write(summary.replace("待审 / For review", "已同步 / Mirrored"))


def main() -> None:
    """Read the GitHub release event and start Gitee synchronization."""
    token = os.environ.get("GITEE_TOKEN")
    if not token:
        print("Gitee publishing skipped because GITEE_TOKEN is unset")
        return
    repository = os.environ["GITEE_REPOSITORY"]
    if not re.fullmatch(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+", repository):
        raise ValueError("GITEE_REPOSITORY must be owner/repository")
    event = json.loads(Path(os.environ["GITHUB_EVENT_PATH"]).read_text(encoding="utf-8"))
    publish(event, token, repository)


if __name__ == "__main__":
    main()
