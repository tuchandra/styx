# How it works

Three pieces stand in for Hell2Modding.

1. **The offline build** (`./install.sh build`, `tools/offline.lua`). Desktop Lua 5.2 runs the game's real scripts with the mod loaded, just as Hell2Modding would on first launch:
   - The mod's first-time setup copies the Hades 1 files it needs.
   - Every `sjson.hook` the mod and its dependencies register runs against the vanilla data file; the hooked result becomes a replacement file.
   - A second pass records what the mod reads at runtime: files, existence checks and sjson decodes. The modloader serves these in-game, because the game's Lua has no `io`.
   - A last pass loads the finished bundle with only in-game file access, to check it.
2. **The install** (`./install.sh apply`):
   - It hard-links the mod's files and the copied Hades 1 files into the game's `Content` folder (about 1,400 files, no extra disk) and swaps in the hooked data files.
   - It adds `Content/Scripts/Modloader/`, applies the Lovely patches (source edits to 11 game scripts), found like lovely-lib does: every plugin's `lovely/*.toml`, plugins sorted by name. The list of changed scripts is saved in `install/state/modified.txt` for `revert` and adds one hook line each to the top and bottom of `Main.lua` and `RoomLogic.lua`.
   - It records the originals, so `revert` restores everything. Before changing anything it takes a snapshot of `Content` (`tools/content_snapshot.py`: SHA-256 of `Scripts/` and `Game/`, path and size of the rest), and `revert` fails if `Content` doesn't match it afterwards. It names the differing files and keeps the originals in `install/state-failed-<timestamp>/`.
3. **At launch** (`./play.sh`):
   - **The modloader** (`modloader/modloader.lua`) is Hell2Modding's Lua side, written in Lua. It loads the 14 plugins in dependency order, each in its own environment, provides `rom.*`, fires the import hooks, and serves recorded files.
   - **enginepatch** (`enginepatch/`, one `.c` file per fix) is a dylib injected with `DYLD_INSERT_LIBRARIES`, which the Steam build's entitlements allow. It covers Hell2Modding's native-code (C++) side:
     - it replaces the engine's string table with one 8× larger;
     - it fixes FMOD lookups by GUID;
     - it enlarges one engine function's stack frame, so large attached-obstacle trees don't crash it;
     - it applies the mod's package override lists in the engine's `LoadPackage`, as Hell2Modding does;
     - it guards `Obstacle::IsObscuring` against obstacles with no animation, as Hell2Modding does;
     - it raises each thread's frame allocator from 200 KB to 20 MB, as Hell2Modding does;
     - it runs Hell2Modding's tether solver for `rom.tethers`, registered in Lua after `luaL_openlibs`;
     - it draws flashes and outlines on Bink-animated things, and queues outlines for sprites and Bink things, as Hell2Modding's `bink_rendering` and `sprite_outline` do.
   - **Engine options**: `/LuaMemoryPoolSize=0 /AudioMemoryPoolSize=0 /AudioMemoryPoolVoiceSize=0` remove the fixed Lua and FMOD memory pools, as Hell2Modding does.

## Hell2Modding features and their Mac equivalents

