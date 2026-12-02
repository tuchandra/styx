# Zagreus' Journey on native Mac Hades II

[Zagreus' Journey](https://thunderstore.io/c/hades-ii/p/NikkelM/Zagreus_Journey/) (NikkelM) brings Hades 1's regions into Hades II. It's built on Hell2Modding, a Windows-only native mod loader. This repo runs the unchanged mod (1.3.1) and its 13 dependencies on the native Mac Steam build. Each Hell2Modding feature the mod uses gets its Mac equivalent. The game's executable is never changed on disk: enginepatch patches it in memory at launch.

How we got here: [docs/history.md](docs/history.md).

## Status (2026-11-29)

**Works: a full run, cleared (play-tested 2026-11-28):**
- the main menu with the mod's logo, and the "installation successful" screen;
- Tartarus, Asphodel, Elysium and Styx, with their minibosses, shops and bosses (Megaera, the Bone Hydra, Theseus and Asterius, Hades), then the surface ending with Persephone;
- death back to the Crossroads;
- Hades 1 voices, music (regions, shop, bosses) and Hades 1's original effects;
- all English text, including the full dialogue; the mod's text in all 15 languages reaches the main menu, and a profile loaded in French showed French menus (2026-11-29);
- the Hades 1 keepsakes (SharedKeepsakePort): names, descriptions and icons;
- (play-tested 11-29) tethers: the Bone Hydra's necks stay attached, and break apart when a head dies;
- (play-tested 11-29) the white flash on Hades 1 enemies, and outlines on sprites and Bink-animated enemies, including elites' outlines in a normal run; tethers (the Bone Hydra's chains, the Brimstones' crystals).

**Replaced:** the in-game mod settings overlay (Hell2Modding's ImGui, "press Insert"). The launcher app sets the same settings; see [Settings](#changing-the-mods-settings).

**Won't do:** under Traditional Chinese (zh-TW), the mod's untranslated English text can overflow its text boxes: the zh-TW line-break rules forbid breaking at a space. Hell2Modding hooks `CanStartLine`/`CanEndLine`; on Mac those are inlined into text layout. Fixing it means patching that layout code; without someone who reads Traditional Chinese to check the result, it isn't planned.

**Same as on Windows (not port issues):** `ZagreusField_3936` ("I do not appreciate that!", Hydra fight) logs FMOD error 74: it isn't in Hades II's Zagreus voice bank, the mod's banks, or the mod's list of usable Zagreus lines (`ZagreusFieldVoicelines.lua`). The mod's newly written lines (`/VO/Modsnikkelmhadesbiomescustom*`) also log error 74; they have no recording on PC either, the cue names only key the text.

**Untested:** the launcher's mod settings, other weapons and keepsakes in these regions, the max-bond keepsake stickers, the Erebus challenge rooms, and runs past the first clear (the mod's later story and its Dream Dive integration).

## Play

**With the launcher app:** `launcher/build.sh` once (or after changing it), then `open launcher/ZJLauncher.app`. Keep the app inside this repo: it finds the scripts by walking up from its own location.
- **Play** backs up the saves, then runs `play.sh`. **Close game** runs `tools/launch.sh quit`.
- **Mod settings**: the toggles from the mod's config.
- **Install**: build and install, rebuild and reinstall, or remove (`install.sh`). The output appears in the log box.

**From the terminal:**

```
./play.sh
```

`play.sh` starts Hades II with enginepatch and the memory options, and returns once the main menu is up. Pick PLAY → your profile. Quit from the game's menu, or with `tools/launch.sh quit`, which force-quits after 15 s.

**Never launch from Steam while the mod is installed.** It hangs on the title screen. See [Pitfalls](#pitfalls-traps-and-quirks).

`ENGINEPATCH_AUDIO=1 ./play.sh` also logs every sound bank and voice bank load, and every FMOD event looked up by GUID. The logs go to `enginepatch/logs/play-<timestamp>.log`.

## Install from scratch

**On a fresh Mac.** These commands set up everything the build needs. Every pinned version and checksum is in `deps.sh`. They were checked on 2026-11-28. Everything goes in one parent folder, here `~/code/hades`. The scripts only need the other folders to sit next to this repo.

1. **Both games, from Steam:** Hades II and Hades (the Mac version). Launch each once.
   - enginepatch only works with one Hades II build. Check you have it: `dwarfdump --uuid ~/Library/Application\ Support/Steam/steamapps/common/Hades\ II/Hades\ II.app/Contents/MacOS/Hades\ II` must print `35CD2E50-2D78-3A63-835B-3EB1224C6D65`.
   - Any other build needs new addresses in `enginepatch/enginepatch.c` first (Pitfalls, "Launching").
2. **Tools:** Xcode's command-line tools (`clang`, `swift`) and `uv`. The build's Python scripts use uv, which fetches its own Python.
   ```
   xcode-select --install
   curl -LsSf https://astral.sh/uv/install.sh | sh     # or: brew install uv
   ```
3. **Lua 5.2.4,** the game's Lua version, installed to `~/.local/lua52`:
   ```
   cd /tmp && curl -fLO https://www.lua.org/ftp/lua-5.2.4.tar.gz
   shasum -a 256 lua-5.2.4.tar.gz   # b9e2e4aad6789b3b63a056d442f7b39f0ecfca3ae0f1fc0ae4e9614401b69f4b
   tar xzf lua-5.2.4.tar.gz && cd lua-5.2.4 && make macosx && make install INSTALL_TOP="$HOME/.local/lua52"
   ```
4. **This repo, the mod, and LuLPeg:**
   - The mod's `data/` folder is 1.8 GB; its git history is another 9 GB.
   - Fetching only the tested commit skips the history.
   ```
   mkdir -p ~/code/hades && cd ~/code/hades
   git clone <this repo> mac-port-spike
   mkdir Hades-II-HadesBiomes && cd Hades-II-HadesBiomes && git init -q \
     && git fetch --depth 1 https://github.com/NikkelM/Hades-II-HadesBiomes.git a32dda827b1e108fa47cb5f89f22c258a3622925 \
     && git checkout -q FETCH_HEAD && cd ..
   git clone https://github.com/pygy/LuLPeg.git && git -C LuLPeg checkout -q f07f5be
   ```
5. **The mod's 13 dependencies,** from Thunderstore:
   ```
   mac-port-spike/tools/fetch_deps.sh
   ```
   It downloads each package at the version pinned in `deps.sh`, checks the download against the pinned SHA-256, and unzips it into `thunderstore-deps/<namespace>-<name>-<version>/`. It prints each URL and folder, and skips packages already there. These are the newest versions, not the mod's listed minimums, which conflict (docs/history.md, stage 7).
6. **Native LPeg** (optional; the build takes ~40 s with it, ~3.5 min without):
   ```
   curl -fLO https://www.inf.puc-rio.br/~roberto/lpeg/lpeg-1.0.2.tar.gz
   shasum -a 256 lpeg-1.0.2.tar.gz   # 48d66576051b6c78388faad09b70493093264588fcd0f258ddaab1cdd4a15ffe
   tar xzf lpeg-1.0.2.tar.gz && rm lpeg-1.0.2.tar.gz && cd lpeg-1.0.2 \
     && cc -O2 -bundle -undefined dynamic_lookup -I"$HOME/.local/lua52/include" lpcap.c lpcode.c lpprint.c lptree.c lpvm.c -o lpeg.so \
     && cd ..
   ```
7. **Check:** `mac-port-spike/tools/check.sh` lists anything still missing or at the wrong version, and how to fix it. `install.sh build` runs it first too.
8. **Build and install** (below). Then optionally build the launcher with `mac-port-spike/launcher/build.sh`.

The result, in `~/code/hades/`: `mac-port-spike/`, `Hades-II-HadesBiomes/`, `thunderstore-deps/` (13 folders), `LuLPeg/` and `lpeg-1.0.2/`.

**Build and install,** in `mac-port-spike/`, with the game closed:

```
./install.sh build     # offline, ~40 s (~3.5 min without native LPeg); changes nothing in the game
./install.sh apply     # backs up saves, then installs into the game's Content folder
./play.sh             # builds the enginepatch dylib on first use
```

**To uninstall:** `./install.sh revert`. Mind the run-checkpoint rule under Pitfalls first.

**To rebuild** (after changing the modloader, the mod or its dependencies): `./install.sh revert`, then `build`, then `apply`. The build reads the game's own files, so it refuses to run while the mod is applied.

**Build speed:**
- **Native LPeg.** About 96% of the install pass was LuLPeg, the pure-Lua parser. With `../lpeg-1.0.2/lpeg.so` present, the install and runtime passes use the C library instead (183 s → 14 s). The game and the check pass still use LuLPeg. `ZJ_LPEG_SO=` (empty) forces LuLPeg.
- **Install-pass cache.** If the pass's inputs are unchanged, its output is reused from `install/cache/install-pass/`, and a build takes about 10 seconds. The inputs are the install pass's modloader build, the plugins' data folders, `offline.lua`, the Lua binary, LPeg, and the Hades II / Hades 1 files it reads. `ZJ_NO_CACHE=1` reruns it.

## How it works

Three pieces stand in for Hell2Modding.

1. **The offline build** (`./install.sh build`, `tools/offline.lua`). Desktop Lua 5.2 runs the game's real scripts with the mod loaded, just as Hell2Modding would on first launch:
   - The mod's first-time setup copies the Hades 1 files it needs.
   - Every `sjson.hook` the mod and its dependencies register runs against the vanilla data file; the hooked result becomes a replacement file.
   - A second pass records what the mod reads at runtime: files, existence checks and sjson decodes. The modloader serves these in-game, because the game's Lua has no `io`.
   - A last pass loads the finished bundle with only in-game file access, to check it.
2. **The install** (`./install.sh apply`):
   - It hard-links the mod's files and the copied Hades 1 files into the game's `Content` folder (about 1,400 files, no extra disk) and swaps in the hooked data files.
   - It adds `Content/Scripts/Modloader/`, applies the Lovely patches (source edits to 8 game scripts) and adds one hook line each to the top and bottom of `Main.lua` and `RoomLogic.lua`.
   - It records the originals, so `revert` restores everything. Before changing anything it takes a snapshot of `Content` (`tools/content_snapshot.py`: SHA-256 of `Scripts/` and `Game/`, path and size of the rest), and `revert` fails if `Content` doesn't match it afterwards. It names the differing files and keeps the originals in `install/state-failed-<timestamp>/`.
3. **At launch** (`./play.sh`):
   - **The modloader** (`modloader/modloader.lua`) is Hell2Modding's Lua side, written in Lua. It loads the 14 plugins in dependency order, each in its own environment, provides `rom.*`, fires the import hooks, and serves recorded files.
   - **enginepatch** (`enginepatch/enginepatch.c`) is a dylib injected with `DYLD_INSERT_LIBRARIES`, which the Steam build's entitlements allow. It covers Hell2Modding's native-code (C++) side:
     - it replaces the engine's string table with one 8× larger;
     - it fixes FMOD lookups by GUID;
     - it enlarges one engine function's stack frame, so large attached-obstacle trees don't crash it;
     - it applies the mod's package override lists in the engine's `LoadPackage`, as Hell2Modding does;
     - it guards `Obstacle::IsObscuring` against obstacles with no animation, as Hell2Modding does;
     - it raises each thread's frame allocator from 200 KB to 20 MB, as Hell2Modding does;
     - it runs Hell2Modding's tether solver for `rom.tethers`, registered in Lua after `luaL_openlibs`;
     - it draws flashes and outlines on Bink-animated things, and queues outlines for sprites and Bink things, as Hell2Modding's `bink_rendering` and `sprite_outline` do.
   - **Engine options**: `/LuaMemoryPoolSize=0 /AudioMemoryPoolSize=0 /AudioMemoryPoolVoiceSize=0` remove the fixed Lua and FMOD memory pools, as Hell2Modding does.

### Hell2Modding features and their Mac equivalents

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
| Bink drawables use the flash/outline shader (`bink_rendering.cpp`) | enginepatch: the engine's YRB flasher effects, and its unused `OutlineBink` shader in the editor-only outline slot (Engine facts) | Works (play-tested) |
| 2D outlines (`sprite_outline.cpp`: `AddOutline` on sprites, `HighlightTopAnimOnly`) | enginepatch replaces `AddOutline`/`RemoveOutline` and queues `OutlineSystem` requests | Works (play-tested) |
| Thread frame allocator 200 KB → 20 MB | enginepatch, the same two constants in `ThreadBumpAllocator`'s constructor | Works |
| `sStringsBuffer` / `sTempStringsBuffer` 8× | enginepatch replaces the two functions that write into them, on 56 MB and 2 MB buffers | Works (all languages to the menu, French profile load seen; Russian needs 99% of the original) |
| zh-TW line breaks and Latin line spacing | None (inlined on Mac) | Won't do (Status) |
| ImGui settings overlay | The launcher app writes a settings file the modloader reads at launch | Untested in game (Next steps) |

## Changing the mod's settings

The settings are the ones in `../Hades-II-HadesBiomes/src/config.lua`:
- Gameplay: keep the Hades 1 regions out of Dream Dives.
- Accessibility: Goddess Mode (lower enemy health and armour), and fade to black instead of white before Hades.
- Speedrunning options.
- Cheats: unlock incantations, cosmetics or keepsakes.
- Debugging.

The build's values (all defaults) are in `Content/Scripts/Modloader/config_values.lua`. On top of those, the **launcher** writes `~/Library/Application Support/ZagreusJourneyMac/settings.lua` (and its own `settings.json`). That file is outside `Content`, so it survives `apply` and can change while the game runs. `install.sh apply` puts its path in `ModloaderSettings` on the `Main.lua` hook line.
- **Mod settings** in it override `config_values.lua` when the plugins load, so they take effect at the next launch. They're all read by the mod's Lua at runtime, so no rebuild is needed. The launcher leaves out the debugging section and the fresh-file speedrun option (it can break a real save's progression).
- Offline check: `~/.local/lua52/bin/lua tools/test_launcher_settings.lua <scratch dir>`.

## Debug switches

For reproducing on purpose what normal play shows only now and then. Create `~/Library/Application Support/ZagreusJourneyMac/debug.lua` (next to the launcher's `settings.lua`; outside `Content`, so no game file changes):

```lua
return { outlineEnemies = true, flashEnemies = true }
```

- `outlineEnemies`: every unit gets a magenta outline when it spawns (`AddOutline`). Units include breakables, NPCs and familiars, not only enemies.
- `flashEnemies`: every unit flashes white every 2 seconds (`Flash`).
- `startRoom = "X_Boss01"`: the next run from the Crossroads door starts in that room, with the earlier regions marked as reached and no boons. The modloader wraps `StartNewRun`: only the mod's door run (`StartingBiome = "Tartarus"`, no room name or bounty) is changed, by setting `StartingBiome` and `RunOverrides` (`EnteredBiomes`, `BiomesReached`) as the mod's own debug region trials do (`BountyData.lua`, `…BasePackageBountyBiome*`). Read at every run start, so it can change while the game runs. For testing one fight without a full run. Boss rooms: `A_Boss01` (Megaera), `X_Boss01` (Bone Hydra), `Y_Boss01` (Theseus and Asterius), `D_Boss01` (Hades); the rooms before the first three are `A_PreBoss01`, `X_PreBoss01`, `Y_PreBoss01`. The region time limit vow (if on) gets its usual time, which only a region's first room grants. Remove it afterwards, or every run starts there.
- `heroHealth = 1000, heroMana = 1000`: at every run start, Melinoë's max life and magic go up to those values (full), through the same hidden traits a max-life or max-magic reward adds. With `startRoom`, a boss can be fought without boons.
- `explainItems = { "<WorldUpgrade name>", … }`: when the Cauldron opens, log whether each of those incantations' requirements passes (`ModloaderLog_debug_explain_…`). Note the Cauldron also reveals at most 3 new items per tab per night.

The modloader reads the file at each run start, unit spawn and Cauldron opening, so edits apply while the game runs. Delete the file to turn everything off. The first use of each switch per unit type is logged (`ModloaderLog_debug_switch_…`), which shows the call was made even if nothing draws.

**enginepatch switches** (environment variables for `./play.sh` or `tools/launch.sh`):
- `ENGINEPATCH_BINK_TEST=flash:RRGGBBAA` or `outline`: draws every plain Bink draw as a flash in that colour, or as an outline (of the luma plane). The main menu's background is a Bink movie, so this checks both shader paths without playing.
- `ENGINEPATCH_NO_BINK=1`, `ENGINEPATCH_NO_SPRITE_OUTLINE=1`, `ENGINEPATCH_NO_TETHERS=1`: leave out those fixes, to compare.
- The enginepatch log notes the first Bink draw with each `mShader` value (`bink draw: first with mShader 5` is a flash, 2 an outline) and the first few 2D outline requests.

**Inspecting the loaded game data offline:** `ZJ_PROBE=<file.lua>` runs a Lua snippet after the check pass loads the game and all plugins (it gets `print` as its argument). While the mod is installed, the game scripts carry our hook lines, so point `ZJ_SCRIPTS` at a folder of the originals (links to `Content/Scripts/*.lua`, overridden by `install/state/orig/Scripts/*.lua`):

```
ZJ_SCRIPTS=<dir> ZJ_PROBE=<file.lua> ~/.local/lua52/bin/lua tools/offline.lua check "<Content>/Scripts/Modloader" install/build/Modloader install/build/staging "<Hades 1 Resources>"
```

## Next steps

1. **Test the launcher's mod settings in the game,** e.g. Goddess Mode (lower enemy health and armour). They apply at the next launch.
2. **Publish** (see below). Mention `ZagreusField_3936` to NikkelM (Status, "Same as on Windows").
3. **Check the text-order and `LoadPackages` fixes in game** (installed 2026-12-01): die to Chronos once to check the death taunt plays, and check that an equipped Evergreen Acorn shows its name in the keepsake rack mid-run. Report the GodsAPI bug upstream (issue draft and diff: `docs/upstream-godsapi-keepsake-text-order.md`).
4. **Find why some graphics break late in a session** (Pitfalls, "Drawing"). Note when it starts (room count, time, which biomes). Then compare one long session with `ENGINEPATCH_NO_BINK=1`, and if possible one on vanilla Hades II.
5. **More play:** runs past the first clear (the mod's story continues), other weapons, the Erebus challenge rooms, Dream Dives (including `../hades2-mac-mods`' 8- and 12-region dives, which must be applied with the mod reverted).

## Pitfalls, traps and quirks

**Launching**
- **A Steam launch hangs with the mod installed.** Without enginepatch, the engine's string table (262,144 slots) overflows and loops forever on the title screen. Without the pool options, Lua or FMOD runs out of memory later.
- **`DYLD_*` variables are stripped by any SIP-protected program** in the launch chain: `nohup` and other `/usr/bin` tools. `launch.sh` runs the game's executable directly. That works with Steam running, and the game doesn't relaunch itself through Steam.
- **enginepatch is tied to one game build** (UUID `35CD2E50-…`; addresses come from `nm`). After a Hades II update it logs a UUID mismatch and does nothing, so the game hangs as if launched from Steam. The fix is to look up the new addresses. A Steam update or "Verify integrity" can also overwrite installed files, so revert and re-apply afterwards.
- **Rebuild enginepatch only with `tools/build_enginepatch.sh`.** It builds to a temp file and renames it into place. Overwriting the dylib a running game has loaded can crash it.
- **A pass means the engine logged `Launch took`.** The Lua side can finish while the engine hangs afterwards.

**Drawing**
- **Some graphics break late in a long session; a restart fixes them** (2026-12-01, not yet explained). Animated effects draw as hard-edged flat shapes in one colour, with the right outline. Seen as: blue or green shapes on Tartarus floors, octagonal halos on wall torches, and the wisp above Nemesis's tent flicking between its shape and a flat shard (vanilla Crossroads content). The engine log shows nothing. First reported 26 minutes and 38 room loads into the session (the third room of its second run; the first run went through Tartarus and Asphodel), so it may have started earlier. Quitting and relaunching cleared it.

**The launcher**
- **It's a thin front end:** it runs the same scripts, with `~/.local/bin`, `/opt/homebrew/bin` and `/usr/local/bin` added to PATH, since GUI apps get a minimal one. If a script fails, the reason is in the log box.

**Saves**
- **The mod can't save files in the game.** The modloader drops writes, and the game restarts Lua on each return to the hub, so the mod re-reads its build-time cache files every time. Anything the mod records there at run time is lost. `install.sh build` therefore marks the "installation successful" screen as shown (`HasShownSuccessfulInstallScreen`); otherwise it opens on every return to the Training Grounds.
  - Audit (mod 1.3.1 and its dependencies): no other file write matters in play. The mod keeps story and progress in `GameState`, which the save holds. `hiddenConfig.sjson` changes only for install/uninstall results. `sjsonLoads.sjson` is the same on every load, and the build captures it. The `.cfg` changes only on install/uninstall or from the ImGui menu, which the Mac doesn't have. ModUtil and DemonDaemon write only debug logs and dumps.
- **"Corrupted Save Data" usually means a Lua error during a load,** not a damaged save. We've seen two causes: a missing file read, and Lua out of memory. The failed load may rewrite the profile, so restore it from `../save-backups/`.
- **Run checkpoints** (`ProfileN_Temp.sav`) keep their own copy of the room's data and resume on launch. A checkpoint in a modded room fails to load while the mod is reverted, so before leaving it reverted, leave the profile outside a modded room: in the Crossroads, or via pause → Undo Night. A revert → build → apply with no launch in between is safe. Data fixes don't reach a room that's already saved.
- **A crash after taking damage loses the run** (vanilla Hades II's rule against reloading to undo damage):
  - At each room's start the game writes the checkpoint and sets `ProfileN.v.sav` to `SGB1 12 00 00 00 01`.
  - The first hit in the room sets the last byte to `00` (`DamageHero` → `InvalidateCheckpoint`). The "exits unlocked" save sets it back.
  - So a crash in between loads the Training Grounds instead of the room.
  - To undo that after one of *our* crashes: before loading the profile, copy `ProfileN.v.sav.bak` (the room-start flag) over `ProfileN.v.sav` with the game closed. The room then restarts from its beginning. Done once, for Asterius (2026-11-28).
- **Saves sync through Steam Cloud,** modded state included.
- **Test profiles:** Profile4 is the user's main test slot: a copy of Profile2, which is further into the game (2026-11-28; backup `hades2-20261128-145925-pre-profile4`). Profile3 is the early-game slot used for load tests. To copy a slot, copy `ProfileN.sav`, `ProfileN_Temp.sav`, `ProfileN.v.sav`, `ProfileN.sjson` and `ProfileN.ctrls` to the new number with the game closed. The files don't record their slot number.

**The engine**
- **Failures are often silent.** A missing FMOD event, a voice bank whose name isn't an actor, and an ungrown table all fail without a useful log line. Release builds stub out Lua `DebugPrint`. To log from Lua, call `LoadPackages({ Name = "ModloaderLog_<msg>", IgnoreAssert = true })`; the engine logs the failed file open.
- **Crashes: run `uv run tools/crash_report.py`.** It prints the newest macOS crash report (in `~/Library/Logs/DiagnosticReports/`, often under `Retired/`, and symbolicated, because the game ships with symbols), the rooms being entered, and the enginepatch log's notable lines.
- **Fixed-size engine arrays.** `sgg::Obstacle::UpdateSortScore` walks an obstacle's attached obstacles with a 64-entry list on the stack and no bounds check. Hades 1's Asphodel islands attach more than that, so entering `X_Intro` overran the stack canary and macOS aborted the game (`__stack_chk_fail`) on the room's first frame. enginepatch raises the function's frame size, which gives the list 880 entries. Other engine code may have similar limits.
- **`sample "Hades II" 2` shows where a hang is.** `lldb` can't attach (hardened runtime).
- **Harmless log noise:**
  - every package load also tries `Audio/Desktop/<name>.bank`, and every bank loaded through `rom.audio.load_bank` tries `Packages/1080p/<name>.pkg`, so there are "Error opening file" lines for whichever is missing;
  - each modloader log line is itself a failed open (`ModloaderLog_…`);
  - `MarkerCallbackInternal … FMOD error 74` (Hell2Modding hides it);
- **Wrappers around engine functions must accept every argument shape vanilla uses.** Vanilla passes `LoadPackages({ Names = "Chronos" })` with a bare string (Chronos death taunt, `RoomPresentation.lua`; also `"Chaos"`). The modloader's `LoadPackages` wrapper did `ipairs` on it and the error killed the death presentation, leaving the game stuck on "Time cannot be stopped" (2026-12-01). Fixed: the wrapper now passes any call it doesn't need to change straight to the engine, and `tools/test_package_hooks.lua` (run by every build) checks every vanilla shape plus odd ones, and runs each vanilla call written with literal arguments. A Lua error in a presentation thread doesn't crash the game; that sequence just never finishes.
- **A map gets only its first matching MapGroup.** Other packages must come through `LoadPackages`.
- **Profile loads rerun all scripts** in a fresh Lua state, so the mod loads twice per session, as under Hell2Modding. A run → Hub load keeps the Lua state, which is why the 150 MB Lua pool ran out there.
- **Relative sjson hook paths still fire.** `rom.path.combine` skips non-string arguments, and GodsAPI, SharedKeepsakePort and the OST mod pass `rom.paths.Content` without calling it, so their hook paths are relative (`Game/Text/en/TraitText.en.sjson`). Hell2Modding applies a hook to every file whose full path *contains* the hook's path (`check_path` in `data.cpp`), so these fire on Windows, and the build matches the same way, in registration order. Skipping them once left the ported keepsakes without text or icons.
- **Text entries need their `InheritFrom` parent listed earlier in the file.** Every vanilla and mod text file lists the parent first. GodsAPI's `CreateKeepsake` writes each ported keepsake's entries in `pairs()` order, which Lua 5.2 randomises per process, so `<keepsake>_Tray` (the rack text while equipped mid-run) can come first and show a blank name. On Windows this changes every launch. The build (`parentsFirst` in `tools/offline.lua`) moves such entries after their parent, logs `text order: … moved`, and leaves other files byte-identical.

**Build checks** (`tools/offline.lua`)
- **Desktop tests run first** (`desktop_tests` in `install.sh`): `tools/test_launcher_settings.lua` and `tools/test_package_hooks.lua` load `modloader.lua` alone with stub game functions. They cover wrapper code that only runs in play (death presentations, shops), which the offline passes never reach.
- **Every difference from Hell2Modding needs a stated reason.** Modloader records each stub it stands in for, each dropped file write and each plugin file it doesn't place (`Modloader.skip`). The first use of each is logged as `skip …`, in game too. An offline pass fails on any skip that `tools/build_allowlist.lua` doesn't match. A new rule needs a reason that names the code that makes it true, or says "unverified".
- **A hook that matches no file fails the build.** That's a hook that would never fire.
- **The check pass fails on any text entry listed before its `InheritFrom` parent,** in every installed text file in every language (3,288 files). That's the blank keepsake name, caught at build time.
- **The check pass looks for every keepsake's text and icon** (name, tray text, sign-offs, icon, max-friendship icons) in the files as installed. It covers the keepsake rack and every displayed trait a plugin adds. The engine shows a missing text as its raw Id and a missing icon as a blank slot, and logs nothing.
- **Desktop tests can't use `print`.** Loading `modloader.lua` replaces `_G.print` with its own logger, so a test that prints afterwards shows nothing (exit codes still work). `tools/test_launcher_settings.lua` writes to `io.stdout`.
- **In game:** `skip` lines in `Hades II.log` (`ModloaderLog_skip_…`) show which stubs play actually reaches, plus files the mod couldn't find and installed files whose content the build didn't record (they read as empty).

**Editing game files**
- **The build's output lists are in no fixed order.** The mod builds some sjson lists (animations, obstacles, help text) by iterating Lua tables, so two builds differ in order but not content. Compare builds as data, ignoring list order (the native-LPeg check did this), not with `diff`.
- **Never change game files while Hades II is running.** Every script refuses to.
- **Vanilla `Content/Game/*.sjson` files are CRLF with no BOM.** Python's text mode silently turns CRLF into `\n`. Check raw bytes, and diff against the original.
- **The install isn't pure vanilla:** `../hades2-mac-mods` applied `damage_meter` before this work. `revert` restores that state, and the build reads it as the baseline.
- **Disk:** the installs are 24 GB with ~60 GB free. Hard-link game files; don't copy them.

**Driving the game from scripts** (for Claude): click only when the user isn't at the computer. Screenshot first, and bring the game to the front in the same command as the click. Menu positions depend on the window, so take them from a screenshot (screenshot pixels ÷ 1.6 = click points on the current 1920×1080 display). An accessibility "raise window" request once crashed the game (`EXC_GUARD` in AppKit).

## Engine facts

**Hell2Modding's engine hooks** (`../Hell2Modding` `a800697`, each checked against the Mac binary on 2026-11-29):
- **Ported to enginepatch:** the string-intern table; FMOD `getEvent` (we match the `event:` prefix, Hell2Modding uses `strstr`); `LoadPackage` override lists; `Obstacle::IsObscuring` returns false for an obstacle with no animation (`pAnim`, 0x110; Hell2Modding leaves the argument's own `pAnim` unchecked too); the thread frame allocator size (the Mac constructor ignores its argument and loads 200 KB twice, for the allocation and the capacity; both become 20 MB); tethers (below).
- **Covered another way:** sjson and plugin file overlays (`fsGetFilesWithExtension`, `fsAppendPathComponent`, `PlatformFile_CreateStream`, `BinkOpen`), by files placed in `Content`. Hell2Modding redirects plugin files by file name for `.pkg`, `.pkg_manifest`, `.gpk`, `.map_text`, `.thing_bin`, `.fsb`, `.bik` and `.bik_atlas`; placing them covers a superset. Memory pools, by engine options.
- **Ported differently:** `bink_rendering` and `sprite_outline` (see "Rendering" below).
- **Ported:** `sStringsBuffer`/`sTempStringsBuffer` (see "Text" below).
- **Won't do:** zh-TW line-break and line-spacing hooks (Status).
- **Not needed for this mod:** Lua pass-throughs and locks (`luaH_*`, `luaM_realloc_`, `l_malloc`, `lua_pcallk`), which serialise Hell2Modding's cross-thread Lua callbacks; ImGui and input; 3D model remap (`DoDraw3D`) and vertex/index pool sizes (the mod ships no `.gpk`); hot-reload guards; analytics, freeze-detector and crash-reporter suppression; `IsContentFolderModified` (not in the Mac binary).
- **`Obstacle::UpdateSortScore`** (our X_Intro crash) has no Hell2Modding hook. Its 128-slot visited set has the same kind of limit: a node visited after the 128th with an attached child would loop forever. Flat trees of up to 880 nodes are fine.

**Rendering** (for `bink_rendering` and `sprite_outline`):
- **Effects** (`EShaderEffectType`, 40 slots) are loaded by `DrawManager::Load` from `Shaders/Metal/bin/<Name>.shader`, one per slot, named by a table of `"ShaderEffectType::<Name>"` strings; `getShaderEffectFromName` maps each name back to its slot. Shader files with no slot (`OutlineBink`, `Sprite`, …) are never loaded.
- **`DoDraw`** picks the effect from the drawable's `mShader` (+0x98), except that anything with a movie (`pMovie`, +0x120) takes the Bink case: the YUVA effect, with the movie's last two planes bound to `Texture3`/`Texture4`. The Mac build ships YRB variants of the flasher effects (`MultiplyAndLerpYRB`, `AddColorMultiplyAndLerpYRB`, same planes plus `LerpColor`), which enginepatch swaps in.
- **Outlines:** Windows makes the R8 Bink planes read red as alpha so the plain outline shader works. The Mac build ships `OutlineBink.frag`, the outline shader reading red, but no slot loads it. enginepatch loads it into `EditorOutline`'s slot, which `DoDraw` uses only when `ConfigOptions::EditingMode` is set (the level editor).
- **`OutlineSystem`** (World +0x50) is vanilla and works: `World::Update` moves requests into overlays or an inline map and expires them. Only the script actions don't feed it: Mac `AddOutline`/`RemoveOutline` just set the outline colour (Thing +0x1cc), which only 3D models draw. Their `Ids` loop also rereads `Ids[1]` forever; the game only passes `Id`.
- **`OutlineSystem::Add`** exists on Mac but is specialised for its one caller (duration 0), so enginepatch builds requests itself, like Hell2Modding.

**Tethers:** the same solver as `tethers.cpp`, run from the same engine functions (`PhysicsSystem::UpdateThing` and `OfInterest`, `Unit::ApplyShift`, `World::Reset`). `Thing::ShiftLocation` is inlined away on Mac, so enginepatch calls `SetLocation(mLocation + delta)`. `OfInterest`'s 4th instruction is a branch, so enginepatch replaces it with a copy plus the tether check instead of a trampoline. The Thing and PhysicsComponent offsets match Windows (id +0x48, Z +0x54, location +0x70, physics +0xb8; velocity +0x48); `tethers.add` refuses a thing whose +0x48 isn't its id.

**Text:**
- Every loaded text string is copied into `sgg::sStringsBuffer` (7 MB in `.bss`), or the 256 KB `sTempStringsBuffer` while the "use temp" flag is set. Only `CopyToStringsBuffer` and `CleanupAndCopyVerbatimString` write there; `GameDataManager::ReadTextData` only resets the lengths and the flag. enginepatch replaces both functions (same logic, own buffers), after checking at startup that both versions give the same output on sample strings.
- Mod text per language at the menu (bytes of the original 7 MB): en 3.69 MB, zh-TW and tr 3.8, it/zh-CN/es/pt-BR 4.8–4.9, de/ko/pl/uk 5.3–5.4, fr 5.58, ja 5.76, el 6.11, ru 7.28 (99%). zh-TW, tr, uk and el have fewer mod text files (33 vs 44), so some of their text is English.
- `/Language=<id>` on the command line sets the language, and the game saves it as `Language = "<id>"` in `GlobalSettingsmacOS.sjson` when you quit after playing (a launch to the menu and back doesn't). To go back: Options → Language, or delete that line while the game is closed (no line means the Mac's language).

**Settled (audit of 2026-11-29; not issues):**
- **Sound bank lifetime.** `rom.audio.load_bank` goes through `LoadPackages` (group 1, which map changes unload), where Hell2Modding uses the Base group. In play, the banks stayed loaded across ~40 map loads.
- **Modloader `rom.*` differences** with no effect on the mod or its dependencies: `rom.mods[guid]` set before a plugin's `main.lua` runs; one shared plugin env; `rom.paths.GameInstall` (unused with an explicit Hades path); `rom.path.exists` false for folders (only uninstall asks); `load_package_overrides_set` replaces where Hell2Modding appends; Main.lua's chunk keeps the raw `_G` (no ModUtil override is looked up there).
- **Build differences** with no effect today: the build reads a hooked file's output where Windows `io` reads the original (no hooked file is read); Hades 1 files decoded offline keep CRLF; the check pass runs without the Lovely patches.
- **Verified equal to Hell2Modding:** plugin load order, hook timing and order, the Saves audit, `IsObscuring`, `LoadPackage`, FMOD `getEvent`, string intern, memory pools.
- **Skips reached in play** (`ModloaderLog_skip_…`, checked 2026-11-29): only the allowlisted ones (ImGui menu calls, config save/reload, `os.clock`, `create_directory`, dropped cache writes, a Hades 1 `modimporter_log.txt` probe).
- **Door markers** (small icons at a door icon's top right). The mod gives minibosses, Asphodel's wrapping room and the Erebus challenge rooms themselves Hades II's miniboss marker (`RoomRewardSubIcon_Miniboss`; `src/Scripts/RoomData.lua:37`) in place of Hades 1's `Elite_0N` icons, which no package ships. A room that merely contains an Erebus gate gets no marker (`ShrinePointDoorChanceSuccess` only upgrades its exits' rewards, `RoomLogic.lua:251`). Other markers on ordinary rooms: Vow of Forfeit's onion, a pinned resource, a Fated List prophecy, and the mod's forbidden shop item (`RewardPresentation.lua:475`, Asphodel/Elysium after a first clear). A marker seen on a non-miniboss boon door (2026-11-29) is still unidentified; screenshot pending.

**General:**
- **The game's Lua** is 5.2 with the full `debug` library, `load`, `loadfile` (absolute paths), `coroutine` and `bit32`. It has no `io`, `os`, `require` or `package`. ENVY builds `setfenv`/`getfenv` from `debug`.
- **The string-intern table** (`sgg::HashGuid::StringIntern`) uses linear probing: 262,144 slots over a 12 MB buffer. A full table loops forever; a full buffer logs an error. Vanilla fills 89% at the menu. The mod needs ~285,000 slots during a run.
- **Memory pools** (`sgg::ConfigOptions`, settable as `/Name=value` on the command line): `LuaMemoryPoolSize` defaults to 150 MB; `AudioMemoryPoolSize` + `AudioMemoryPoolVoiceSize` default to 115 + 500 MB. A value of 0 means no fixed pool.
- **Audio.**
  - `AudioManager::LoadVoiceBank` only loads names in `Audio.sjson` Actors. Each entry also covers `<X>Field` and `<X>Keepsake`.
  - Every package load calls `LoadBank` with the same name.
  - The engine asks FMOD for `event:<name>`, which only resolves paths, not `{guid}`s.
- **Packages** (`.pkg`) are the same format on Mac and Windows. Enemy art lives in biome packages; without it, enemies draw as black silhouettes.
- **Hades 1 enemies** need unit, weapon and projectile sjson, `CharacterAnim_Enemies_*`, Bink videos listed in `room.Binks`, and converted `EnemyData`. The mod's `EnemyData.lua` handles all of it.
- **Map prefixes:** Hades II uses F, G, H, I, N, O, P and Q. The mod uses free ones (Asphodel is `X_`) and renames packages (`…ModsNikkelMHadesBiomes`) to avoid clashing with Hades II's own Tartarus.
- **Vanilla Lua hooks:**
  - `RoomLogic.lua` imports all the data files before its end, so code appended there sees everything.
  - `SetupRunData` resolves `InheritFrom` at every `StartNewRun`.
  - `StartOver(args)` with `args.StartingRoomName` starts a run in any room.
  - `StartNewRun(prevRun, args)` with `args.RoomName` does too, but skips `ChooseStartingRoom`, where the mod marks a run as its own (`ModsNikkelMHadesBiomesIsModdedRun`). Without that flag the mod's death handling and more are off, so `startRoom` swaps the room inside `ChooseStartingRoom` instead.

## Safety and undo

- **Save backups.** `./install.sh apply` copies the saves to `../save-backups/hades2-<timestamp>-pre-install/`. The oldest backup, from before any of this work, is `hades2-20261127-213540` (saves plus Steam userdata). To restore one: quit the game, then copy its `Hades II/` folder back into `~/Library/Application Support/Supergiant Games/`.
- **Launcher backups.** Every Play copies the saves to `../save-backups/hades2-<timestamp>-launcher/` (~10 MB each). It keeps the newest 20 of those and deletes older ones; it never touches other backups.
- **Undo paths:** `./install.sh revert` (checks `Content` against the pre-apply snapshot); `../hades2-mac-mods/tools/restore-vanilla.sh` (Scripts and Game only); Steam → Verify integrity of game files.
- **If revert reports differences:** the files it lists aren't as they were before `apply`. The originals are in `install/state-failed-<timestamp>/orig/`; Steam → Verify integrity restores vanilla (then re-apply `../hades2-mac-mods`' patches, which the build treats as the baseline).

## Publishing

The repo contains only our code: the modloader, the build and install scripts, and enginepatch. The mod, its dependencies and the game assets stay in their own folders, and the build reads them from there.
- Licenses we build on:
  - the mod: GPL-3.0, with an exclusion notice for all Supergiant assets;
  - NikkelM's and zannc's dependencies: GPL-3.0;
  - SGG_Modding's dependencies, Hell2Modding, ReturnOfModdingBase and lovely-lib: MIT;
  - LuLPeg: WTFPL-style.
- The modloader follows Hell2Modding's API, and `tools/apply_lovely.py` ports lovely-lib, so credit them.
- The modloader runs alongside GPL plugins, so GPL-3.0 is the natural license for this repo. Publish code only, never game files or build output.
- Talk to NikkelM before announcing anything. The mod's Discord is the right place.

## Tools

| File | What it does |
|---|---|
| `play.sh` | Launch the game with the mod (enginepatch and memory options) |
| `launcher/` | The launcher app (SwiftUI). `launcher/build.sh` builds `launcher/ZJLauncher.app` |
| `tools/test_launcher_settings.lua` | Offline check of the modloader's settings overlay and run-start debug switches |
| `tools/test_package_hooks.lua` | Offline check of the modloader's `LoadPackages` wrapper, including every vanilla call with literal arguments |
| `install.sh` | `build` (offline), `apply`, `revert`, `log` (grep the game log) |
| `modloader/modloader.lua` | The modloader, the Lua side of Hell2Modding |
| `tools/offline.lua` | The offline `install`, `runtime` and `check` passes; `ZJ_PROBE`/`ZJ_SCRIPTS` (Debug switches) |
| `tools/build_allowlist.lua` | The stated reason for every difference from Hell2Modding the build accepts (Build checks) |
| `tools/build_modloader.py` | Builds the modloader folder: plugins, recorded files, indexes |
| `tools/place_files.py` | Hard-links or replaces files in `Content`, and reverts them |
| `tools/content_snapshot.py` | Snapshot of `Content` taken by `apply`, compared by `revert` |
| `tools/apply_lovely.py` | Lovely patches on script files (a port of lovely-lib `19f5a98`) |
| `tools/add_voice_actors.py` | Adds the mod's voice banks to `Audio.sjson` Actors |
| `enginepatch/enginepatch.c` | The enginepatch dylib (string table, text buffers, FMOD, package overrides, rendering, tethers, crash fixes). Its environment variables are listed at the top of the file (and under Debug switches) |
| `deps.sh` | Every pinned input: Thunderstore packages (with SHA-256), mod and LuLPeg commits, Lua/LPeg downloads, the Hades II build ID |
| `tools/check.sh` | Checks that everything the build needs is present and at the pinned version; `--quiet` prints only problems |
| `tools/fetch_deps.sh` | Downloads the Thunderstore packages, checksum-verified |
| `tools/crash_report.py` | Summarises the newest crash: stack, room, enginepatch log |
| `tools/build_enginepatch.sh` | Builds enginepatch; safe while the game runs |
| `tools/launch.sh` | `start <observe\|replace> <log-name> [options]`, `quit` |
| `tools/launch_check.sh` | A Steam launch to the menu: passes on `Launch took` within 10 s (vanilla installs only) |
| `tools/click.c` | Clicks a screen point (`clang -framework ApplicationServices -o enginepatch/build/click tools/click.c`) |
