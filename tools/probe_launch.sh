#!/usr/bin/env bash
# Launch Hades II directly (not through Steam) with the stage 8 intern probe injected, wait for the main menu,
# and leave it running. The game's entitlements allow DYLD_INSERT_LIBRARIES, so the install is untouched.
# Usage:
#   tools/probe_launch.sh start <observe|replace> <log-name> [game options]   # log: stage8/logs/<log-name>.log
#     Game options are /Name=value engine options, added after the defaults below.
#   MPS_AUDIO=1, MPS_SKIP_BANKS, MPS_SKIP_VOICE: audio probe settings (see stage8/intern_probe.c).
#   tools/probe_launch.sh quit
set -euo pipefail
cd "$(dirname "$0")/.."
GAME_LOG="$HOME/Library/Application Support/Supergiant Games/Hades II/Hades II.log"
EXE="$HOME/Library/Application Support/Steam/steamapps/common/Hades II/Hades II.app/Contents/MacOS/Hades II"
DYLIB="$PWD/stage8/build/intern_probe.dylib"
# Engine memory pools the mod outgrows; Hell2Modding sets all three to 0 (no fixed pool) for the same reason.
# Defaults: Lua 150 MB, FMOD 115 MB + 500 MB voice.
DEFAULT_OPTIONS=(/LuaMemoryPoolSize=0 /AudioMemoryPoolSize=0 /AudioMemoryPoolVoiceSize=0)
# Launch the exe directly: DYLD_* is stripped when going through SIP-protected binaries such as /usr/bin/nohup.

quit_game() {
  pkill -x "Hades II" || true
  for _ in $(seq 1 15); do pgrep -x "Hades II" >/dev/null || break; sleep 1; done
  pgrep -x "Hades II" >/dev/null && pkill -9 -x "Hades II"
  sleep 1
  pgrep -x "Hades II" >/dev/null && echo "Hades II still running" || echo "quit"
}

case "${1:-}" in
  start)
    mode=$2 name=$3
    shift 3
    if pgrep -x "Hades II" >/dev/null; then echo "Hades II is already running." >&2; exit 1; fi
    [ -f "$DYLIB" ] || { echo "build $DYLIB first (tools/build_probe.sh)" >&2; exit 1; }
    log="$PWD/stage8/logs/$name.log"
    rm -f "$log"
    t=$(date +%s)
    DYLD_INSERT_LIBRARIES="$DYLIB" MPS_LOG="$log" MPS_INTERN_MODE="$mode" \
      "$EXE" "${DEFAULT_OPTIONS[@]}" "$@" >"$PWD/stage8/logs/$name.stdout.txt" 2>&1 &
    for _ in $(seq 1 20); do
      sleep 1
      if [ "$(stat -f '%m' "$GAME_LOG")" -gt "$t" ] && grep -q 'Launch took' "$GAME_LOG"; then break; fi
    done
    grep -o 'ConfigOption: LuaMemoryPoolSize.*' "$GAME_LOG" || true
    grep -o 'Launch took.*' "$GAME_LOG" || echo "HUNG: no 'Launch took' within 20 s"
    pgrep -x "Hades II" >/dev/null && echo "running" || echo "NOT running (crashed?)"
    grep -E 'replace|OVERFLOW|failed|UUID|not found' "$log" || true
    tail -1 "$log"
    ;;
  quit) quit_game ;;
  *) sed -n '2,6p' "$0"; exit 1 ;;
esac
