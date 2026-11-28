# Zagreus' Journey → Mac: spike log

Goal: find out whether Zagreus' Journey (`../Hades-II-HadesBiomes`, the Hades 1 biomes mod) can run on native Mac Hades II, which has no Hell2Modding (the Windows-only native mod loader the mod is built on).

## Start here (status 2026-11-28)

**Where we are.** The real mod (1.3.1, unchanged) and its 13 dependencies run in the native Mac game. **A profile loads into the Crossroads with all the mod's English text and the mod reports a successful installation** (2026-11-28, test 5).
- **MacShim** (stage 7) is our Lua stand-in for Hell2Modding. The mod's install and data edits run offline on the desktop.
- **`stage8/intern_probe.c`** (stage 8) is a dylib the game loads through `DYLD_INSERT_LIBRARIES`. It replaces the engine's string-intern table, whose 262,144 slots the mod overflows, with one 8× larger.
- **No game file is patched.** The Steam build's entitlements allow injection (`allow-dyld-environment-variables`, `disable-library-validation`, `allow-unsigned-executable-memory`): Supergiant supports modding, and this is the Mac equivalent of Hell2Modding's DLL.
- **The probe is required.** Launched through Steam (no probe), stage 7 with full text hangs on the title screen.

**Game install right now:** `damage_meter` plus stage 7 with **all English mod text** (`STAGE7_TEXT_EXCLUDE= ./stage7.sh apply`). Launch it with `tools/probe_launch.sh start replace <log-name>`, not Steam. It passes `/LuaMemoryPoolSize=0 /AudioMemoryPoolSize=0 /AudioMemoryPoolVoiceSize=0`. `./stage7.sh revert` restores vanilla (mind the checkpoint rule).

