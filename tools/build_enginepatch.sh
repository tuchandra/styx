#!/usr/bin/env bash
# Build the enginepatch dylib. It builds to a temporary file and renames it into place, so a running game keeps
# its loaded copy (the old file's inode) untouched; the new build takes effect on the next launch.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p enginepatch/build
# FMOD::Studio::System::getEvent comes from the game's libfmodstudio at load time (enginepatch interposes it).
clang -std=c2x -arch arm64 -dynamiclib -O2 -Wall -Wextra \
  -Wl,-U,__ZNK4FMOD6Studio6System8getEventEPKcPPNS0_16EventDescriptionE \
  -o enginepatch/build/enginepatch.tmp.dylib enginepatch/enginepatch.c
mv -f enginepatch/build/enginepatch.tmp.dylib enginepatch/build/enginepatch.dylib
echo "built enginepatch/build/enginepatch.dylib"
