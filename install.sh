#!/usr/bin/env bash
# Install Zagreus' Journey through Modloader (docs/history.md, stage 7, is where this came from).
#   1. Offline (desktop Lua 5.2, nothing in the game changes): build Modloader with the mod and its 13 dependencies,
#      run the mod's own first-time setup and every sjson hook (tools/offline.lua install), record its runtime reads
#      (runtime), build the in-game Modloader folder, and load it once more with in-game file access (check).
#   2. Game install: link the mod's files and the copied Hades 1 files into Content, replace the hooked vanilla sjson
#      files, add Content/Scripts/Modloader, apply the lovely patches and hook Main.lua/RoomLogic.lua (docs/history.md, stage 6).
# Usage: ./install.sh build | apply | revert | log
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
CONTENT="$HOME/Library/Application Support/Steam/steamapps/common/Hades II/Hades II.app/Contents/Resources/Content"
H1="$HOME/Library/Application Support/Steam/steamapps/common/Hades/Game.macOS.app/Contents/Resources"
SAVES="$HOME/Library/Application Support/Supergiant Games/Hades II"
STATE="$HERE/install/state"
BUILD="$HERE/install/build"
LOG="$SAVES/Hades II.log"
# Pinned versions and the neighbouring folders: deps.sh (LUA, THUNDERSTORE_PACKAGES, dep_dir, DEPS_PARENT).
source "$HERE/deps.sh"
MOD="$DEPS_PARENT/Hades-II-HadesBiomes"
LPEG="$DEPS_PARENT/LuLPeg/lulpeg.lua"
# Native LPeg for the offline install and runtime passes, if built (docs/install.md); much faster than
# LuLPeg. ZJ_LPEG_SO= (empty) forces LuLPeg. The game always uses LuLPeg.
LPEG_SO="${ZJ_LPEG_SO-$DEPS_PARENT/lpeg-1.0.2/lpeg.so}"
[[ -n "$LPEG_SO" && -f "$LPEG_SO" ]] || LPEG_SO=""
MODLOADER_DIR="$CONTENT/Scripts/Modloader"
# Written by the launcher app (launcher/): start region and mod settings. Outside Content, so it can change any time.
SETTINGS="$HOME/Library/Application Support/ZagreusJourneyMac/settings.lua"
# The plugins the modloader loads: the Thunderstore packages in deps.sh, then the mod.
PLUGINS=()
for entry in "${THUNDERSTORE_PACKAGES[@]}"; do
  read -r ns name version _ <<< "$entry"
  PLUGINS+=("$THUNDERSTORE_DIR/$ns-$name-$version")
done
PLUGINS+=("$MOD")
OST_DIR="$(dep_dir NikkelM Hades_OST_for_the_Music_Maker)"
# Languages to install the mod's text for (space-separated; empty for none; default: all 15). Other languages keep
# vanilla text. The mod's text overflows the engine's string-intern table, and Russian nearly fills its text buffer,
# unless enginepatch enlarges them, so launch with ./play.sh (docs/pitfalls.md). Each language reached the main menu
# with enginepatch (2026-11-29).
ALL_TEXT_LANGS="en de el es fr it ja ko pl pt-BR ru tr uk zh-CN zh-TW"
read -ra TEXT_LANGS <<< "${ZJ_TEXT_LANGS-$ALL_TEXT_LANGS}"
# ZJ_TEXT_EXCLUDE: a grep -E regex of text placements to leave out (default: none). Without enginepatch, the most
# English that fits is '/Z_ModsNikkelMHadesBiomes[A-Za-z]+\.[a-zA-Z-]+\.sjson$|Z_CodexText|Z_HelpText'
# (no dialogue, codex or help text), and even then a profile load hangs.
ZJ_TEXT_EXCLUDE="${ZJ_TEXT_EXCLUDE-}"
# Scripts apply changes: the two the engine loads directly (hook lines), plus every Lovely patch target. Apply saves the
# list as $STATE/modified.txt and the originals in $STATE/orig/Scripts/; revert restores that list.
# Installs from before modified.txt existed used this fixed list.
LEGACY_MODIFIED=(Main.lua RoomLogic.lua CombatLogic.lua EncounterLogic.lua EventPresentation.lua FamiliarCostumeLogic.lua
  FamiliarCostumePresentation.lua KeepsakeLogic.lua MetaUpgradeCardScreenLogic.lua MetaUpgradeCardScreenPresentation.lua)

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

build_modloader() {
  (cd "$HERE" && uv run -q tools/build_modloader.py "$1" --root "$MODLOADER_DIR" --lpeg "$LPEG" "${@:2}" "${PLUGINS[@]}")
}