**Next steps:**
1. Play-test the later regions (Asphodel, Elysium, Styx, Surface) and bosses. Tartarus is played through (play-tests 4–5). Expect missing tethers; see [Open problems](#open-problems).
2. Add the other languages back (`STAGE7_TEXT_LANGS`). They'll raise the item count; the probe log shows the headroom.
3. Make launching normal: a Steam launch option (`DYLD_INSERT_LIBRARIES=… %command%`) or a small launcher app, so you don't need the terminal.
4. Fold the probe's `replace` mode into a proper stage 8 (`stage8.sh`), and add a check that refuses a different game build (the UUID check already does this).

## How stage 7 works

Run order: `./stage7.sh build` (offline, ~3 min, touches nothing in the game), then `./stage7.sh apply`, then `tools/launch_check.sh`. `./stage7.sh revert` undoes the apply. `./stage7.sh log` greps the game log.

**MacShim** (`shim/macshim.lua`) is a Lua version of the Hell2Modding pieces the mod and its dependencies use, modelled on `../ReturnOfModdingBase/src/lua/` and `../Hell2Modding/src/hades2/`.

- **Plugins:**
  - Each plugin gets an `_ENV` whose `__index` is `plugin_G` (`_G`'s keys that don't start with an uppercase letter, plus `rom`), with `_PLUGIN` (guid, version, folder paths, `sjson_data_path`).
  - `rom.mods[guid]` is that `_ENV`. `main.lua` runs via `loadfile(path, "t", env)` in dependency order (from each `manifest.json`).
- **Import hooks:**
  - `rom.on_import.pre/post` come from hook lines added at the top and bottom of `Main.lua` and `RoomLogic.lua`, the two scripts the engine loads itself.
  - Everything else goes through the global `Import`, which MacShim wraps.
  - The mod loads in the post-import of `RoomLogic.lua`, through ModUtil's `once_loaded.game`.
- **No `io`/`os`/`require` in the game.**
  - `io.open` reads *virtual files*: Lua files returning a string (`vfs/`, `vfs_index.lua`). Writes are dropped.
  - Existence checks use `exists_index.lua`.
  - There's an `os` stub, and `require` serves the standard libraries plus `lpeg` (pure Lua LuLPeg, `../LuLPeg` at `f07f5be`).
- **sjson decode cache.** In-game LuLPeg runs the game's Lua out of memory. The offline runtime pass saves every sjson decode (`decoded/NNNN.lua` + `decoded_index.lua`), and MacShim's wrapped `SJSON.decode` returns a fresh copy of the saved table when the input text matches (compared without `\r`).
- **Other `rom` parts:**
  - `config`/`toml` (Chalk) are served from `config_values.lua`, which the install pass saves (e.g. `firstTimeSetup` = false).
  - `path` (`combine` mirrors std::filesystem: non-string parts are skipped, an absolute part resets), `paths`.
  - `data` natives are recorded; `get_hash_guid_from_string` returns the name.
  - `load_package_overrides_set`: MacShim expands `LoadPackages` calls and, after each map load, loads the rest of that map group's list from `map_groups.lua`.
  - `ImGui`/`gui`/`inputs` are no-ops. `audio.load_bank` and `tethers.add` are logged as unsupported.
- **Logging:**
  - `MacShim.log` buffers until `RoomLogic.lua` finishes, then logs through `MacPortSpikeLog_shim_<msg>`. Lines carry the Lua heap size.
  - The mod's `[Script Loading]` debug lines and its `print` output (it prints its errors) are logged too.

**Offline passes** (`tools/offline.lua`, desktop Lua 5.2 at `~/.local/lua52/bin/lua`):
- **Setup.** They load the same MacShim folder the game will load, at the same virtual paths (`Content/Scripts/MacShim/...`), but with real file access. Reads come from the game installs, and every write lands in `stage7/build/staging/`.
- **Game scripts.** They run the game's real `Main.lua` and `RoomLogic.lua` (and everything those `Import`).
- **Engine natives.** Every name the scripts call but never define is stubbed, with a few return values: `GetConfigOptionValue` returns false (full game, not the demo); `randomint` returns its low bound. `thread` runs nothing, and `MacShim*` names are skipped.
- **Peak memory.** The passes report peak Lua memory.

The passes:
- **`install`:** runs with `firstTimeSetup = true` and the Hades 1 path set (`stage7/build/install_config.lua`).
  - The mod runs its own uninstall and install. Each recorded sjson hook then runs on the vanilla file, in engine folder order; the mod finishes installing in the last `Animations` hook.
  - It writes the hooked files, `placements.tsv`, `map_groups.lua`, `config_values.lua` and the mod's `plugins_data`.
  - Last result: 62 hooked files, 1,398 recorded copies (4 GB, mostly Bink videos), 0 failures, about 175 s.
- **`runtime`:** loads again with the saved config. It records the files the mod reads (13, 1 MB; they become virtual files), the existence checks (~2,400) and the sjson decodes (12). "Mod loaded successfully!"
- **`check`:** loads the final in-game folder with in-game file access only. The mod reports a valid installation. Peak Lua memory is about 180 MB on desktop; in-game it's 118 MB, because the game's GC is more eager.

**`./stage7.sh apply`** (refuses while the game runs or another stage is applied):
- backs up saves to `../save-backups/hades2-<ts>-pre-stage7`;
- hard-links the placements into `Content` with `tools/place_files.py`: Bink videos, maps, packages, sjson, banks and text. They come from the Hades 1 install, the mod's `data/` or staging, so no extra disk is used. It refuses to overwrite an existing file;
- replaces the hooked vanilla `Content/Game/**/*.sjson` files (originals in `stage7/state/placed/orig/`);
- copies `stage7/build/MacShim` to `Content/Scripts/MacShim`;
- applies the lovely patches to 8 scripts (`tools/apply_lovely.py`) and adds the hook lines to `Main.lua`/`RoomLogic.lua` (originals of the 10 scripts in `stage7/state/orig/Scripts/`).
- **Text filter** (because of the intern limit):
  - `STAGE7_TEXT_LANGS` (default `en`) picks the languages that get the mod's text.
  - `STAGE7_TEXT_EXCLUDE` (a grep -E regex) leaves files out. Its default drops the dialogue, codex and the two added HelpText files.
  - Other languages keep vanilla text. Once the limit is raised, set `STAGE7_TEXT_EXCLUDE=` (empty) and add languages back.

**Undo:** `./stage7.sh revert` deletes every added file (`stage7/state/placed/added.txt`), moves the originals back, restores the scripts and deletes `Scripts/MacShim/`.

## Open problems

1. **The engine's string-intern limit: solved by the stage 8 probe** (needs the probe at every launch). See [Stage 8](#stage-8-enlarge-the-string-intern-table-from-an-injected-dylib-2026-11-28).
   - **Mechanism.** `sgg::HashGuid::StringIntern` is a linear-probe table of 262,144 slots over a 12 MB buffer. Full table = infinite loop; `sample "Hades II"` shows a thread pinned in `StringIntern`. A full buffer only logs an error and returns 0.
   - **How full it gets.** Vanilla: 233,925 slots (89.2%) at the main menu, ~236,000 in the Crossroads. With the mod and all English text: 275,152 at the menu, 277,247 in the Crossroads. Bytes stay at ~82% of 12 MB, text at 50% of the 7 MB `sStringsBuffer`.
2. **Audio: solved** (play-test 5, 2026-11-28): Hades 1 voices, Tartarus music and the shop theme play. It took four fixes, the Mac equivalents of Hell2Modding's: added voice actors (`tools/add_voice_actors.py`), banks shipped in `Audio/Desktop/` and loaded through `LoadPackages`, no FMOD memory pool (`/AudioMemoryPoolSize=0 /AudioMemoryPoolVoiceSize=0`), and the probe's `getEvent` interpose for GUID-named events. The leftover `MarkerCallbackInternal … FMOD error 74` lines are harmless; Hell2Modding hides them.
3. **Tethers** (`rom.tethers.add`): e.g. crystal enemies' tethers won't draw.
4. **No in-game config UI.** The config is fixed at build time.
5. **Startup cost.** The engine reruns the scripts in a fresh Lua state when a profile loads, so the mod loads twice. Each load takes under 1 s in-game, so it's minor.
6. **Untested gameplay.** Nothing in the mod has been played yet. The stage 4 glitches (death animation, spawn-in) should be fixed by the mod's own `EnemyData.lua`, which now runs, but that's unverified.

## What we know

### Hell2Modding features the mod needs, and their Mac replacements

| Mod uses (Hell2Modding) | Mac replacement | Status |
|---|---|---|
| Plugin loading, `rom.mods`, `_PLUGIN`, `rom.on_import` | MacShim (`shim/macshim.lua`) | Works (stages 6, 7) |
| ModUtil/ENVY/ReLoad/Chalk/DemonDaemon/SJSON | Run unchanged under MacShim | Works |
| `sjson.hook` (`rom.data.on_sjson_read_as_string`, 49+ uses) | Applied offline to the vanilla file; the result replaces it | Works (stage 7 install pass) |
| First-time setup (copies Hades 1 files into `plugins_data`) | Runs offline for real; copies become hard links in `Content` | Works |
| `register_sjson_file`, `register_plugin_file`, `plugins_data/<guid>/Hell2Modding-SJSON/` scan | Files placed in `Content/Game/...` and `Content/...`; the engine scans folders at startup | Works (stages 1, 4, 7) |
| `load_package_overrides_set` | MacShim expands `LoadPackages` and loads the map group's extra packages on each map load | Loads; not played |
| Lovely patches (mod, Cosmetics_API, KeepsakeExtender) | `tools/apply_lovely.py` on the script files | Applied (15 patches, files parse) |
| `io` reads at runtime | Virtual files + exists index + decode cache | Works |
| String-intern limits raised 8× | `stage8/intern_probe.c` (dylib via `DYLD_INSERT_LIBRARIES`) replaces `StringIntern`/`Lookup` | Works (stage 8 test 5) |
| `rom.audio.load_bank`, `rom.tethers.add` | None | Logged as unsupported |
| ImGui config | Build-time config values | Fixed config |

### Engine and data facts

- **The game's Lua** is plain Lua 5.2 (stage 5 probe).
  - Present: the full `debug` library, `load` with an env table, `loadfile` (absolute paths work), `dofile`, `coroutine`, `string.dump`, `bit32`.
  - Missing: `io`, `os`, `require`, `package`, and 5.1's `setfenv`/`getfenv`/`loadstring`/`unpack`. ENVY builds `setfenv`/`getfenv` from `debug`.
  - It has a memory cap: LuLPeg decoding the mod's Hades 1 sjson hit "not enough memory", which the decode cache fixed. With the cache, the heap is 67 MB after the game's scripts, peaks at 118 MB during the mod's load, and is 100 MB after.
- **Profile load reruns the scripts** in a fresh Lua state, so plugins load twice per session (stage 6). That's the same under Hell2Modding.
- **String interning:** see Open problems 1. The Lua side can finish fine while the engine hangs afterwards, so a launch test has to wait for `Launch took` in the log (`tools/launch_check.sh`), not just the shim's lines.
- **Packages:** the `.pkg` format is the same on Mac and Windows. The mod's prebuilt packages load and their textures render.
- **MapGroups:** a map gets only its **first** matching group in `MapGroups.sjson`. Other packages have to come from Lua `LoadPackages`.
- **Room packages:**
  - Hub rooms (`HubRoomData`) have a `LoadPackages` field. Run rooms don't, so use the encounter's `LoadPackages`, which `StartRoom` → `LoadSpawnPackages` loads right after the map.
  - Enemy art lives in biome packages (Erebus enemies in `BiomeF.pkg`). Without it, enemies draw as black silhouettes but still fight.
- **Hades 1 enemies** need:
  - unit, weapon and projectile sjson (Hades 1 kept some values there that Hades II reads from Lua, e.g. `Life.DeathGraphic` → `EnemyData.DeathAnimation`);
  - the `CharacterAnim_Enemies_*` file;
  - its Bink videos in `Movies/1080p`/`720p`, listed in `room.Binks`;
  - converted `EnemyData`/`WeaponData` with AI keys renamed.
  
  The mod's `EnemyData.lua`/`WeaponData.lua` do all of this.
- **Hand-written encounters** (no `InheritFrom`) must set `SpawnIntervalMin`/`SpawnIntervalMax`.
- **Maps:** the mod's `.thing_bin` plus Hades 1's `.map_text` load as-is.
- **Name clashes:** Hades II has its own Tartarus (`I_*`, `BiomeI.pkg`). The mod renames its packages (`...ModsNikkelMHadesBiomes`) and uses free map prefixes (Asphodel → `X_`).
- **Hades II map prefixes:** F Erebus, G Oceanus, H Fields of Mourning, I Tartarus, N Ephyra, O Thessaly, P Olympus, Q Summit.
- **Metal shaders:** the engine looks up a shader file for every package name, so the mod's `NikkelM-HadesBiomesMainMenu` (and the shim's log "packages") log a harmless missing-file error.
- **Debugging:**
  - `sample "Hades II" 2` shows where the engine is stuck.
  - `lldb` can't attach (signed, hardened Steam app).
  - Release builds stub `DebugPrint`, so log through `MacPortSpikeLog` (see CLAUDE.md).

