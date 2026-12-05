#!/usr/bin/env bash
# Copyright (C) 2026 WingSummer
# SPDX-License-Identifier: AGPL-3.0-only
set -euo pipefail

directory=$1
tag=$2
release_api="repos/$GITHUB_REPOSITORY/releases"
metadata=$(mktemp)
trap 'rm -f -- "$metadata"' EXIT
prerelease=false
if [[ "$tag" == *-* ]]; then
    prerelease=true
fi

gh api --paginate "$release_api?per_page=100" |
    jq -c --arg tag "$tag" '.[] | select(.tag_name == $tag)' > "$metadata"
if [ "$(wc -l < "$metadata")" -gt 1 ]; then
    printf 'Multiple GitHub releases found for %s\n' "$tag" >&2
    exit 1
fi
if [ ! -s "$metadata" ]; then
    gh api --silent "repos/$GITHUB_REPOSITORY/git/ref/tags/$tag"
    packaging=$(dirname -- "${BASH_SOURCE[0]}")
    template="$packaging/release-notes.md"
    notes=$(mktemp)
    trap 'rm -f -- "$metadata" "$notes"' EXIT
    previous=$(gh api --paginate "$release_api?per_page=100" \
        --jq '.[] | select(.draft == false and .prerelease == false) | .tag_name' |
        sed -n '1p')
    PYTHONPATH="$packaging" python - "$template" "$notes" "$GITHUB_REPOSITORY" "$tag" "$previous" \
        "$directory/SHA256SUMS.txt" <<'PY'
from pathlib import Path
import sys
from urllib.parse import quote

from release import checksum_table

template, notes, repository, tag, previous, checksum_file = sys.argv[1:]
prerelease = "-" in tag
compare = ""
if previous:
    url = f"https://github.com/{repository}/compare/{quote(previous, safe='')}...{quote(tag, safe='')}"
    compare = f"**Full Changelog**: {url}\n"
text = Path(template).read_text(encoding="utf-8")
for key, value in {
    "TAG": tag, "STATUS_ZH": "预发行版本" if prerelease else "正式版本",
    "STATUS_EN": "a pre-release" if prerelease else "a stable release",
    "SHA256SUMS": checksum_table(Path(checksum_file), "文件 / File"),
    "CHANGELOG": compare,
}.items():
    text = text.replace("{{" + key + "}}", value)
Path(notes).write_text(text.rstrip() + "\n", encoding="utf-8")
PY
    gh api --method POST "$release_api" --raw-field "tag_name=$tag" \
        --raw-field "name=WingHexExplorer2 $tag" --field "body=@$notes" \
        --field draft=true --field "prerelease=$prerelease" > "$metadata"
fi
if ! jq -e --arg tag "$tag" --argjson prerelease "$prerelease" \
    '.tag_name == $tag and .draft == true and .prerelease == $prerelease' "$metadata" > /dev/null; then
    printf 'GitHub release metadata does not match the expected draft for %s\n' "$tag" >&2
    exit 1
fi
url=$(jq -er '.html_url' "$metadata")
upload_url=$(jq -er '.upload_url | sub("[{].*$"; "") | select(startswith("https://uploads.github.com/"))' "$metadata")
for file in "$directory"/*; do
    name=${file##*/}
    if [ "$name" = SHA256SUMS.txt ]; then
        continue
    fi
    expected=$(sha256sum "$file")
    expected=${expected%% *}
    id=$(jq -r --arg name "$name" '.assets[] | select(.name == $name) | .id' "$metadata")
    if [ -n "$id" ]; then
        actual=$(jq -r --arg name "$name" '.assets[] | select(.name == $name) | .digest // empty' "$metadata")
        if [ -z "$actual" ]; then
            actual=$(gh api -H 'Accept: application/octet-stream' "$release_api/assets/$id" | sha256sum)
            actual="sha256:${actual%% *}"
        fi
        if [ "$actual" != "sha256:$expected" ]; then
            printf '%s\n' "Draft attachment differs: $name" >&2
            exit 1
        fi
    else
        encoded_name=$(jq -rn --arg name "$name" '$name | @uri')
        printf 'Uploading %s\n' "$name"
        gh api --method POST "$upload_url?name=$encoded_name" \
            --header 'Content-Type: application/octet-stream' --input "$file" --silent
    fi
done
printf '\n[GitHub Release draft](%s)\n' "$url" >> "$GITHUB_STEP_SUMMARY"
jq -r '.assets[] | "- `\(.file)`"' "$directory/release.json" >> "$GITHUB_STEP_SUMMARY"
