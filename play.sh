#!/usr/bin/env bash
# Play Zagreus' Journey: launch Hades II with the stage 8 probe and the engine memory options, then return once the
# main menu is up (the game keeps running). Pick PLAY → your profile as usual. Needs ./stage7.sh apply first.
# Quit from the game's menu, or with: tools/probe_launch.sh quit
# Usage: ./play.sh [engine options...]       e.g. MPS_AUDIO=1 ./play.sh  to also log audio loads
set -euo pipefail
cd "$(dirname "$0")"
[ -f stage8/build/intern_probe.dylib ] || tools/build_probe.sh
exec tools/probe_launch.sh start replace "play-$(date +%Y%m%d-%H%M%S)" "$@"
