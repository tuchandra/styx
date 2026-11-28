#!/usr/bin/env bash
# Stage 4: a run in Hades 1's A_Combat01 against Hades 1 Wretched Thugs (unit/weapon/animation sjson + Bink videos).
# Usage: ./stage2.sh apply | revert | log
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
CONTENT="$HOME/Library/Application Support/Steam/steamapps/common/Hades II/Hades II.app/Contents/Resources/Content"
H1_CONTENT="$HOME/Library/Application Support/Steam/steamapps/common/Hades/Game.macOS.app/Contents/Resources/Content"
MOD_DATA="$HERE/../Hades-II-HadesBiomes/data/Content"
SAVES="$HOME/Library/Application Support/Supergiant Games/Hades II"
STATE="$HERE/stage4/state"
LOG="$HOME/Library/Application Support/Supergiant Games/Hades II/Hades II.log"
MAP=A_Combat01
PACKAGES=(
  TartarusModsNikkelMHadesBiomes
  ModsNikkelMHadesBiomesFxOriginal
  NikkelM-HadesBiomesFxModded
  RoomManagerModsNikkelMHadesBiomes
  ModsNikkelMHadesBiomesDevOriginal
)
THUG_BINKS=(Attack DeathVFX Idle OnHit Start Walk)
# Edited in place; originals are saved to $STATE/orig/ and copied back on revert.
MODIFIED=(Scripts/RoomLogic.lua Game/MapGroups.sjson)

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
  for n in 1 2 3; do
    [[ -d "$HERE/stage$n/state" ]] && { echo "Stage $n is still applied. Run ./stage$n.sh revert first." >&2; exit 1; }
  done
  [[ -d "$STATE" ]] && { echo "Already applied (state dir exists). Run revert first." >&2; exit 1; }

  local backup="$HERE/../save-backups/hades2-$(date +%Y%m%d-%H%M%S)-pre-stage4"
  mkdir -p "$backup"
  cp -Rp "$SAVES" "$backup/"
  echo "Saves backed up to $backup"

  mkdir -p "$STATE/orig"
  for rel in "${MODIFIED[@]}"; do
    mkdir -p "$STATE/orig/$(dirname "$rel")"
    cp -p "$CONTENT/$rel" "$STATE/orig/$rel"
  done

  for res in 1080p 720p; do
    for pkg in "${PACKAGES[@]}"; do
      for ext in pkg pkg_manifest; do
        add_file "$MOD_DATA/Packages/$res/$pkg.$ext" "$CONTENT/Packages/$res/$pkg.$ext"
      done
    done
  done
  add_file "$MOD_DATA/Maps/bin/$MAP.thing_bin" "$CONTENT/Maps/bin/$MAP.thing_bin"
  add_file "$H1_CONTENT/Maps/$MAP.map_text" "$CONTENT/Maps/$MAP.map_text"
  add_file "$HERE/stage4/ZZMacPortSpikeBatCluster.sjson" "$CONTENT/Game/Obstacles/ZZMacPortSpikeBatCluster.sjson"

  # Wretched Thug: sjson built from Hades 1 files, one new file per Game/ folder.
  uv run --quiet "$HERE/stage4/build.py" "$STATE/build"
  for kind in Units Weapons Projectiles Animations; do
    add_file "$STATE/build/$kind/ZZMacPortSpikeThug.sjson" "$CONTENT/Game/$kind/ZZMacPortSpikeThug.sjson"
  done
  # Hades 1 keeps 1080p videos in Movies/ and 720p in Movies/720p/; Hades II uses Movies/1080p/ and Movies/720p/.
  for anim in "${THUG_BINKS[@]}"; do
    for ext in bik bik_atlas; do
      add_file "$H1_CONTENT/Movies/EnemyWretchThug${anim}_Bink.$ext" "$CONTENT/Movies/1080p/EnemyWretchThug${anim}_Bink.$ext"
      add_file "$H1_CONTENT/Movies/720p/EnemyWretchThug${anim}_Bink.$ext" "$CONTENT/Movies/720p/EnemyWretchThug${anim}_Bink.$ext"
    done
  done

  # A_* maps load the mod's Tartarus package. A map only gets its first matching MapGroup (stage 2), so the
  # extra packages come from the room's encounter LoadPackages in spike.lua.
  uv run --quiet "$HERE/tools/add_map_group.py" "$CONTENT/Game/MapGroups.sjson" TartarusModsNikkelMHadesBiomes "A_*"
  cat "$HERE/stage4/spike.lua" >> "$CONTENT/Scripts/RoomLogic.lua"

  echo "Applied. Added:"
  sed 's|^|  |' "$STATE/added-files.txt"
  echo "Modified: ${MODIFIED[*]}"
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
  grep -nE "MacPortSpike|ModsNikkelM|NikkelM-|$MAP|F_Combat01|HeavyMelee|WretchThug|ZZMacPortSpike|World::Begin|loadMapDataTask|ERR|WARN|Assert|rror" "$LOG" \
    | grep -vE "gamecontrollerdb|\.bank -- rb|Familiar\.pkg_manifest|(LaunchScreen|InGameUI|MainMenuScreen|CloudSyncDialog|RemoteProfileScreen)\.sjson" \
    | sed "s|$CONTENT|<C>|g" || true
}

case "${1:-}" in
  apply) apply ;;
  revert) revert ;;
  log) log ;;
  *) echo "Usage: $0 apply | revert | log" >&2; exit 1 ;;
esac