offline() {
  ZJ_LPEG_SO="$LPEG_SO" "$LUA" "$HERE/tools/offline.lua" "$1" "$MODLOADER_DIR" "$2" "$BUILD/staging" "$H1" > "$BUILD/$1.log" 2>&1 \
    || { tail -20 "$BUILD/$1.log" >&2; echo "offline $1 pass failed, see $BUILD/$1.log" >&2; exit 1; }
  tail -2 "$BUILD/$1.log"
}

# Desktop tests of modloader.lua's wrappers (well under a second). The LoadPackages test also runs every vanilla
# call with literal arguments, so it reads Content/Scripts (vanilla: build refuses to run while the mod is applied).
desktop_tests() {
  "$LUA" "$HERE/tools/test_launcher_settings.lua" "$BUILD/test-launcher-settings" > "$BUILD/test_launcher_settings.log" 2>&1 \
    || { cat "$BUILD/test_launcher_settings.log" >&2; echo "tools/test_launcher_settings.lua failed" >&2; exit 1; }
  "$LUA" "$HERE/tools/test_package_hooks.lua" "$CONTENT/Scripts" > "$BUILD/test_package_hooks.log" 2>&1 \
    || { cat "$BUILD/test_package_hooks.log" >&2; echo "tools/test_package_hooks.lua failed" >&2; exit 1; }
  echo "desktop tests: passed"
}

# The install pass (14 s with native LPeg, ~3 min without) depends only on: the install modloader (Modloader, plugin code, LuLPeg, install config), the
# plugins' data folders, offline.lua, the Lua binary, and the vanilla Hades II / Hades 1 files it reads. If none of
# those changed, reuse its output. Data folders and game files are fingerprinted by path, size and mtime; code by hash.
# ZJ_NO_CACHE=1 always reruns it.
install_pass_key() {
  local sources
  sources="$("$LUA" -e "for _, d in pairs(dofile('$BUILD/install-modloader/plugin_data_sources.lua')) do print(d) end" | sort)"
  {
    (cd "$BUILD/install-modloader" && find . -type f -print0 | sort -z | xargs -0 shasum -a 256)
    shasum -a 256 "$HERE/tools/offline.lua" "$LUA" ${LPEG_SO:+"$LPEG_SO"}
    while read -r dir; do
      [[ -n "$dir" ]] && find "$dir" -type f -exec stat -f '%N %z %m' {} + | sort
    done <<< "$sources"
    find "$CONTENT/Scripts" "$CONTENT/Game" "$H1/Content" -type f -not -path "$MODLOADER_DIR/*" -exec stat -f '%N %z %m' {} + | sort
  } | shasum -a 256 | cut -d' ' -f1
}

install_pass() {
  local cache="$HERE/install/cache/install-pass" key
  key="$(install_pass_key)"
  if [[ -z "${ZJ_NO_CACHE-}" && -f "$cache/key" && "$(cat "$cache/key")" == "$key" ]]; then
    cp -Rc "$cache/staging" "$BUILD/staging"
    cp "$cache/install.log" "$BUILD/install.log"
    echo "install pass: reused (inputs unchanged; ZJ_NO_CACHE=1 reruns it)"
    return
  fi
  offline install "$BUILD/install-modloader"
  rm -rf "$cache"
  mkdir -p "$cache"
  cp -Rc "$BUILD/staging" "$cache/staging"   # APFS clones: no extra disk space until one copy changes
  cp "$BUILD/install.log" "$cache/install.log"
  echo "$key" > "$cache/key"
}

