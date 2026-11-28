#!/usr/bin/env bash
# Stage 5 probe: log which standard Lua libraries vanilla Mac Hades II exposes (for a ModUtil/ENVY shim).
# Usage: ./stage5.sh apply | revert | log
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
CONTENT="$HOME/Library/Application Support/Steam/steamapps/common/Hades II/Hades II.app/Contents/Resources/Content"
SAVES="$HOME/Library/Application Support/Supergiant Games/Hades II"
STATE="$HERE/stage5/state"
LOG="$HOME/Library/Application Support/Supergiant Games/Hades II/Hades II.log"
# Edited in place; originals are saved to $STATE/orig/ and copied back on revert.
MODIFIED=(Scripts/RoomLogic.lua)

require_not_running() {
  if pgrep -x "Hades II" >/dev/null; then
    echo "Hades II is running. Quit it first." >&2
    exit 1
  fi
}

add_file() {
  local src="$1" dest="$2"
  [[ -e "$dest" ]] && { echo "Refusing to overwrite $dest" >&2; exit 1; }
  cp "$src" "$dest"
  echo "$dest" >> "$STATE/added-files.txt"
}

apply() {
  require_not_running
  for n in 1 2 3 4; do
    [[ -d "$HERE/stage$n/state" ]] && { echo "Stage $n is still applied. Run ./stage$n.sh revert first." >&2; exit 1; }
  done
  [[ -d "$STATE" ]] && { echo "Already applied (state dir exists). Run revert first." >&2; exit 1; }

  local backup="$HERE/../save-backups/hades2-$(date +%Y%m%d-%H%M%S)-pre-stage5"
  mkdir -p "$backup"
  cp -Rp "$SAVES" "$backup/"
  echo "Saves backed up to $backup"

  mkdir -p "$STATE/orig"
  for rel in "${MODIFIED[@]}"; do
    mkdir -p "$STATE/orig/$(dirname "$rel")"
    cp -p "$CONTENT/$rel" "$STATE/orig/$rel"
  done
  touch "$STATE/added-files.txt"

  cat "$HERE/stage5/probe.lua" >> "$CONTENT/Scripts/RoomLogic.lua"
  echo "Applied. Modified: ${MODIFIED[*]}"
}

revert() {
  require_not_running
  [[ -d "$STATE" ]] || { echo "Nothing to revert." >&2; exit 1; }
  if [[ -f "$STATE/added-files.txt" ]]; then
    while IFS= read -r f; do rm -f "$f"; done < "$STATE/added-files.txt"
  fi
  for rel in "${MODIFIED[@]}"; do
    [[ -f "$STATE/orig/$rel" ]] && cp -p "$STATE/orig/$rel" "$CONTENT/$rel"
  done
  rm -rf "$STATE"
  echo "Reverted."
}

log() {
  grep -nE "MacPortSpike|World::Begin|Script error|rror code|Assert" "$LOG" \
    | grep -vE "gamecontrollerdb|\.bank -- rb|Familiar\.pkg_manifest|(LaunchScreen|InGameUI|MainMenuScreen|CloudSyncDialog|RemoteProfileScreen)\.sjson" \
    | sed "s|$CONTENT|<C>|g" || true
}

case "${1:-}" in
  apply) apply ;;
  revert) revert ;;
  log) log ;;
  *) echo "Usage: $0 apply | revert | log" >&2; exit 1 ;;
esac
