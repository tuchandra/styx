#!/usr/bin/env bash
# Launch Hades II to the main menu and quit it, without loading a profile. Passes if the engine logs "Launch took"
# within 10 s of starting (a normal launch takes ~5 s; past that it's hung, e.g. the string-intern overflow in
# README "Open problems"). The Lua side can finish while the engine still hangs, so check this, not just shim lines.
# Usage: tools/launch_check.sh
LOG="$HOME/Library/Application Support/Supergiant Games/Hades II/Hades II.log"
if pgrep -x "Hades II" >/dev/null; then echo "Hades II is already running." >&2; exit 1; fi
T=$(date +%s)
open steam://rungameid/1145350
for _ in $(seq 1 30); do [ "$(stat -f '%m' "$LOG")" -gt "$T" ] && break; sleep 1; done
result="HUNG (no 'Launch took' within 10 s)"
for _ in $(seq 1 10); do
  if [ "$(stat -f '%m' "$LOG")" -gt "$T" ] && grep -q 'Launch took' "$LOG"; then
    result="OK: $(grep -o 'Launch took.*' "$LOG")"
    break
  fi
  sleep 1
done
grep -o 'ReadTextData took.*' "$LOG"
echo "$result"
pkill -x "Hades II"
for _ in $(seq 1 15); do pgrep -x "Hades II" >/dev/null || break; sleep 1; done
pgrep -x "Hades II" >/dev/null && pkill -9 -x "Hades II"
sleep 2
pgrep -x "Hades II" >/dev/null && echo "Hades II still running" || echo "quit"
[[ "$result" == OK* ]]
