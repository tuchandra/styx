#!/usr/bin/env bash
# Stage 1: can vanilla Hades II on Mac load a new .pkg and a new .sjson file without Hell2Modding?
# Usage: ./stage1.sh apply | revert | log
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
CONTENT="$HOME/Library/Application Support/Steam/steamapps/common/Hades II/Hades II.app/Contents/Resources/Content"
MOD_PKGS="$HERE/../Hades-II-HadesBiomes/data/Content/Packages"
STATE="$HERE/stage1/state"
PKG=TartarusModsNikkelMHadesBiomes
SJSON="$CONTENT/Game/Obstacles/ZZMacPortSpike.sjson"
LOG="$HOME/Library/Application Support/Supergiant Games/Hades II/Hades II.log"

require_not_running() {
  if pgrep -x "Hades II" >/dev/null; then
    echo "Hades II is running. Quit it first." >&2
    exit 1
  fi
}

apply() {
  require_not_running
  if [[ -d "$STATE" ]]; then
    echo "Already applied (state dir exists). Run revert first." >&2
    exit 1
  fi
  mkdir -p "$STATE"
  cp -p "$CONTENT/Scripts/RoomLogic.lua" "$STATE/RoomLogic.lua.orig"
  for res in 1080p 720p; do
    for ext in pkg pkg_manifest; do
      dest="$CONTENT/Packages/$res/$PKG.$ext"
      [[ -e "$dest" ]] && { echo "Refusing to overwrite $dest" >&2; exit 1; }
      cp "$MOD_PKGS/$res/$PKG.$ext" "$dest"
      echo "$dest" >> "$STATE/added-files.txt"
    done
  done
  cp "$HERE/stage1/ZZMacPortSpike.sjson" "$SJSON"
  echo "$SJSON" >> "$STATE/added-files.txt"
  cat "$HERE/stage1/spike.lua" >> "$CONTENT/Scripts/RoomLogic.lua"
  echo "Applied. Files added:"
  cat "$STATE/added-files.txt"
  echo "Appended spike.lua to Scripts/RoomLogic.lua"
}

revert() {
  require_not_running
  if [[ ! -d "$STATE" ]]; then
    echo "Nothing to revert." >&2
    exit 1
  fi
  while IFS= read -r f; do
    rm -f "$f"
  done < "$STATE/added-files.txt"
  cp -p "$STATE/RoomLogic.lua.orig" "$CONTENT/Scripts/RoomLogic.lua"
  rm -rf "$STATE"
  echo "Reverted."
}

log() {
  grep -nE "MacPortSpike|$PKG|ZZMacPortSpike|Fury_02|HadesWall_01|ERR|WARN|Assert" "$LOG" | grep -v "gamecontrollerdb\|\.bank -- rb" || true
}

case "${1:-}" in
  apply) apply ;;
  revert) revert ;;
  log) log ;;
  *) echo "Usage: $0 apply | revert | log" >&2; exit 1 ;;
esac