| The mod uses (Hell2Modding) | Mac equivalent | Status |
|---|---|---|
| Plugin loading, `rom.mods`, `_PLUGIN`, `rom.on_import` | The modloader | Works |
| ModUtil, ENVY, ReLoad, Chalk, DemonDaemon, SJSON | Run unchanged under the modloader | Works |
| `sjson.hook` (`on_sjson_read_as_string`) | Run offline; the results replace the vanilla files. Matched like Hell2Modding: a hook applies to every file whose path contains the hook's path | Works |
| First-time setup (copies Hades 1 files) | Run offline; the copies become hard links in `Content` | Works |
| `register_sjson_file`, `register_plugin_file` | Files placed in `Content`; the engine scans its folders | Works |
| `load_package_overrides_set` (native `LoadPackage` hook) | enginepatch hooks the same function; the lists come from `package_overrides.tsv` (offline build) | Works |
| `Obstacle::IsObscuring` null-animation guard | enginepatch, same guard | Works |
| Lovely patches | `tools/apply_lovely.py` on the script files | Works |
| `io` reads at runtime | Recorded files, existence index, decode cache | Works |
| String-intern table 8× larger | enginepatch, `replace` mode | Works |
| Lua and FMOD memory pools set to 0 | Engine command-line options | Works |
| Voice banks load without an actor check | Actors added to `Game/Audio.sjson` (`tools/add_voice_actors.py`) | Works |
| `rom.audio.load_bank` | The modloader loads a package of the same name, which also loads `Audio/Desktop/<name>.bank` | Works |
| FMOD `getEvent` hook (GUID events) | dyld `__interpose` in enginepatch | Works |
| (Windows doesn't crash here) | enginepatch patch: `Obstacle::UpdateSortScore` stack frame 816 → 4080 bytes | Works |
| `print` replaced for the whole Lua state | The modloader sets `_G.print`, logged as `ModloaderLog_print_…` | Works |
| `rom.tethers` (`tethers.cpp`) | enginepatch, the same solver and hooks; Lua gets it as the global `EnginepatchTethers` | Works (play-tested: Bone Hydra's chains, Brimstone crystals) |
| Bink drawables use the flash/outline shader (`bink_rendering.cpp`) | enginepatch: the engine's YRB flasher effects, and its unused `OutlineBink` shader in the editor-only outline slot ([Engine facts](engine-facts.md)) | Works (play-tested) |
| 2D outlines (`sprite_outline.cpp`: `AddOutline` on sprites, `HighlightTopAnimOnly`) | enginepatch replaces `AddOutline`/`RemoveOutline` and queues `OutlineSystem` requests | Works (play-tested) |
| Thread frame allocator 200 KB → 20 MB | enginepatch, the same two constants in `ThreadBumpAllocator`'s constructor | Works |
| `sStringsBuffer` / `sTempStringsBuffer` 8× | enginepatch replaces the two functions that write into them, on 56 MB and 2 MB buffers | Works (all languages to the menu, French profile load seen; Russian needs 99% of the original) |
| zh-TW line breaks and Latin line spacing | None (inlined on Mac) | Won't do ([Status](status.md)) |
| ImGui settings overlay | The launcher app writes a settings file the modloader reads at launch | Untested in game ([Next steps](status.md#next-steps)) |

## Tools

| File | What it does |
|---|---|
| `play.sh` | Launch the game with the mod (enginepatch and memory options) |
| `launcher/` | The launcher app (SwiftUI). `launcher/build.sh` builds `launcher/ZJLauncher.app` |
| `tools/test_launcher_settings.lua` | Offline check of the modloader's settings overlay and run-start debug switches |
| `tools/test_package_hooks.lua` | Offline check of the modloader's `LoadPackages` wrapper, including every vanilla call with literal arguments |
| `install.sh` | `build` (offline), `apply`, `revert`, `log` (grep the game log) |
| `modloader/modloader.lua` | The modloader, the Lua side of Hell2Modding |
| `modloader/debug_switches.lua` | The `debug.lua` switches ([Debug switches](settings-and-debugging.md#debug-switches)); loaded by `modloader.lua`, copied next to it by the build |
| `tools/offline.lua` | The offline `install`, `runtime` and `check` passes; `ZJ_PROBE`/`ZJ_SCRIPTS` ([Debug switches](settings-and-debugging.md#debug-switches)) |
| `tools/build_allowlist.lua` | The stated reason for every difference from Hell2Modding the build accepts ([Pitfalls](pitfalls.md), "Build checks") |
| `tools/build_modloader.py` | Builds the modloader folder: plugins, recorded files, indexes |
| `tools/place_files.py` | Hard-links or replaces files in `Content`, and reverts them |
| `tools/content_snapshot.py` | Snapshot of `Content` taken by `apply`, compared by `revert` |
| `tools/apply_lovely.py` | Lovely patches on script files (a port of lovely-lib `19f5a98`) |
| `tools/add_voice_actors.py` | Adds the mod's voice banks to `Audio.sjson` Actors |
| `enginepatch/` | The enginepatch dylib, one file per fix: `string_intern.c`, `text_buffers.c`, `audio.c` (FMOD), `package_overrides.c`, `bink_rendering.c`, `sprite_outlines.c`, `tethers.c`, `crash_fixes.c`. Every game address is in `addresses.h`; the patching helpers are in `common.c`. `main.c` lists the environment variables at its top (also under [Debug switches](settings-and-debugging.md#debug-switches)) |
| `deps.sh` | Every pinned input: Thunderstore packages (with SHA-256), mod and LuLPeg commits, Lua/LPeg downloads, the Hades II build ID |
| `tools/check.sh` | Checks that everything the build needs is present and at the pinned version; `--quiet` prints only problems |
| `tools/fetch_deps.sh` | Downloads the Thunderstore packages, checksum-verified |
| `tools/practice.py` | Practice registry: `keep` a room checkpoint, `list` them, `load` one into Profile4 and launch |
| `tools/save_info.py` | Describes a save file (run, room, fear, loadout, boons); read-only |
| `tools/crash_report.py` | Summarises the newest crash: stack, room, enginepatch log |
| `tools/build_enginepatch.sh` | Builds enginepatch; safe while the game runs |
| `tools/launch.sh` | `start <observe\|replace> <log-name> [options]`, `quit` |
| `tools/launch_check.sh` | A Steam launch to the menu: passes on `Launch took` within 10 s (vanilla installs only) |
| `tools/click.c` | Clicks a screen point (`clang -framework ApplicationServices -o enginepatch/build/click tools/click.c`) |
