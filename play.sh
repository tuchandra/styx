#!/usr/bin/env bash
# Play Zagreus' Journey: launch Hades II with enginepatch and the engine memory options, then return once the
# main menu is up (the game keeps running). Pick PLAY → your profile as usual. Needs ./install.sh apply first.
# Quit from the game's menu, or with: tools/launch.sh quit
# Usage: ./play.sh [engine options...]       e.g. ENGINEPATCH_AUDIO=1 ./play.sh  to also log audio loads
set -euo pipefail
cd "$(dirname "$0")"
[ -f enginepatch/build/enginepatch.dylib ] || tools/build_enginepatch.sh
exec tools/launch.sh start replace "play-$(date +%Y%m%d-%H%M%S)" "$@"
