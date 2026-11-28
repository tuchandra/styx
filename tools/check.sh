#!/usr/bin/env bash
# Check that everything install.sh needs is present, at the versions pinned in deps.sh, and say how to fix what isn't.
# Changes nothing. install.sh build runs it first; exit status 1 means something required is missing.
#
# Usage: tools/check.sh [--quiet]   (--quiet prints only problems)
set -uo pipefail

HERE="$(cd "$(dirname "$0")/.." && pwd)"
source "$HERE/deps.sh"
QUIET=0
[[ "${1-}" == "--quiet" ]] && QUIET=1

STEAM="$HOME/Library/Application Support/Steam/steamapps/common"
GAME_EXE="$STEAM/Hades II/Hades II.app/Contents/MacOS/Hades II"
H1_CONTENT="$STEAM/Hades/Game.macOS.app/Contents/Resources/Content"
missing=0
warnings=0

ok()   { (( QUIET )) || printf '  ok       %s\n' "$*"; }
warn() { printf '  warning  %s\n' "$1"; [[ -n "${2-}" ]] && printf '           -> %s\n' "$2"; warnings=$((warnings + 1)); }
miss() { printf '  MISSING  %s\n' "$1"; [[ -n "${2-}" ]] && printf '           -> %s\n' "$2"; missing=$((missing + 1)); }
section() { (( QUIET )) || printf '%s\n' "$1"; }
has() { command -v "$1" >/dev/null 2>&1; }
git_commit() { git -C "$1" rev-parse HEAD 2>/dev/null; }

section "System"
if [[ "$(uname -s)" == Darwin && "$(uname -m)" == arm64 ]]; then ok "macOS on Apple silicon"
else miss "macOS on Apple silicon (this is $(uname -s) $(uname -m))" "enginepatch is arm64 code for the Mac build"
fi
free_gb=$(df -g "$DEPS_PARENT" | awk 'NR==2 {print $4}')
if (( free_gb >= 5 )); then ok "${free_gb} GB free"
else warn "only ${free_gb} GB free" "the build and its cache need a few hundred MB; the mod itself is 1.8 GB"
fi

section "Tools"
if xcode-select -p >/dev/null 2>&1 && has clang; then ok "Xcode command-line tools (clang)"
else miss "Xcode command-line tools" "xcode-select --install"
fi
if has swift; then ok "swift (for the launcher app)"
else warn "swift not found: only the launcher app needs it" "xcode-select --install"
fi
for tool in git curl unzip shasum dwarfdump; do
  if has "$tool"; then ok "$tool"; else miss "$tool" "comes with macOS or the Xcode command-line tools"; fi
done
if has uv; then ok "uv"
else miss "uv (runs the build's Python scripts)" "curl -LsSf https://astral.sh/uv/install.sh | sh   (or: brew install uv)"
fi
if [[ -x "$LUA" ]] && "$LUA" -v 2>&1 | grep -q "Lua $LUA_VERSION"; then ok "Lua $LUA_VERSION at $LUA"
elif [[ -x "$LUA" ]]; then miss "Lua $LUA_VERSION at $LUA (found: $("$LUA" -v 2>&1))" "README \"Install from scratch\", step 3"
else miss "Lua $LUA_VERSION at $LUA" "README \"Install from scratch\", step 3"
fi

section "Games (Steam)"
if [[ -x "$GAME_EXE" ]]; then
  uuid="$(dwarfdump --uuid "$GAME_EXE" 2>/dev/null | awk '{print $2}')"
  if [[ "$uuid" == "$GAME_UUID" ]]; then ok "Hades II, build $uuid (the one enginepatch supports)"
  else miss "Hades II build $GAME_UUID (installed: ${uuid:-unknown})" \
    "a different Hades II build needs new addresses in enginepatch/enginepatch.c (README Pitfalls, \"Launching\")"
  fi
else miss "Hades II at $STEAM/Hades II" "install it from Steam"
fi
if [[ -d "$H1_CONTENT" ]]; then ok "Hades (1), Mac version"
else miss "Hades (1) at $STEAM/Hades/Game.macOS.app" "install it from Steam; the mod copies its files"
fi

section "Neighbouring folders in $DEPS_PARENT"
mod="$DEPS_PARENT/Hades-II-HadesBiomes"
if [[ -f "$mod/src/main.lua" && -d "$mod/data/Content" ]]; then
  commit="$(git_commit "$mod")"
  if [[ "$commit" == "$MOD_COMMIT" ]]; then ok "Hades-II-HadesBiomes at ${MOD_COMMIT:0:8} (tested)"
  else warn "Hades-II-HadesBiomes is at ${commit:0:8}, not the tested ${MOD_COMMIT:0:8}" \
    "fine if you meant to try another version; git -C \"$mod\" checkout ${MOD_COMMIT:0:8} to go back"
  fi
else miss "Hades-II-HadesBiomes (the mod, with src/ and data/)" "README \"Install from scratch\", step 4"
fi
if [[ -f "$DEPS_PARENT/LuLPeg/lulpeg.lua" ]]; then
  commit="$(git_commit "$DEPS_PARENT/LuLPeg")"
  if [[ "$commit" == "$LULPEG_COMMIT" ]]; then ok "LuLPeg at ${LULPEG_COMMIT:0:7}"
  else warn "LuLPeg is at ${commit:0:7}, not ${LULPEG_COMMIT:0:7}" "git -C \"$DEPS_PARENT/LuLPeg\" checkout ${LULPEG_COMMIT:0:7}"
  fi
else miss "LuLPeg/lulpeg.lua" "README \"Install from scratch\", step 4"
fi
lpeg_so="$DEPS_PARENT/lpeg-1.0.2/lpeg.so"
if [[ -f "$lpeg_so" ]] && [[ -x "$LUA" ]] && \
    "$LUA" -e "assert(package.loadlib('$lpeg_so', 'luaopen_lpeg'))()" >/dev/null 2>&1; then
  ok "native LPeg (lpeg-1.0.2/lpeg.so loads)"
elif [[ -f "$lpeg_so" ]]; then warn "lpeg-1.0.2/lpeg.so doesn't load in Lua $LUA_VERSION" "rebuild it: README \"Install from scratch\", step 6"
else warn "no native LPeg: optional, builds take ~3.5 min instead of ~40 s" "README \"Install from scratch\", step 6"
fi

section "Thunderstore packages in $THUNDERSTORE_DIR"
need_fetch=0
for entry in "${THUNDERSTORE_PACKAGES[@]}"; do
  read -r ns name version _sha <<< "$entry"
  dir="$THUNDERSTORE_DIR/$ns-$name-$version"
  if [[ ! -f "$dir/manifest.json" ]]; then
    miss "$ns-$name-$version"
    need_fetch=1
    continue
  fi
  found="$(sed -n 's/.*"version_number"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' "$dir/manifest.json" | head -1)"
  if [[ "$found" == "$version" ]]; then ok "$ns-$name-$version"
  else miss "$ns-$name-$version (its manifest says $found)" "delete the folder and run tools/fetch_deps.sh"
  fi
done
(( need_fetch )) && printf '           -> tools/fetch_deps.sh downloads the missing packages\n'

(( QUIET && ! missing )) || echo
if (( missing )); then
  echo "check: $missing missing, $warnings warnings. The build can't run until the missing items are fixed."
  exit 1
fi
(( QUIET )) || echo "check: everything required is present ($warnings warnings)."
exit 0
