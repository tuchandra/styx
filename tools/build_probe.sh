#!/usr/bin/env bash
# Build the stage 8 probe dylib. It builds to a temporary file and renames it into place, so a running game keeps
# its loaded copy (the old file's inode) untouched; the new build takes effect on the next launch.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p stage8/build
# FMOD::Studio::System::getEvent comes from the game's libfmodstudio at load time (the probe interposes it).
clang -std=c2x -arch arm64 -dynamiclib -O2 -Wall -Wextra \
  -Wl,-U,__ZNK4FMOD6Studio6System8getEventEPKcPPNS0_16EventDescriptionE \
  -o stage8/build/intern_probe.tmp.dylib stage8/intern_probe.c
mv -f stage8/build/intern_probe.tmp.dylib stage8/build/intern_probe.dylib
echo "built stage8/build/intern_probe.dylib"