build() {
  [[ -d "$STATE" ]] && { echo "The mod is applied; the offline passes read vanilla files. Revert first." >&2; exit 1; }
  "$HERE/tools/check.sh" --quiet || { echo "Fix the above first (tools/check.sh shows everything)." >&2; exit 1; }
  rm -rf "$BUILD"
  mkdir -p "$BUILD"
  desktop_tests
  # What a Hell2Modding user sets in the mod manager: where Hades is, and run the first-time setup.
  cat > "$BUILD/install_config.lua" <<EOF
return {
	["NikkelM-Zagreus_Journey.cfg"] = {
		["config.debugging|hadesGameFolder"] = "$H1",
		["config.debugging|firstTimeSetup"] = true,
	},
}
EOF
  build_modloader "$BUILD/install-modloader" --config-values "$BUILD/install_config.lua"
  install_pass
  # Audio (docs/engine-facts.md): the engine only loads voice banks named in Audio.sjson's Actors, so list the
  # mod's. And place the Hades OST mod's bank, which it loads from its plugins_data with rom.audio.load_bank;
  # Modloader serves load_bank by loading the same-named bank from Content/Audio/Desktop.
  (cd "$HERE" && uv run -q tools/add_voice_actors.py "$CONTENT/Game/Audio.sjson" "$BUILD/staging/placements.tsv" \
    "$BUILD/staging/Content/Game/Audio.sjson")
  printf 'replace\t%s\t%s\n' "$BUILD/staging/Content/Game/Audio.sjson" "Game/Audio.sjson" >> "$BUILD/staging/placements.tsv"
  for bank in "$OST_DIR"/plugins_data/Audio/*.bank; do
    printf 'add\t%s\t%s\n' "$bank" "Audio/Desktop/$(basename "$bank")" >> "$BUILD/staging/placements.tsv"
  done
  offline runtime "$BUILD/install-modloader"
  # The mod records "install screen shown" in cache/hiddenConfig.sjson, but Modloader can't write files in the game and
  # the game restarts Lua on each return to the hub, so the screen would show every time. Mark it shown here; the
  # failure screens still open (they also trigger on IsValidInstallation=false), and this script reports validity.
  hidden="$BUILD/staging/root/plugins_data/NikkelM-Zagreus_Journey/cache/hiddenConfig.sjson"
  sed -i '' 's/HasShownSuccessfulInstallScreen=false/HasShownSuccessfulInstallScreen=true/' "$hidden"
  grep -q 'HasShownSuccessfulInstallScreen=true' "$hidden" || { echo "Couldn't mark the install screen as shown in $hidden" >&2; exit 1; }
  # The runtime pass only sees the main-menu load. Handlers that run on a profile load (e.g. the mod's OnAnyLoad reads
  # cache/sjsonLoads.sjson) need the mod's cache files too, so serve all of them.
  cp "$BUILD/staging/runtime_reads.txt" "$BUILD/staging/vfs_list.txt"
  (cd "$BUILD/staging/root" && find plugins_data -path '*/cache/*' -type f) | while read -r rel; do
    printf '%s\t%s\n' "$MODLOADER_DIR/$rel" "$BUILD/staging/root/$rel"
  done | grep -vxFf "$BUILD/staging/runtime_reads.txt" >> "$BUILD/staging/vfs_list.txt" || true
  build_modloader "$BUILD/Modloader" --config-values "$BUILD/staging/config_values.lua" \
    --vfs-list "$BUILD/staging/vfs_list.txt" --exists-list "$BUILD/staging/exists.txt" \
    --extra "$BUILD/staging/package_overrides.tsv" --extra "$BUILD/staging/decoded_index.lua" \
    --decoded-dir "$BUILD/staging/decoded"
  rm -f "$BUILD/Modloader/plugin_data_sources.lua"
  offline check "$BUILD/Modloader"
  echo "Built $BUILD/Modloader; $(wc -l < "$BUILD/staging/placements.tsv") files to place in Content."
}

apply() {
  require_not_running
  [[ -d "$STATE" ]] && { echo "Already applied (state dir exists). Run revert first." >&2; exit 1; }
  [[ -e "$MODLOADER_DIR" ]] && { echo "Refusing to overwrite $MODLOADER_DIR" >&2; exit 1; }
  [[ -f "$BUILD/Modloader/plugins.lua" && -f "$BUILD/staging/placements.tsv" ]] || { echo "Run ./install.sh build first." >&2; exit 1; }

  local backup="$HERE/../save-backups/hades2-$(date +%Y%m%d-%H%M%S)-pre-install"
  mkdir -p "$backup"
  cp -Rp "$SAVES" "$backup/"
  echo "Saves backed up to $backup"

  mkdir -p "$STATE/orig/Scripts"
  # Revert checks Content against this (tools/content_snapshot.py), so it's taken before anything changes.
  (cd "$HERE" && uv run -q tools/content_snapshot.py take "$CONTENT" "$STATE/content-snapshot.json")
  { echo Main.lua; echo RoomLogic.lua; (cd "$HERE" && uv run -q tools/apply_lovely.py targets "${PLUGINS[@]}"); } \
    | awk '!seen[$0]++' > "$STATE/modified.txt"
  local MODIFIED
  read -ra MODIFIED <<< "$(tr '\n' ' ' < "$STATE/modified.txt")"
  for f in "${MODIFIED[@]}"; do
    cp -p "$CONTENT/Scripts/$f" "$STATE/orig/Scripts/$f"
  done
  echo "$MODLOADER_DIR" > "$STATE/modloader-dir.txt"

  grep -vE $'\tGame/Text/' "$BUILD/staging/placements.tsv" > "$STATE/placements.tsv" || true
  local lang
  for lang in ${TEXT_LANGS[@]+"${TEXT_LANGS[@]}"}; do
    grep -F $'\tGame/Text/'"$lang/" "$BUILD/staging/placements.tsv" \
      | grep -vE "${ZJ_TEXT_EXCLUDE:-^$}" >> "$STATE/placements.tsv" || true
  done
  echo "Placing $(wc -l < "$STATE/placements.tsv" | tr -d ' ') of $(wc -l < "$BUILD/staging/placements.tsv" | tr -d ' ') files (text: ${ZJ_TEXT_LANGS-all})"
  (cd "$HERE" && uv run -q tools/place_files.py apply "$STATE/placements.tsv" "$CONTENT" "$STATE/placed")
  cp -Rp "$BUILD/Modloader" "$MODLOADER_DIR"
  (cd "$HERE" && uv run -q tools/apply_lovely.py apply "$CONTENT/Scripts" "${PLUGINS[@]}")

  # Hell2Modding loads plugins just before Main.lua runs, then fires pre-import for it.
  add_line top "$CONTENT/Scripts/Main.lua" \
    "ModloaderRoot = \"$MODLOADER_DIR\"; ModloaderSettings = \"$SETTINGS\"; local modloaderOk, modloaderErr = pcall( function() assert( loadfile( ModloaderRoot .. \"/modloader.lua\" ) )(); Modloader.Start() end ); ModloaderBootError = not modloaderOk and tostring( modloaderErr ) or nil"
  add_line bottom "$CONTENT/Scripts/Main.lua" 'if Modloader then Modloader.PostImport( "Main.lua" ) end'
  add_line top "$CONTENT/Scripts/RoomLogic.lua" 'if Modloader then Modloader.PreImport( "RoomLogic.lua" ) end'
  add_line bottom "$CONTENT/Scripts/RoomLogic.lua" \
    'if ModloaderBootError then LoadPackages({ Name = "ModloaderLog_boot_failed_" .. string.gsub( string.sub( ModloaderBootError, 1, 150 ), "[^%w%-]", "_" ), IgnoreAssert = true }) end; if Modloader then Modloader.PostImport( "RoomLogic.lua" ) end'
  echo "Applied. Modified Scripts: ${MODIFIED[*]}. Added: $MODLOADER_DIR and the files in $STATE/placed/added.txt."
}

revert() {
  require_not_running
  [[ -d "$STATE" ]] || { echo "Nothing to revert." >&2; exit 1; }
  if [[ -f "$STATE/modloader-dir.txt" && "$(cat "$STATE/modloader-dir.txt")" == "$CONTENT/Scripts/Modloader" ]]; then
    rm -rf "$CONTENT/Scripts/Modloader"
  fi
  (cd "$HERE" && uv run -q tools/place_files.py revert "$CONTENT" "$STATE/placed")
  local MODIFIED=("${LEGACY_MODIFIED[@]}")
  [[ -f "$STATE/modified.txt" ]] && read -ra MODIFIED <<< "$(tr '\n' ' ' < "$STATE/modified.txt")"
  for f in "${MODIFIED[@]}"; do
    [[ -f "$STATE/orig/Scripts/$f" ]] && cp -p "$STATE/orig/Scripts/$f" "$CONTENT/Scripts/$f"
  done
  if [[ ! -f "$STATE/content-snapshot.json" ]]; then
    echo "No pre-apply snapshot (applied before revert checks existed); not checked."
  elif ! (cd "$HERE" && uv run -q tools/content_snapshot.py compare "$CONTENT" "$STATE/content-snapshot.json"); then
    # Keep the originals and lists for repair; Steam's "Verify integrity of game files" also restores vanilla.
    local kept="$HERE/install/state-failed-$(date +%Y%m%d-%H%M%S)"
    mv "$STATE" "$kept"
    echo "Revert left Content different from before apply (above). Originals kept in $kept." >&2
    exit 1
  fi
  rm -rf "$STATE"
  echo "Reverted."
}

log() {
  grep -nE "MacPortSpike|World::Begin|Script error|rror code|Assert" "$LOG" \
    | grep -vE "gamecontrollerdb|\.bank -- rb|Familiar\.pkg_manifest|(LaunchScreen|InGameUI|MainMenuScreen|CloudSyncDialog|RemoteProfileScreen)\.sjson" \
    | sed "s|$CONTENT|<C>|g" || true
}

case "${1:-}" in
  build) build ;;
  apply) apply ;;
  revert) revert ;;
  log) log ;;
  *) echo "Usage: $0 build | apply | revert | log" >&2; exit 1 ;;
esac
