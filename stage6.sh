#!/usr/bin/env bash
# Stage 6: MacShim (shim/macshim.lua) loads ENVY, SJSON, Chalk, ReLoad, DemonDaemon, ModUtil and a test plugin in the
# game, the way Hell2Modding would. The test plugin wraps StartOver with ModUtil to send new runs to F_Combat01.
# Usage: ./stage6.sh apply | revert | log
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
CONTENT="$HOME/Library/Application Support/Steam/steamapps/common/Hades II/Hades II.app/Contents/Resources/Content"
SAVES="$HOME/Library/Application Support/Supergiant Games/Hades II"
STATE="$HERE/stage6/state"
LOG="$SAVES/Hades II.log"
DEPS="$HERE/../thunderstore-deps"
LPEG="$HERE/../LuLPeg/lulpeg.lua"
SHIM_DIR="$CONTENT/Scripts/MacShim"
PLUGINS=(
  "$DEPS/LuaENVY-ENVY-1.2.1"
  "$DEPS/SGG_Modding-ENVY-1.2.1"
  "$DEPS/SGG_Modding-SJSON-1.0.3"
  "$DEPS/SGG_Modding-Chalk-2.1.2"
  "$DEPS/SGG_Modding-ReLoad-1.0.3"
  "$DEPS/SGG_Modding-DemonDaemon-1.1.1"
  "$DEPS/SGG_Modding-ModUtil-4.0.1"
  "$HERE/shim/plugins/MacPortSpike-ShimTest"
)
# Edited in place; originals are saved to $STATE/orig/ and copied back on revert.
MODIFIED=(Scripts/Main.lua Scripts/RoomLogic.lua)

require_not_running() {
  if pgrep -x "Hades II" >/dev/null; then
    echo "Hades II is running. Quit it first." >&2
    exit 1
  fi
}

# Adds text as the first or last line of a file, using the file's own line ending (Main.lua is CRLF).
add_line() {
  local where="$1" file="$2" text="$3" eol=$'\n'
  grep -q $'\r' "$file" && eol=$'\r\n'
  local tmp
  tmp="$(mktemp)"
  if [[ "$where" == top ]]; then
    { printf '%s%s' "$text" "$eol"; cat "$file"; } > "$tmp"
  else
    { cat "$file"; printf '%s%s%s' "$eol" "$text" "$eol"; } > "$tmp"
  fi
  cat "$tmp" > "$file"
  rm -f "$tmp"
}

apply() {
  require_not_running
  for n in 1 2 3 4 5; do
    [[ -d "$HERE/stage$n/state" ]] && { echo "Stage $n is still applied. Run ./stage$n.sh revert first." >&2; exit 1; }
  done
  [[ -d "$STATE" ]] && { echo "Already applied (state dir exists). Run revert first." >&2; exit 1; }
  [[ -e "$SHIM_DIR" ]] && { echo "Refusing to overwrite $SHIM_DIR" >&2; exit 1; }

  local backup="$HERE/../save-backups/hades2-$(date +%Y%m%d-%H%M%S)-pre-stage6"
  mkdir -p "$backup"
  cp -Rp "$SAVES" "$backup/"
  echo "Saves backed up to $backup"

  mkdir -p "$STATE/orig"
  for rel in "${MODIFIED[@]}"; do
    mkdir -p "$STATE/orig/$(dirname "$rel")"
    cp -p "$CONTENT/$rel" "$STATE/orig/$rel"
  done
  echo "$SHIM_DIR" > "$STATE/added-dirs.txt"

  (cd "$HERE" && uv run -q tools/build_shim.py "$SHIM_DIR" --lpeg "$LPEG" "${PLUGINS[@]}")

  # Hell2Modding loads plugins just before Main.lua runs, then fires pre-import for it.
  add_line top "$CONTENT/Scripts/Main.lua" \
    "MacShimRoot = \"$SHIM_DIR\"; local macShimOk, macShimErr = pcall( function() assert( loadfile( MacShimRoot .. \"/macshim.lua\" ) )(); MacShim.Start() end ); MacShimBootError = not macShimOk and tostring( macShimErr ) or nil"
  add_line bottom "$CONTENT/Scripts/Main.lua" 'if MacShim then MacShim.PostImport( "Main.lua" ) end'
  add_line top "$CONTENT/Scripts/RoomLogic.lua" 'if MacShim then MacShim.PreImport( "RoomLogic.lua" ) end'
  add_line bottom "$CONTENT/Scripts/RoomLogic.lua" \
    'if MacShimBootError then LoadPackages({ Name = "MacPortSpikeLog_shim_boot_failed_" .. string.gsub( string.sub( MacShimBootError, 1, 150 ), "[^%w%-]", "_" ), IgnoreAssert = true }) end; if MacShim then MacShim.PostImport( "RoomLogic.lua" ) end'
  echo "Applied. Modified: ${MODIFIED[*]}. Added: $SHIM_DIR"
}

revert() {
  require_not_running
  [[ -d "$STATE" ]] || { echo "Nothing to revert." >&2; exit 1; }
  if [[ -f "$STATE/added-dirs.txt" ]]; then
    while IFS= read -r d; do
      [[ "$d" == "$CONTENT/Scripts/MacShim" ]] && rm -rf "$d"
    done < "$STATE/added-dirs.txt"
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
