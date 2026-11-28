#!/usr/bin/env bash
# Download the mod's Thunderstore dependencies into ../thunderstore-deps/<namespace>-<name>-<version>/, at the versions
# and checksums pinned in deps.sh. Prints what it does for each package. A folder that already exists is left alone
# (tools/check.sh checks its version); delete it to fetch it again. Nothing is unzipped unless its checksum matches.
#
# Usage: tools/fetch_deps.sh
set -euo pipefail

HERE="$(cd "$(dirname "$0")/.." && pwd)"
source "$HERE/deps.sh"

mkdir -p "$THUNDERSTORE_DIR"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

echo "Thunderstore packages -> $THUNDERSTORE_DIR"
fetched=0
for entry in "${THUNDERSTORE_PACKAGES[@]}"; do
  read -r ns name version sha <<< "$entry"
  dir="$THUNDERSTORE_DIR/$ns-$name-$version"
  if [[ -d "$dir" ]]; then
    echo "  have     $ns-$name-$version"
    continue
  fi
  url="https://thunderstore.io/package/download/$ns/$name/$version/"
  zip="$tmp/$ns-$name-$version.zip"
  echo "  fetch    $ns-$name-$version"
  echo "           from   $url"
  curl -fsSL -o "$zip" "$url"
  actual="$(shasum -a 256 "$zip" | cut -d' ' -f1)"
  if [[ "$actual" != "$sha" ]]; then
    echo "           sha256 $actual" >&2
    echo "           expected $sha: not unpacking. The package changed on Thunderstore, or the download is bad." >&2
    exit 1
  fi
  echo "           sha256 $actual (matches deps.sh)"
  # Unzip next to the target and rename into place, so an interrupted run never leaves a half-filled folder.
  rm -rf "$dir.partial"
  unzip -q "$zip" -d "$dir.partial"
  mv "$dir.partial" "$dir"
  echo "           to     $dir"
  fetched=$((fetched + 1))
done
echo "Done: $fetched fetched, $(( ${#THUNDERSTORE_PACKAGES[@]} - fetched )) already present."