### Vanilla Lua hooks (from stages 2–4)

- **Load order:** `RoomLogic.lua` imports `RunData.lua` (all data files) and `DeathLoopLogic.lua` before its tail, so code appended to it can see and override everything.
- **Run setup:** `SetupRunData` runs at every `StartNewRun`. It resolves `InheritFrom` for `RoomData`/`EncounterData` and sets `RoomSetName` from `RoomSetData`.
- **Run start:** leaving the Training Grounds calls `UseEscapeDoor` → `StartOver(args)`. Setting `args.StartingRoomName` starts the run in any room.
- **Exit doors:** door obstacles inheriting `ExitDoor` join `ExitDoors`. `ChooseNextRoomData` takes `LinkedRoom` as-is, or picks from `RoomSets[RoomSetName]`.
- **Hub-style rooms** need `EntranceFunctionName = "EnterHubRoomPresentation"`, or the run-room presentation crashes on the missing encounter.

## Safety and undo

- **Save backups.** Each `./stageN.sh apply` backs up saves into `../save-backups/hades2-<ts>-pre-stageN/`. The oldest (before any spike work) is `../save-backups/hades2-20261127-213540` (saves plus Steam userdata 1145350). To restore: quit the game, then copy `Hades II/` back into `~/Library/Application Support/Supergiant Games/`. Also kept: `hades2-20261128-000608-pre-stage7`, the saves before play-test 1; `hades2-20261128-101441-pre-stage8` (before stage 8's profile loads) and `hades2-20261128-101632-pre-stage7` (before stage 8 test 4). The other stage backups were deleted on 2026-11-28.
- **Reverting.** `./stageN.sh revert` restores everything the stage changed. Stages refuse to apply while another stage is applied or the game is running.
- **Run checkpoints.** Every room entered saves a checkpoint (`ProfileN_Temp.sav`), and launching resumes it. A checkpoint keeps its own copy of the room and encounter tables, so data fixes don't reach an already-saved room. Before reverting, make sure the checkpoint isn't in a modded room: go through a door into a vanilla room, or use pause → Undo Night.
- **Test profile:** Profile3.
- **Other undo paths:** `../hades2-mac-mods/tools/restore-vanilla.sh` (Scripts and Game only; it doesn't remove added Movies/Maps/Packages files), or Steam → Verify integrity.
- `../hades2-mac-mods/vanilla-backup` matches game build 25481925.

## Tools

| File | What it does |
|---|---|
| `stageN.sh` | `apply`/`revert`/`log` per stage (stage 7 also `build`) |
| `shim/macshim.lua` | MacShim |
| `shim/plugins/MacPortSpike-ShimTest` | Test plugin set up like the mod's `main.lua` (stage 6) |
| `tools/build_shim.py` | Builds a MacShim folder: shim, plugins in dependency order, virtual files, indexes, extras |
| `tools/offline.lua` | Offline `install`/`runtime`/`check` passes (stage 7) |
| `tools/place_files.py` | Hard-links/replaces placements in `Content` and reverts them |
| `tools/apply_lovely.py` | Lovely pattern patches on script files (port of lovely-lib `19f5a98`) |
| `tools/launch_check.sh` | Launch to the main menu, pass if `Launch took` within 10 s, quit |
| `stage8/intern_probe.c` | Dylib: logs the intern table's fill level (`observe`) or replaces it with an 8× table (`replace`). Also interposes FMOD `getEvent` so GUID-named events (the mod's music) resolve. Build: `tools/build_probe.sh` (safe while the game runs; takes effect on the next launch) |
| `tools/probe_launch.sh` | `start <observe\|replace> <log-name>`: launch the exe directly with the probe, wait for `Launch took`, leave it running; `quit`. Logs in `stage8/logs/` |
| `tools/click.c` | Click a screen point, to drive menus (`clang -framework ApplicationServices -o stage8/build/click tools/click.c`). Needs Accessibility for the terminal; bring the game to the front first (`osascript -e 'tell application "System Events" to set frontmost of process "Hades II" to true'`). Profile3's slot is at (878, 470) and PLAY at (447, 548) on this 1512×982 screen. Only use it when the user isn't using the computer |
| `tools/fake_game.lua` | Stage 6 desktop harness (superseded by `offline.lua`) |
| `tools/sjson.py`, `paths.py`, `add_map_group.py`, `analyze_map.py` | SJSON reader/writer and helpers from stages 1–4 |
| `check_h1.py` | Checks that the Hades 1 files the mod's setup copies exist on Mac |

## Stage log

### Stages 1–4: file drops and hand-ported Lua (2026-11-27)

With vanilla Lua and file drops only:
1. **Stage 1:** a new `.pkg` loads via `LoadPackages`, and a new sjson file in `Game/Obstacles` is picked up. A mod-only texture renders. `MacPortSpikeLog` was born here.
2. **Stage 2:** Hades 1's `A_Combat01` loads as a hub room (the mod's `.thing_bin`, Hades 1's `.map_text`, one MapGroup plus `HubRoomData.LoadPackages`). Melinoë walks, dashes and attacks. Found: first MapGroup match wins, and hub rooms need `EnterHubRoomPresentation`.
3. **Stage 3:** `A_Combat01` as a run room. An encounter with Erebus enemies, room clear, a Zeus boon, an exit door into vanilla `F_Combat01`. Enemies were black until `BiomeF` was added to the encounter's `LoadPackages`.
4. **Stage 4:** a hand-ported Hades 1 Wretched Thug. Its unit/weapon/projectile/animation sjson are new files, and its Bink videos are copied into `Movies/`. Thugs spawn, draw, walk, attack and die. Two glitches from skipped mod code: the body lingers (the mod sets `ManualDeathAnimation`, `DestroyDelay = 0.15`), and there's no spawn-in animation. A resumed checkpoint kept a broken encounter, hence the checkpoint rule.

### Stage 5: probe the game's Lua (2026-11-27)

`stage5/probe.lua` logged which libraries exist (see "The game's Lua" above). Conclusion: ENVY runs as-is. The shim needs to supply `rom.*`, virtual files for `io`, and an `os` stub. The sjson hooks have to run offline. Lovely patches and DemonDaemon's `modfile.txt` can be applied offline to script files.

### Stage 6: MacShim loads the dependencies in-game (2026-11-27)

MacShim with ENVY, SJSON (LuLPeg), Chalk, ReLoad, DemonDaemon, ModUtil and a test plugin. Every plugin loaded in-game, and ModUtil's `once_loaded.game` ran. In play, the test plugin's `modutil.mod.Path.Wrap` on `StartOver` sent a run to `F_Combat01`. Found: `loadfile` takes absolute paths in-game, and scripts rerun when a profile loads.

### Stage 7: Zagreus' Journey through MacShim (2026-11-27/28)

Design: [How stage 7 works](#how-stage-7-works).

**Dependencies.** A mod manager installs the newest version of each dependency, and the mod's listed minimums clash (SharedKeepsakePort 1.5.0 needs GodsAPI 2.1+). So stage 7 uses the latest from Thunderstore (2026-11-27), in `../thunderstore-deps/`:
- the base set: LuaENVY-ENVY 1.2.1, SGG_Modding ENVY 1.2.1, SJSON 1.0.3, Chalk 2.1.2, ReLoad 1.0.3, DemonDaemon 1.1.1, ModUtil 4.0.1;
- zannc: GodsAPI 2.1.5, KeepsakeExtender 2.0.4, SharedKeepsakePort 1.5.0;
- NikkelM: Cosmetics_API 3.0.2, Music_Maker_API 1.1.0, Hades_OST_for_the_Music_Maker 1.5.4.

A Hell2Modding quirk MacShim copies: `rom.path.combine` skips non-string arguments. GodsAPI and the OST mod pass `rom.paths.Content` uncalled, so their hook paths are relative and never fire, under Hell2Modding too.

Results:
1. **Load test 1 (11-27 23:40):** all 14 plugins loaded, then the mod failed with `not enough memory`. LuLPeg's decoding peaked at ~250 MB on desktop. Fixed with the decode cache and a GC before the mod loads.
2. **Load test 2 (23:51):** the Lua side finished: "Mod loaded successfully!", a valid install, no script errors. My test only read the shim's lines and quit after 15 s.
3. **User launch (23:53):** stuck on the title screen at full CPU in `ReadTextData` → `StringIntern`. That's the intern limit: the mod adds 572 Text files across all languages and grows 30 vanilla ones.
4. **Text bisection (11-28).** Each step is a `tools/launch_check.sh` run:

   | Mod text installed | Result |
   | --- | --- |
   | All languages / English only (30 files, ~2 MB) | hang in `ReadTextData` |
   | None | OK, launch 5.2 s |
   | Only the mod's edits to vanilla `HelpText`/`ShellText` | OK |
   | + `Z_TraitText`, `Z_ScreenText`, `Z_MiscText`, `Z_Subtitles` (231 new ids) | OK, 5.1 s (current default) |
   | + `Z_HelpText.en.Mods…` (399 more new ids) | hang |
   | + the other HelpText file and/or `Z_CodexText` | hang |

   The files left out:
   - the per-character dialogue files: 21 `Z_ModsNikkelMHadesBiomes<Character>.en.sjson` files, 11,581 ids, 6,480 of them Zagreus';
   - the codex (319 ids);
   - the help text (boon/item names, 1,279 ids).
5. **Play-test 1 (user, 11-28 00:09):** main menu OK. Loading the profile hung on a black screen after `World::Begin -> Hub_PreRun`, with loader threads in `StringIntern` from `MapData::LoadMapData` and `Read2DTextureWithName`. Any map load overflows the table, so trimming text isn't enough; the limit has to be raised (stage 8).
6. **Profile-load reads (11-28, found in stage 8 test 4).** The mod's `OnAnyLoad` handler reads `cache/sjsonLoads.sjson`, which the runtime pass never saw (it only covers the main-menu load). MacShim's exists index made `io.open` return an empty file, and `read("*a")` returned `nil`, so the mod errored. The engine reports any Lua error during a profile load as **"Corrupted Save Data"** (`SaveErrorCorrupt`); the save itself was fine. Fixed: the build serves every file in the mod's `cache/` folder, and `read("*a")` returns `""` at end of file. The failed load rewrote `Profile3.sav`; it was restored from `hades2-20261128-101632-pre-stage7`.

### Stage 8: enlarge the string-intern table from an injected dylib (2026-11-28)

**What the Mac binary does** (from `llvm-objdump`; symbols are present, though local, so the dylib uses `nm` addresses plus the ASLR slide):
- `sgg::sHashes` (u64 × 262,144), `sgg::sIndices` (u32 × 262,144, -1 = empty) and `sgg::sBuffer` (12 MB) are touched only by `sgg::HashGuid::StringIntern`, `sgg::HashGuid::Lookup` and the `sgg::App` constructor. The constructor inlines the init behind `sgg::sInitialized`: it fills the tables, sets `sgg::HashGuid::gStringBuffer = sBuffer` and interns `""` (offset 0).
- Everything else reads strings through the **`gStringBuffer` pointer**. On Windows, code addresses `sBuffer` directly, which is why Hell2Modding needs mid-function hooks; the Mac build doesn't.
- The hash is `sgg::Hash(const char*, unsigned long)`; a `HashGuid` id is the string's byte offset in the buffer. The tables are guarded by `sgg::sRWLock`, which nothing else uses.
- `sStringsBuffer` (7 MB, text) and `sTempStringsBuffer` (256 KB) are separate; Hell2Modding enlarges them too, but the mod's English text fits (50%).

**The probe** (`stage8/intern_probe.c`, loaded with `DYLD_INSERT_LIBRARIES`; its constructor runs before the engine touches the table):
- Checks the game binary's UUID (`35CD2E50-…`), finds the slide and logs the table's fill level every 200 ms to `MPS_LOG`.
- In `replace` mode, it allocates 2,097,152 slots and a 64 MB buffer, overwrites the starts of `StringIntern` and `Lookup` with `ldr x16, #8; br x16; <address>` (`vm_protect` with `VM_PROT_COPY`), points `gStringBuffer` at its buffer, sets `sInitialized` so the constructor skips its init, and interns `""`.
- The game must be started by running the exe directly (`tools/probe_launch.sh`). `nohup` and other SIP-protected `/usr/bin` tools strip `DYLD_*` variables. A direct launch works with Steam running; it doesn't relaunch through Steam.

**Tests** (logs in `stage8/logs/`, not committed):

| # | Install | Mode | Result |
|---|---|---|---|
| 1 | vanilla | observe | Launch 3.5 s. 233,925 slots (89.2%), 8.77 MB (69.7%), text 3.11 MB (42.4%) |
| 2 | vanilla | replace | Launch 3.2 s, the same 233,925 strings, the menu draws; Profile3 → Crossroads plays normally (235,993) |
| 3 | stage 7, all English text | observe | Hang on the title screen at exactly **262,144 / 262,144** slots, bytes 80%; `sample`: `ReadTextData` → `StringIntern` |
| 4 | same | replace | Menu with the mod's logo, 275,152 strings. Profile load passes the map-load hang, then hits item 6 above ("Corrupted Save Data") |
| 5 | same, rebuilt with item 6's fix | replace | **Profile3 → Crossroads; the mod shows its "installation successful" screen.** 277,247 strings, no script errors, no overflows |
| play-test 2 (user) | same | replace | A full Tartarus run: shop, Megaera, boss; 284,150 strings. Hades 1 god voice lines and shop music are silent (audio banks); Aphrodite's and Megaera's lines play. On death, loading `Hub_Main` fails with Lua `not enough memory` → "Corrupted Save Data" (see below) |
| 6 | same | replace + `/LuaMemoryPoolSize=0` | The probe sees the option go 150 → 0 at 0.4 s, before Lua starts |

**Audio (probes 2026-11-28).** Play-test 2: Hades 1 god voice lines and Tartarus/shop music are silent.
- *Music/SFX:* the mod loads 6 banks with `rom.audio.load_bank` (MacShim dropped them). Hell2Modding calls `sgg::AudioManager::LoadBank` with a path override. On Mac, loading a package `<Name>` also loads `Audio/Desktop/<Name>.bank` even when no `.pkg` exists (the `MacPortSpikeLog_*` lines show the bank open), and stage 7 already places 5 of the 6 banks there. So MacShim's `load_bank` now calls the base `LoadPackages({ Name = <bank>, IgnoreAssert = true })`, and the build places the OST mod's `ModsNikkelMUnlockHadesMusic.bank`. Prediction: `Audio bank loaded successfully: ModsNikkelMHadesBiomesMusicTartarusModded`, and music plays.
- *Voice:* `LoadVoiceBank(name)` returns early unless `name` exactly matches an entry of `AudioData::Data` mActors (`Actors` in `Game/Audio.sjson`, plus whatever the engine adds: `ZagreusField` and `MelinoeField` load without an entry). None of the mod's `Modsnikkelmhadesbiomes*` banks (Zeus's included) loaded in play-test 2. Hell2Modding NOPs the check. The data equivalent: `tools/add_voice_actors.py` (run by `./stage7.sh build`) adds 19 actors to `Audio.sjson`, each with its character's GUID, as a `replace` placement. Prediction: `Voice bank loaded successfully: Modsnikkelmhadesbiomeszeus`, and Zeus speaks.
- *Probe:* `MPS_AUDIO=1 tools/probe_launch.sh start replace <name> /LuaMemoryPoolSize=0` logs every `LoadVoiceBank`/`LoadBank` call (flagging names that aren't actors) and dumps the actor list, through trampolines (the prologues are register saves, safe to copy).
- *Test 7 (11:15, menu only):* the trampolines work. Every package load calls `LoadBank(<same name>)`, which confirms the music route. The engine expands each `Actors` entry into `X`, `XField`, `XKeepsake` (246 names from 82 entries), which is why `ZagreusField` loads, and all 19 mod actors are present. The music banks load only when a run starts, so they still need a play-test.
- *Crash during play-test 3 (11:10, unrelated to the probe):* an accessibility client asked the game to raise its window; AppKit's accessibility notification hit `EXC_GUARD` (mach port `INVALID_OPTIONS`) and macOS killed the game. Report: `~/Library/Logs/DiagnosticReports/Retired/Hades II-2026-11-28-111007.ips`. Separately: never rebuild the probe dylib while the game has it loaded.
- *FMOD crash (11:15, test 7):* about 2 s after the "Installation successful!" screen, `SIGSEGV` at address `0x50` on an FMOD Studio thread (`libfmodstudio.dylib`), after all 7 mod banks loaded. Bisected with `MPS_SKIP_BANKS` (A: skip the 6 music/SFX banks; B: skip only the OST bank; C: only the OST bank; D: skip nothing, then PROCEED into the Crossroads): **no crash in any of the four.** D's audio-load sequence is identical to the crashing run's. No CoreAudio device change near the crash (only overload messages as the process died). So it's intermittent, cause unknown. Candidates: a race in FMOD, or bank lifetime (MacShim loads these banks with `LoadPackages`, package group 1; Hell2Modding uses `LoadBank` with group 2, Base). If it recurs, keep the crash report and the probe log.
- *FMOD memory pool (11:37, test 9): the cause of the 11:15 crash and an 11:35 freeze.* In run D the game froze after about 10 minutes with 1,147 `FMOD error 38 - Not enough memory or resources` lines, starting 80 s after the profile load. `App::Initialize` gives FMOD a pool of `(AudioMemoryPoolSize + AudioMemoryPoolVoiceSize)` MB, 115 + 500 by default, or none if `AudioMemoryPoolSize` is 0. The mod's banks alone are over 170 MB. Hell2Modding sets both to 0 ("mods will hit the limit otherwise"). With `/AudioMemoryPoolSize=0 /AudioMemoryPoolVoiceSize=0` (the probe confirms 115/500 → 0/0 at 0.4 s): Profile3 → PROCEED → Crossroads, **0 FMOD errors after 3 minutes**. `tools/probe_launch.sh` now passes all three pool options by default.
- *Play-test 4 (14:19): voices work, music doesn't.* The full run didn't freeze or crash: Megaera → death → Crossroads. Zeus's boon dialogue, Hades's "Alright wretches, get to work" and Megaera's lines all played. No music in rooms or the shop, but every mod music bank logged `loaded successfully`. Cause: the mod names its tracks by FMOD GUID (`MusicTrackData.Tartarus = { { Name = "{8c3b3234-…}" }, … }`). The engine passes every sound name to `FMOD::Studio::System::getEvent` as `event:<name>`, and FMOD only accepts a bare `{guid}` as an ID, so the lookup fails without any log line. Hell2Modding's `hook_fmodstudio_getevent` strips the `event:` prefix. The probe now does the same through a dyld `__interpose` of the game's `libfmodstudio` import, and logs any failed `getEvent`. Not yet tested in play.
- *Play-test 5 (play2.log): music works.* The probe logged `getEvent event:{e0faac8e-…} -> {e0faac8e-…}` (MusicHadesReset3_MC) with no failed lookups. The user heard the Tartarus music and the shop theme.
- *Run order:* quit, `./stage7.sh revert`, `./stage7.sh build`, `STAGE7_TEXT_EXCLUDE= ./stage7.sh apply`, launch as above. The run checkpoint may be in a modded room; that's fine as long as no vanilla launch happens in between.

**Lua heap cap.** `ScriptManager::InitLua` puts all of Lua in one TLSF pool of `sgg::ConfigOptions::LuaMemoryPoolSize` MB (default **150**). The pool is created once, so the run → Hub load (which, unlike a profile load, keeps the Lua state) runs out. If the option is < 1, Lua uses the system allocator with no cap. Hell2Modding sets it to 0 ("mods will hit the limit otherwise"); on Mac the engine's own command-line option `/LuaMemoryPoolSize=0` does the same.
