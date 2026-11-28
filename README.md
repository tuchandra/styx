# Zagreus' Journey → Mac: spike log

Goal: find out whether Zagreus' Journey (`../Hades-II-HadesBiomes`) can run on native Mac Hades II without Hell2Modding.

## Status (2026-11-27)

- **Stages 1–4 succeeded.** With vanilla Lua and file drops only, a Hades 1 room loads, renders and works as a run room: an encounter, enemies, room clear, a reward, an exit door, and a transition into a vanilla Erebus room. A hand-ported Hades 1 enemy (Wretched Thug) spawns, is drawn from Hades 1 Bink videos, walks, attacks and dies.
- **Game install right now:** `damage_meter` from `hades2-mac-mods`, plus stage 7 (Zagreus' Journey through MacShim) applied. Undo: `./stage7.sh revert`.
- **Next:** see [Open problems](#open-problems).

## What we know

### Hell2Modding features the mod needs, and their Mac replacements

| Mod uses (Hell2Modding) | Mac replacement | Status |
|---|---|---|
| `rom.data.register_sjson_file` (new sjson files) | Copy the file into `Content/Game/<folder>/`. The engine scans folders at startup. | Works for `Game/Obstacles`, `Units`, `Weapons`, `Projectiles`, `Animations` (stages 1, 3, 4) |
| `rom.data.load_package_overrides_set` (biome packages) | One `MapGroups.sjson` group per map pattern, plus `LoadPackages` on the hub room or encounter for the rest | Works (stages 2, 3) |
| Lua `LoadPackages` from a script | Works, but packages unload on the next `LoadMap` | Works within one map |
| `sjson.hook` (49 uses, edits game data on load) | Apply the edits offline and write the files to disk | Not tried |
| `rom.audio.load_bank`, `rom.tethers.add`, `rom.data.get_hash_guid_from_string` | None yet | Not tried |
| ModUtil/ENVY (function wrapping, module loading) | Plain Lua appended to a vanilla script (stage 3 wraps `StartOver` by hand) | Small case works |
| ImGui config | A config file | Not tried |
| In-game first-time setup (copies Hades 1 files) | Offline Python. All source files exist on Mac (`check_h1.py`) | Bink copy works (stage 4) |
| `rom.data.register_plugin_file` (Bink `.bik`/`.bik_atlas`) | Copy Hades 1 `Movies/X` → `Movies/1080p/X` and `Movies/720p/X` → `Movies/720p/X` | Works (stage 4) |

### Engine and data facts

- **Packages:** the `.pkg` format is the same on Mac and Windows (Mac Hades II packages even contain `Temp\Win\Atlases` paths). The mod's prebuilt packages load and their Hades 1 textures render.
- **MapGroups:** a map gets only its **first** matching group in `MapGroups.sjson`. Every other package has to come from Lua `LoadPackages`.
- **Room-level packages:** hub rooms (`HubRoomData`) have a `LoadPackages` field, loaded right after the map by `DeathAreaRoomTransition`. Run rooms don't have one. Use the encounter's `LoadPackages` instead: `StartRoom` → `LoadSpawnPackages(encounter)` loads it right after the map.
- **Enemy art lives in biome packages.** For example, Erebus enemies are in `BiomeF.pkg`, which loads through the `F_*` MapGroup. A room outside that group must list the biome package explicitly, or enemies draw as black silhouettes but still fight.
- **Hades 1 enemies** need: the unit, weapon and projectile sjson entries (Hades 1 kept some values there that Hades II reads from Lua, e.g. `Life.DeathGraphic` → `EnemyData.DeathAnimation`, weapon `SelfVelocity` → `AIData.FireSelfVelocity`); the `CharacterAnim_Enemies_*` animation file; its Bink videos in `Movies/` (listed in `room.Binks` so `StartRoomPreLoadBinks` loads them); and converted `EnemyData`/`WeaponData` Lua with AI keys renamed (`AIAttackDistance` → `AttackDistance`, ...). Hades II's `AggroAI` drives the Thug.
- **Hand-written encounters** (no `InheritFrom`, explicit `SpawnWaves`) must set `SpawnIntervalMin`/`SpawnIntervalMax`. Generated encounters inherit them.
- **Maps:** the mod's prebuilt `.thing_bin` plus the Hades 1 `.map_text` load as-is. The `.map_text` structure matches Hades II's (Hades II adds only `ShadowPlaneDepth`).
- **Obstacles:** all of `A_Combat01`'s obstacles are already defined by Hades II, including the exit door `TartarusDoor03b`. Other rooms may need Hades 1-only obstacles added as new sjson files. Check with `tools/analyze_map.py <map>`.
- **Name clashes:** Hades II has its own Tartarus (`I_*` maps, `BiomeI.pkg`). Hades 1 Tartarus is `A_*`. 164 of the 201 `Tilesets\Tartarus\*` texture names in the mod package also exist in Hades II, so the mod renames its packages (`...ModsNikkelMHadesBiomes`) and uses free map prefixes (Asphodel → `X_`, because Hades II uses `B_`).
- Hades II map prefixes: F Erebus, G Oceanus, H Fields of Mourning, I Tartarus, N Ephyra, O Thessaly, P Olympus, Q Summit.

### Vanilla Lua hooks the spike uses

- **Load order:** `RoomLogic.lua` imports `RunData.lua` (all data files) and `DeathLoopLogic.lua` before its tail, so code appended to it can see and override everything.
- **Inheritance:** `SetupRunData` runs at every `StartNewRun`. It resolves `InheritFrom` for `RoomData` and `EncounterData`, and sets `RoomSetName` for every room in `RoomSetData`. A room added to `RoomSetData.F` but not to `RoomSets.F` gets the Erebus defaults, and vanilla runs never pick it.
- **Starting a run:** leaving the Training Grounds calls `UseEscapeDoor` → `StartOver(args)`. Setting `args.StartingRoomName` starts the run in any `RoomData` room.
- **Exit doors:** door obstacles that inherit `ExitDoor` join the `ExitDoors` group through their `SetupEvents`. `StartRoom` and `DoUnlockRoomExits` handle the rest. The next room comes from `ChooseNextRoomData`, which takes `LinkedRoom` as-is (no eligibility check), otherwise picks from `RoomSets[RoomSetName]`.
- **Hub-style rooms** need `EntranceFunctionName = "EnterHubRoomPresentation"`. Otherwise the run-room `StartRoomPresentation` runs and crashes on the missing encounter, leaving input blocked.
- **Logging:** release builds stub `DebugPrint`, even with `/VerboseScriptLogging=true`. Use `MacPortSpikeLog(msg)` (in `stageN/spike.lua`) and grep the log with `./stageN.sh log`.

## Open problems

1. **Hades 1 enemies at scale.** One Thug works by hand (stage 4). The other ~100 need the mod's own conversion code (`EnemyData.lua`, `WeaponData.lua`, `Enemies.sjson.lua`, ...), which points to item 5. Stage 4's two glitches are probably parts of that code I skipped (see stage 4 result).
2. **Real mod room data.** Load the mod's `HadesRoomDataTartarus.lua`/`RoomSets.lua` (with `BaseTartarus`) instead of a hand-written room, and chain `A_*` rooms through the mod's room sets.
3. **Mod-defined animations.** For example, the bat cluster's `ModsNikkelMHadesBiomesBatCluster` and the Hades 1 door look `HadesDoorLocked` come from `sjson.hook` edits to `Game/Animations` and `Game/Obstacles`. Needs the offline sjson step.
4. **Audio banks** (`rom.audio.load_bank`).
5. **A Lua loader plus a ModUtil/ENVY shim**, so the mod's `src/` runs mostly unchanged instead of hand-ported snippets.
6. **Offline install:** the mod's first-time Hades 1 file copy and all 49 `sjson.hook` edits, done in Python.

## Safety and undo

- Back up saves before each apply. Each `./stageN.sh apply` does this into `../save-backups/hades2-<ts>-pre-stageN/`. Oldest backup (before any spike work): `../save-backups/hades2-20261127-213540` (saves folder plus Steam userdata 1145350). To restore: quit the game, then copy `Hades II/` back into `~/Library/Application Support/Supergiant Games/`.
- `./stageN.sh revert` removes the stage's added files and restores the files it modified (`Scripts/RoomLogic.lua`, `Game/MapGroups.sjson`) from `stageN/state/orig/`. Stages refuse to apply while another stage is applied or the game is running.
- **Run checkpoints:** every room entered in a run saves a checkpoint (`ProfileN_Temp.sav`), and launching the game resumes it. The checkpoint holds its own copy of the room and encounter tables, so fixing the Lua data doesn't fix an already-saved room (stage 4 run 2 resumed into the old, broken encounter). Use Undo Night and start a fresh run after changing data. Before reverting a stage, make sure the checkpoint isn't in a modded room. Either go through the door into a vanilla room, or use pause → **Undo Night**, which rolls back to the save from when you last left the Crossroads (`ProfileN.sav`).
- Testing happens on Profile3.
- `hades2-mac-mods/vanilla-backup` matches the current game build (buildid 25481925).

## Stage log

### Stage 1: new package and new sjson file (`./stage1.sh`)

Question: with vanilla Lua only, can the engine load a new `.pkg` and pick up a new `.sjson` in `Game/Obstacles/`?

Setup: copies `TartarusModsNikkelMHadesBiomes.pkg` into `Content/Packages/`. Adds `Game/Obstacles/ZZMacPortSpike.sjson` with two statues: one using a Hades II texture (control), one using `Tartarus_Statue_Fury_02`, a texture only in the mod package. `stage1/spike.lua` loads the package and spawns both in the Training Grounds.

Result (3 runs): the package loads via `LoadPackages`, the new sjson file is picked up, and the mod-only Fury statue renders and can be moved. Side results: `DebugPrint` doesn't reach the log, so `MacPortSpikeLog` was born here. `SetScale` on the statues had no visible effect (not investigated).

### Stage 2: walk into Hades 1's `A_Combat01` as a hub room (`./stage2.sh`)

Question: can vanilla Hades II load and render a whole Hades 1 room and let Melinoë walk in it?

Setup: 5 mod packages, the mod's `A_Combat01.thing_bin`, Hades 1's `A_Combat01.map_text`, an `A_*` → `TartarusModsNikkelMHadesBiomes` MapGroup (`tools/add_map_group.py`, keeps the vanilla file's encoding). `stage2/spike.lua` registers the room as `HubRoomData.A_Combat01` and `LoadMap`s into it from the Training Grounds.

Result (3 runs, 21:58–22:03):
1. Room rendered, but the hub transition crashed in `StartRoomPresentation` (no encounter) and input froze. Fixed with `EntranceFunctionName = "EnterHubRoomPresentation"`.
2. One MapGroup per package (all `A_*`): only the first group loaded, so the room was dark. That's how we learned first match wins.
3. One MapGroup (Tartarus), plus the extra packages via `HubRoomData.LoadPackages`: fully lit room, Melinoë moves, dashes and attacks, and no script errors.

### Stage 3: a run room with enemies and an exit door (`./stage3.sh`)

Question: can a Hades 1 room work as a real run room?

Setup: the same files as stage 2, plus `Game/Obstacles/ZZMacPortSpikeStage3.sjson`, which defines `ModsNikkelMHadesBiomesTartarusBatCluster` (inherits Hades II's invisible `TartarusBatCluster`). `stage3/spike.lua`:
- `EncounterData.MacPortSpikeTartarusEncounter`: inherits `GeneratedF`. Its `LoadPackages` lists `BiomeF` plus the 4 extra mod packages.
- `RoomSetData.F.A_Combat01`: inherits `BaseF_Combat`, uses that encounter, `LinkedRoom = "F_Combat01"`.
- Wraps `StartOver` so normal runs start in `A_Combat01`. Bounty runs (`ActiveBounty`) and runs with an explicit starting room are left alone.

Result:
1. (22:13) Full flow worked: run start → `A_Combat01` (encounter and Boon reward chosen, 3 enemies, 1 door in `ExitDoors`) → fight → room clear → Zeus boon → door unlocked → `F_Combat01`. Mod packages unloaded on exit. No script errors, and the bat cluster error is gone. **But the enemies drew as black silhouettes**, because `BiomeF` wasn't loaded.
2. (22:17) Added `BiomeF` to the encounter's `LoadPackages`: enemies fully drawn. The same flow worked again through to `F_Combat01`.

Observed in play: zoom, entrance and exit walk-ins (as in Hades 1) and the reward position all looked right. The door uses Hades II's `TartarusDoor03b` look, not the mod's Hades 1 version (see open problem 3).

### Stage 4: Hades 1 Wretched Thugs (`./stage4.sh`)

Question: can a Hades 1 enemy run in Hades II from file drops and Lua only? This needs new `Game/Units`, `Game/Weapons`, `Game/Projectiles` and `Game/Animations` sjson files to be picked up (only `Game/Obstacles` is proven), and Hades 1 Bink videos to play as enemy art. The mod adds weapons and projectiles by merging into `PlayerWeapons.sjson`/`PlayerProjectiles.sjson` through `sjson.hook`, so new files in those folders are untested.

How the mod builds a Hades 1 enemy (the parts the Thug needs):
- `Enemies.sjson.lua`: merges Hades 1 units into Hades II's `Enemies.sjson`, renaming clashes (`mod.EnemyNameMappings`, e.g. `Swarmer` → `HadesSwarmer`). `HeavyMelee` doesn't clash. `BaseThug` gets `InheritFrom = "1_BaseEnemy"`, `DefaultAngle = 0`.
- `CharacterAnim_Enemies_WretchThug.sjson` is copied whole, with two fixes (`RequiredFileData.lua`). Its animations use `VideoTexture = "EnemyWretchThug*_Bink"`, Bink videos the first-time setup copies from Hades 1's `Movies/`.
- `EnemyData.lua` / `WeaponData.lua` (about 4,200 lines plus a weapon pass): convert the Hades 1 Lua data (`HadesEnemyData.lua`, `HadesWeaponData.lua`). They move sjson values into Lua (`Life.DeathGraphic` → `DeathAnimation`, weapon `SelfVelocity` → `AIData.FireSelfVelocity`, ...), rename AI keys (`AIAttackDistance` → `AttackDistance`, ...) and apply a shared `BaseVulnerableEnemy` replacement.

`./stage4.sh apply` (refuses if the game is running or stages 1–3 are applied):
- Same base as stage 3: 5 mod packages, the `A_Combat01` map, the `A_*` MapGroup, and the bat cluster obstacle (now `ZZMacPortSpikeBatCluster.sjson`).
- `stage4/build.py` copies `BaseThug`/`HeavyMelee` (unit), `HeavyMelee` (weapon, projectile) and the Thug animation file from Hades 1, applying the mod's edits. It drops `BaseThug`'s collision weapon, whose base `1_BaseTrapWeapon` Hades II lacks. Output goes to `Game/{Units,Weapons,Projectiles,Animations}/ZZMacPortSpikeThug.sjson`.
- Copies the 6 Thug Bink videos and atlases (`.bik`, `.bik_atlas`) into `Movies/1080p/` and `Movies/720p/`.
- `stage4/spike.lua`: hand-converted `EnemyData.HeavyMelee` (`AggroAI`) and `WeaponData.HeavyMelee`. Encounter `MacPortSpikeThugEncounter`: one wave of 3 Thugs. The room lists the Thug Binks so `StartRoomPreLoadBinks` loads them. No `BiomeF`.

Applied 2026-11-27 22:27. Save backup: `../save-backups/hades2-20261127-222706-pre-stage4`.

Result: run 1 (22:27). Lua error in the spawn loop: `RandomLogic.lua:110: attempt to perform arithmetic on local 'high' (a nil value)`, from `EncounterLogic.lua:631` `RandomFloat( encounter.SpawnIntervalMin, encounter.SpawnIntervalMax )`. A hand-written encounter must set both. No Thugs spawned, and input stayed blocked. Says nothing yet about the new sjson files or Binks.

Run 2: adds `SpawnIntervalMin = 0.2`, `SpawnIntervalMax = 0.4` to `MacPortSpikeThugEncounter`.
- Applied 2026-11-27 22:29. Save backup: `../save-backups/hades2-20261127-222909-pre-stage4`.

Result: run 2 (22:29–22:30).
- Launching resumed the checkpoint from run 1 and crashed the same way: the saved room kept its own copy of the old encounter. The user went back to the Training Grounds and started a fresh run.
- Fresh run: `encounter=MacPortSpikeThugEncounter`, then after 4s `enemies=4 thugs=3`. No script errors, and no missing-unit, weapon or animation errors.
- **The Thugs appeared, fully drawn, walked, attacked and could be killed. Room clear and boon worked.**
- So new files in `Game/Units`, `Game/Weapons`, `Game/Projectiles` and `Game/Animations` are picked up, and Hades 1 Bink videos copied into `Movies/1080p`/`720p` work as enemy art.
- Two glitches, likely from parts of the mod's conversion I skipped:
  - The last Thug's body stayed on screen until the boon was being picked up. The mod sets `ManualDeathAnimation = true` and `DestroyDelay = 0.15` on every Hades 1 enemy and plays the death animation on a separate obstacle (its `BaseVulnerableEnemy` replacement in `EnemyData.lua`). I left Hades II's default, which plays it on the unit itself with `DestroyDelay = 2.0`.
  - No spawn-in animation. Unverified guess: Hades II only plays `ActivateAnimation` when `UseActivatePresentation` is set (as on `Brawler`), and I didn't set it.

### Stage 5: a shim so the mod's own Lua runs (`./stage5.sh`)

Goal: run Zagreus' Journey's real scripts instead of hand ports. Hell2Modding provides native `rom.*`, and the mod's dependencies are Lua mods on top of it. If the game's Lua has the standard libraries they need, the shim only has to supply `rom.*`.

Sources (all in `~/code/hades/`):
- `Hell2Modding/`: native mod loader, cloned from GitHub. `docs/lua/` is the `rom.*` API reference.
- `thunderstore-deps/`: the exact dependency versions from the mod's `thunderstore.toml`, downloaded from Thunderstore: `LuaENVY-ENVY-1.2.1`, `SGG_Modding-SJSON-1.0.2`, `SGG_Modding-ModUtil-4.0.1`, `SGG_Modding-Chalk-2.1.1`, `SGG_Modding-ReLoad-1.0.3`. The GitHub repos named `ENVY` and `SJSON` are not these: one is a stub, the other a Python package.

How the mod loads under Hell2Modding:
- Each mod gets its own `_ENV` with `_PLUGIN` (guid, version, folder paths), `rom` and `public`. `rom.mods[guid]` is another mod's `_ENV`.
- `main.lua` calls ENVY's `auto()` (gives `import`, `public`, `private`, per-plugin globals), then `game = rom.game` (the game's globals), then takes SJSON, ModUtil, Chalk (config) and ReLoad from `rom.mods`.
- Inside `modutil.once_loaded.game(...)` it `import`s about 200 files in order. Data and logic files change game tables and wrap functions (`modutil.mod.Path.Wrap`). The `*.sjson.lua` files register `sjson.hook` callbacks.
- `sjson.hook` (SJSON mod) is built on `rom.data.on_sjson_read_as_string`: the engine hands each sjson file's text to Lua as it reads it. Mac has no such hook, so these edits must run **offline**: run the `*.sjson.lua` files under desktop Lua with a recording `sjson.hook`, apply the callbacks to the vanilla files, and install the results (new files are picked up, stage 4).
- Some Lua files read files at runtime: `mod.DecodeSjsonFile` on Hades 1's sjson, for example `Enemies.sjson.lua` builds `mod.HadesSjsonEnemiesTable`, which `EnemyData.lua` uses later. That needs `io` in the game, or offline-generated tables.

Library needs (counted calls in ENVY, ModUtil, ReLoad, Chalk): `debug.getinfo` (23), `getfenv` (21), `debug.getupvalue` (18), `setfenv` (17), `load` (10), `debug.upvaluejoin` (7), `debug.setupvalue` (4), `io.open`, `loadfile`, `debug.sethook`, ... `setfenv`/`getfenv` don't exist in plain Lua 5.2, so ENVY must define them through `debug`. Hades II embeds **Lua 5.2** (`strings` on the binary). Homebrew only has 5.4/5.5. For 5.2-accurate offline tests, build 5.2.4 from lua.org into `~/.local/lua52`.

Step 1, the probe: `stage5/probe.lua` logs `_VERSION`, whether each library function exists, and whether `load` with an env table, `io.open` and `debug.getupvalue` actually work. It only appends to `RoomLogic.lua`.

Plan after the probe:
1. **Runtime shim:** a `rom.*` subset (`mods`, `game = _G`, `log`, `path`, `paths`, `on_import`, `config`/`toml` stand-ins, `data` no-ops), `_PLUGIN`, and a loader that runs the real ENVY, SJSON, ModUtil, Chalk and ReLoad, then the mod's `main.lua`, from files copied into `Content/Scripts/`. If `debug` or `load` is missing, write minimal stand-ins for the parts of ENVY/ModUtil the mod uses instead.
2. **Offline sjson:** run the mod's `*.sjson.lua` under Lua with the same shim plus a recording `sjson.hook`, and write the outputs.
3. Skip the mod's in-game installer (`FirstTimeSetup.lua`); do its file copies offline as in stage 4.

Applied 2026-11-27 22:38 (stage 4 reverted first; Profile3 had loaded into the Training Grounds, not the run checkpoint). Save backup: `../save-backups/hades2-20261127-223828-pre-stage5`.

Result: probe (22:39). Hades II's Lua is plain **Lua 5.2**:
- **Present:** the full `debug` library (`getupvalue` works), `load` with an env table (works), `loadfile`, `dofile`, the game's `Import`, `coroutine`, `string.dump`, `bit32`, `utf8`, `table.pack`/`table.unpack`, `rawlen`.
- **Missing:** `io`, `os` (no `os.clock`), `require`, `package`, and the 5.1 functions `setfenv`, `getfenv`, `loadstring`, `unpack`, `module`.

What this means:
- ENVY runs as-is: it builds `setfenv`/`getfenv` from `debug` when they're missing, and its `import` is `loadfile(path, "t", env)`. Not yet tested: whether `loadfile` accepts an absolute path in-game.
- No `io`: nothing in-game can read files except Lua code via `loadfile`/`Import`. SJSON's `decode_file`, Chalk's config file and the mod's `mod.DecodeSjsonFile` (reads Hades 1 sjson) need replacing. Generate the data offline as `.lua` files that return tables, and load those.
- No `os`: the shim needs an `os` stand-in (`os.clock` is used for load timing in `main.lua`).
- The shim is a small Hell2Modding-style plugin loader: per-plugin `_ENV` (`setmetatable({}, { __index = _G })` plus `_PLUGIN`, `rom`, `public`), `rom.mods[guid]` = that env, `main.lua` loaded with `loadfile(path, "t", env)`.

Probe reverted (22:45). The game install is back to `damage_meter` only.

Dependency map (full chain, from each `manifest.json`; all in `../thunderstore-deps/` except Hell2Modding):
- `Hell2Modding` (native, Windows only) is built on **ReturnOfModdingBase** (`../ReturnOfModdingBase`, pinned commit `6933605`; plugin loader, `rom.mods`, `rom.on_import`) and **lovely** (text patches to game Lua at load; the mod has `src/lovely/EncounterLogic.toml` and `CombatLogic.toml`, which can be applied offline to the script files instead).
- `LuaENVY-ENVY` 1.2.1 and the older `SGG_Modding-ENVY` 1.0.0, which most dependencies still use. Pure Lua: per-plugin environments, `import` via `loadfile`.
- `SGG_Modding-SJSON` 1.0.2: sjson `decode`/`encode` in pure Lua (`hsjson.lua`), `hook` via `rom.data.on_sjson_read_as_string` (native, so offline on Mac), `decode_file` via `io` (missing in-game).
- `SGG_Modding-Chalk` 2.1.1: config files via `rom.config` (native) and `rom.toml`. Replace with a stand-in that returns `config.lua`'s defaults.
- `SGG_Modding-ReLoad` 1.0.3: reload-safe loading plus pre/post import queues on `rom.on_import`.
- `SGG_Modding-DemonDaemon` 1.0.1: reads each plugin's `modfile.txt` with `io`, then queues `Top Import X` / `Import X` to run before/after a target game script (`To "Scripts/Main.lua"`) through ReLoad's import queues. On Mac, read the modfiles offline and inject the calls into the target game scripts.
- `SGG_Modding-ModUtil` 4.0.1: `main.lua` is a plugin. Its core (`register.lua`, `config.lua`, `ModUtil.lua`, `ModUtil.Extra.lua` before `Main.lua`; `ModUtil.Main.lua`, `ModUtil.Hades.lua`, `ready.lua` after it) loads through DemonDaemon's `modfile.txt`. `once_loaded.game` fires on the post-import of `RoomLogic.lua`.
- The mod also lists `zannc-SharedKeepsakePort`, `NikkelM-Cosmetics_API` and `NikkelM-Hades_OST_for_the_Music_Maker`. Not looked at yet.

Shim design that follows:
- `rom.on_import` pre/post: inject `MacShim.PreImport("X.lua")` / `MacShim.PostImport("X.lua")` at the top/bottom of the game scripts that matter (`Main.lua`, `RoomLogic.lua`, the mod's lovely targets), using the same offline text patching as `hades2-mac-mods`.
- Plugin loader: load ENVY, SJSON, Chalk stand-in, ReLoad, ModUtil and the mod in dependency order, each with its own `_ENV`, through `loadfile` from a folder under `Content/Scripts/`. The absolute path is baked in at install time.
- Offline step (desktop Lua 5.2): expand `modfile.txt`, run `*.sjson.lua` hooks, apply lovely patches, generate `.lua` data files for what the mod reads with `io` at runtime.

### Stage 6: MacShim loads the mod's dependencies in-game (`./stage6.sh`)

MacShim (`shim/macshim.lua`) is a Lua version of the Hell2Modding pieces the mod's dependencies use, modelled on `../ReturnOfModdingBase/src/lua/` and `../Hell2Modding/src/hades2/hades_lua.hpp`:
- **Plugins:** each gets an `_ENV` whose `__index` is `plugin_G` (a copy of `_G`'s keys that don't start with an uppercase letter, plus `rom`), with `_PLUGIN` (guid, version, dependencies, folder paths). `rom.mods[guid]` is that `_ENV`. `main.lua` runs via `loadfile(path, "t", env)` in dependency order (from each `manifest.json`).
- **Import hooks:** `rom.on_import.pre/post`. The engine loads `Main.lua` and `RoomLogic.lua` itself, so stage 6 adds a hook line at the top and bottom of each. Everything else is loaded through the global `Import`, which MacShim wraps.
- **Standard library gaps:** `io.open` reads *virtual files*, text files that `tools/build_shim.py` turns into Lua files returning a string (`vfs/`, `vfs_index.lua`). Writes are dropped. There's an `os` stub and a `require` that serves the standard libraries plus `lpeg`.
- **lpeg:** SJSON's decoder needs LPeg, a C library Hell2Modding bundles. MacShim uses LuLPeg (`../LuLPeg`, commit `f07f5be`), a pure Lua port. It decodes Hades 1's `Enemies.sjson` (117 KB) in 0.44 s on desktop Lua 5.2.
- **Other `rom` parts:** `rom.config`/`rom.toml` (for Chalk) keep config in memory, so plugins get their `config.lua` defaults. `rom.data.on_sjson_read_as_string` hooks are recorded but not applied (that needs an offline step). `rom.gui` is a no-op.
- **Logging:** `MacShim.log` buffers until `RoomLogic.lua` finishes, then logs through `MacPortSpikeLog_shim_<msg>`.

Files:
- `tools/build_shim.py OUT --lpeg ../LuLPeg/lulpeg.lua PLUGIN_DIR...` builds the folder.
- `tools/fake_game.lua SHIM_DIR`, run with `~/.local/lua52/bin/lua` (Lua 5.2.4 built from lua.org), is a desktop harness. It removes `io`/`os`/`require` like the game does, stubs `Import`, `LoadPackages` and `OnAnyLoad`, and replays the load order. Build into a `.../Content/Scripts/MacShim` path so `rom.paths.Content()` resolves.
- `shim/plugins/MacPortSpike-ShimTest` is a test plugin set up like the mod's `main.lua` (ENVY `auto`, `import_as_fallback(game)`, Chalk config, ReLoad loader, `once_loaded.game`). It wraps `StartOver` with `modutil.mod.Path.Wrap` to start runs in `F_Combat01`.

Game install changes:
- Adds `Scripts/MacShim/`.
- Adds one line at the top and bottom of `Scripts/Main.lua` (CRLF kept) and `Scripts/RoomLogic.lua`.
- Undo: `./stage6.sh revert` (restores both files, deletes the folder).

Result: load test (22:52). I launched the game to the main menu and quit it.
- Every plugin loaded: LuaENVY-ENVY, SGG_Modding-ENVY, ReLoad, Chalk, SJSON (with LuLPeg), DemonDaemon (it read ModUtil's `modfile.txt` from a virtual file), ModUtil and ShimTest.
- ModUtil's `once_loaded.game` and `on_all_mods_loaded` callbacks ran.
- No script errors.
- This also confirms that `loadfile` accepts absolute paths in-game.

Result: run (22:54). The user loaded their profile and walked out of the Training Grounds. ShimTest's ModUtil wrap sent the run to `F_Combat01` (log: `Hub_PreRun -> F_Combat01`). They cleared it and went on to `F_Combat06`. Everything looked normal, with no script errors.
- The plugins loaded twice: at game start and again when the profile loaded (22:53:30 and 22:53:49). The engine seems to run the scripts again, in a fresh Lua state, when a profile loads. Plugins have to be fine with that, as they would be under Hell2Modding, where the same hooks fire.

Reverted (22:58), with the profile checkpoint in vanilla `F_Combat06`. Stage 6 changes no room data, so that's safe.

### Stage 7: Zagreus' Journey through MacShim (`./stage7.sh`)

Goal: run the real mod (`../Hades-II-HadesBiomes` at 1.3.1, `src/` and `data/` unchanged) with all its dependencies.

**Dependencies.** The mod's three remaining dependencies pull in three more. A mod manager installs the newest version of each dependency, not the listed minimum, and the listed ones clash (SharedKeepsakePort 1.5.0 calls GodsAPI with `internalKeepsakeName`, which GodsAPI 2.0.7 reads as `internalBoonName`). So stage 7 uses the latest from Thunderstore (2026-11-27), in `../thunderstore-deps/`: zannc-GodsAPI 2.1.5, zannc-KeepsakeExtender 2.0.4, zannc-SharedKeepsakePort 1.5.0, NikkelM-Cosmetics_API 3.0.2, NikkelM-Music_Maker_API 1.1.0, NikkelM-Hades_OST_for_the_Music_Maker 1.5.4. None of them needs more native features than the mod.

**What the mod needs beyond stage 6**, and how stage 7 handles it:

| Mod needs | Stage 7 |
|---|---|
| First-time setup: copies Hades 1 videos, maps, banks and sjson into `plugins_data`, from inside sjson hooks | Runs offline, for real (desktop pass below). Copies are recorded, not done |
| 49+ `sjson.hook` edits (Hell2Modding applies them as the engine reads each file) | Applied offline to the vanilla file; the result replaces it in `Content/Game` |
| `register_sjson_file`, `register_plugin_file`, Hell2Modding's scan of `plugins_data/<guid>/Hell2Modding-SJSON/` | Files hard-linked into `Content/Game/...` and `Content/...` (`placements.tsv`) |
| `load_package_overrides_set` (biome package also loads Fx/RoomManager/Dev packages) | MacShim expands Lua `LoadPackages` calls, and after each map load (`OnAnyLoad`) loads the rest of that map group's list (`map_groups.lua` from the hooked `MapGroups.sjson`) |
| A package loaded by its `plugins_data` path (SharedKeepsakePort) | MacShim passes the bare name; the `.pkg` goes into `Content/Packages/{1080p,720p}` |
| Lovely patches (mod: `CombatLogic`, `EncounterLogic`; Cosmetics_API: 5 files; KeepsakeExtender: `KeepsakeLogic`) | `tools/apply_lovely.py`, a port of lovely-lib's pattern patches (`../lovely-lib` at Hell2Modding's pin `19f5a98`) |
| `io` reads at runtime (13 files, 1 MB: Hades 1 sjson, the mod's hidden config and `.cfg`) | Virtual files, found by the runtime pass |
| `rom.path.exists`/`io.open` checks on ~2,400 installed files | `exists_index.lua` |
| Chalk config that persists (`firstTimeSetup` turns false after the install) | `config_values.lua`, saved by the install pass |
| `rom.audio.load_bank` (Hades 1 music and ambience), `rom.tethers.add` | Not done: logged as unsupported. Music in Hades 1 regions will be missing |
| ImGui config window | None. The config is fixed at build time |

A Hell2Modding detail that matters: `rom.path.combine` skips non-string arguments (ReturnOfModdingBase `path.cpp`). GodsAPI and the OST mod pass `rom.paths.Content` without calling it, so their hook paths are relative and never fire under Hell2Modding either. MacShim matches that.

**The offline passes** (`tools/offline.lua`, desktop Lua 5.2). They load the same MacShim folder the game will load, at the same virtual paths (`Content/Scripts/MacShim/...`), but with real file access. Reads come from the game installs, and every write lands in `stage7/build/staging/`. They run the game's real `Main.lua` and `RoomLogic.lua` (with everything they `Import`), so plugins see the real game data. Engine natives are stubbed: every name the scripts call but never define, plus a few return values (`GetConfigOptionValue` returns false, so `RunData.lua` loads the full game, not the demo; `randomint` returns its low bound). `thread` runs nothing, since no time passes.
- `install`: with `firstTimeSetup = true` and the Hades 1 path set, the mod runs its own uninstall and install. Then each recorded sjson hook runs on the vanilla file, in engine folder order (the mod finishes its install in the last `Animations` hook). Result: "Finished mod installation and first time setup". 62 hooked files, 1,398 recorded copies (4 GB, mostly Bink videos), 481 registered sjson files. About 3 minutes, mostly LuLPeg decoding large Hades II files.
- `runtime`: loads again with the saved config and hidden config. The mod logs "Mod loaded successfully! (took 5.4s)". It records the 13 files the mod reads, which become virtual files.
- `check`: loads the final in-game folder with the in-game shim's file access (virtual files and the exists index only). The mod reports a valid installation.

`./stage7.sh build` runs all of this and touches nothing in the game. `./stage7.sh apply` then:
- backs up saves (`../save-backups/hades2-<ts>-pre-stage7`),
- adds 2,413 files to `Content` with `tools/place_files.py`: Bink videos, maps, packages, sjson and banks. They're hard links to the Hades 1 install, the mod repo's `data/` or the staging folder, so they use no extra disk (the disk has 13 GB free). It refuses to replace any existing file,
- replaces 62 vanilla `Content/Game/**/*.sjson` files with their hooked versions (originals moved to `stage7/state/placed/orig/`),
- adds `Scripts/MacShim/` (the built folder),
- applies the lovely patches to 8 scripts and adds the stage 6 hook lines to `Main.lua`/`RoomLogic.lua` (originals in `stage7/state/orig/Scripts/`).

Undo: `./stage7.sh revert`, which deletes every added file (from `stage7/state/placed/added.txt`), moves the 62 originals back, restores the 10 scripts and deletes `Scripts/MacShim/`. Fallbacks: `../hades2-mac-mods/tools/restore-vanilla.sh` (Scripts and Game; it doesn't remove added Movies/Maps/Packages files) or Steam → Verify integrity.

Load test 1 (23:40). Applied, launched to the main menu, quit. All 14 plugins loaded, then the mod's load failed: `FAILED post RoomLogic.lua: not enough memory`. The game's Lua runs out of memory where desktop Lua doesn't. On desktop the load peaked at 250 MB, in LuLPeg decoding the mod's Hades 1 sjson. Reverted to measure on vanilla scripts.

Fix: **sjson decode cache.** The runtime pass saves each decode's input text and result (`decoded/NNNN.lua`, 12 files, 2.2 MB, with SJSON's order/array metatables). MacShim's wrapped `decode` returns a fresh copy of the saved table when the text matches, so LuLPeg never runs in-game. Texts are compared without `\r`, because virtual files are Lua long strings, which turn CRLF into LF. Also: a full GC before the RoomLogic post-import (where the mod loads) and a more eager GC during it. And the shim log now carries the Lua heap size, along with the mod's `[Script Loading]` steps and its `print` output (it prints its errors).

Load test 2 (23:51). Applied again, launched to the main menu, quit.
- **The mod loaded: "Mod loaded successfully!"**, with no script errors. All `[Script Loading]` steps ran, the late imports ran, and the hidden config said the install is valid.
- Lua heap: 67 MB after the game's own scripts (that's the base game, plus 2 MB for the plugins), 118 MB at the peak of the mod's load, 100 MB after it. So the mod adds about 33 MB, half again the base game's Lua data. On desktop Lua 5.2 the same load peaks at about 180 MB, because its GC is lazier.
- The only new engine error: no Metal shader file for the mod's `NikkelM-HadesBiomesMainMenu` package. The engine looks for one for every package name, even the shim's log lines. Probably harmless.

**Correction to load test 2:** the Lua side loaded, but the engine never reached the main menu. My test quit after 15 s and didn't check the screen. On the user's launch (23:53) the game sat on the Supergiant title screen at full CPU for minutes. `sample` shows a loader thread stuck in `sgg::GameDataManager::ReadTextData` → `TextData::Read` → `sgg::HashGuid::StringIntern`. The engine interns every text-data string into a fixed 12 MB buffer with a 262,144-slot linear-probe hash table. When the table is full, the probe loop never ends. Hell2Modding raises both limits 8× (`extend_sgg_sBufferLen_max_size` and the `hook_sgg_HashGuid_StringIntern` detour in `../Hell2Modding/src/main.cpp`). That isn't possible from Lua. The mod adds 572 Text files (44 per language, every language) and grows 30 vanilla ones (8 MB → 43 MB of text in all; 1 MB of it English).

**Text bisection (2026-11-28).** `stage7.sh apply` now filters text placements: `STAGE7_TEXT_LANGS` (default `en`) and `STAGE7_TEXT_EXCLUDE` (a grep -E regex). Each test: apply, launch, then pass if `Launch took` is logged within 10 s of the game starting.

| Mod text installed | Result |
| --- | --- |
| All languages | hang in `ReadTextData` |
| English only (30 files, ~2 MB) | hang |
| None | OK, launch 5.2 s, main menu |
| Only the mod's edits to vanilla `HelpText`/`ShellText` | OK |
| + `Z_TraitText`, `Z_ScreenText`, `Z_MiscText`, `Z_Subtitles` (231 new ids) | OK, 5.1 s |
| + `Z_HelpText.en.Mods…` (399 more new ids) | hang |
| + both added HelpText files | hang |
| + those, `Z_CodexText` and all UI text, no dialogue | hang |

Vanilla English has ~38,000 text ids. The mod's other data (animations, units, obstacles…) uses up almost all the room left in the engine's string-intern table, so only a few hundred new text entries fit. Trimming text can't make the mod's text work. That needs the limit raised, which means patching the game binary (as Hell2Modding does). The default apply installs the largest set that fits (the OK row above, 5.1 s), so the mod's dialogue, codex and most item/boon text show missing-text placeholders.

**Play-test 1 (00:09, user).** Main menu OK. Loaded the profile: the mod loaded again (fine), `World::Begin -> Hub_PreRun`, then a black screen. `sample`: two loader threads spinning in `StringIntern`, one from `MapData::LoadMapData` → `SGD_Deserialize` (the Crossroads map) and one from `GameAssetManager::Read2DTextureWithName` (its textures). The mod's data fills the intern table, so loading any map overflows it, even a vanilla one. Trimming text only gets as far as the main menu. Next step: raise the engine's string-intern limits in the Mac binary (see the Hell2Modding notes above).
