# Zagreus' Journey → Mac: spike log

Goal: find out whether Zagreus' Journey (`../Hades-II-HadesBiomes`) can run on native Mac Hades II without Hell2Modding.

## Background (2026-11-27)

- PC mods load through Hell2Modding, a Windows DLL injected into the game. It gives Lua a `rom.*` API. There is no Mac build.
- Zagreus' Journey needs Hell2Modding, ModUtil, ENVY, Chalk, ReLoad and SJSON, plus three other mods.
- What it uses that needs native code:
  - `sjson.hook` (49 uses): edits game data files as they load. Mac plan: apply the edits offline, write the files to disk.
  - `rom.data.register_sjson_file` / `register_plugin_file`: adds new files to the engine's view. Mac plan: copy into `Content/` (works only if the engine scans folders).
  - `rom.data.load_package_overrides_set`: loads the mod's `.pkg` files with a biome. Mac plan: a `MapGroups.sjson` entry, or vanilla `LoadPackages({ Names = ... })`.
  - `rom.audio.load_bank`, `rom.tethers.add`, `rom.data.get_hash_guid_from_string`: no plan yet.
  - ImGui config: replace with a config file.
- The mod's first-time setup copies Hades 1 assets from inside the game during the loading bar. On Mac, do it offline in Python instead.
- Hades 1 Mac content: `Game.macOS.app/Contents/Resources/Content`. Same layout as Windows. All required source files are present (checked by `check_h1.py`).
- The `.pkg` format looks the same on both platforms. Even Mac Hades II packages contain `Temp\Win\Atlases` paths.
- Name clashes: Hades II has its own Tartarus (4th underworld region, `I_*` maps, `BiomeI.pkg`). Hades 1 Tartarus is region 1 (`A_*` maps). 164 of the 201 `Tilesets\Tartarus\*` texture names in the mod package also exist in Hades II. The mod renames packages (`...ModsNikkelMHadesBiomes`) and uses free map prefixes (Asphodel → `X_`, because Hades II uses `B_`).

Hades II map prefixes: F Erebus, G Oceanus, H Fields of Mourning, I Tartarus, N Ephyra, O Thessaly, P Olympus, Q Summit.

## Safety

- Save backup: `../save-backups/hades2-20261127-213540` (saves folder plus Steam userdata 1145350). To restore: quit the game, then copy `Hades II/` back into `~/Library/Application Support/Supergiant Games/`.
- `hades2-mac-mods/vanilla-backup` matches the current game build (buildid 25481925).
- Game state before the spike: `damage_meter` patch applied through `hades2-mac-mods`.

## Stage 1: new package + new sjson file

Question: with vanilla Lua only, can the engine (a) load a new `.pkg` and (b) pick up a new `.sjson` file in `Game/Obstacles/`?

`./stage1.sh apply` makes these changes:
- Copies `TartarusModsNikkelMHadesBiomes.pkg` and `.pkg_manifest` into `Content/Packages/{1080p,720p}/`.
- Adds `Content/Game/Obstacles/ZZMacPortSpike.sjson`, defining two obstacles:
  - `MacPortSpikeControlStatue` uses `Tartarus_Statue_HadesWall_01`, a texture already in Hades II's `BiomeHub.pkg`. It tests (b) only.
  - `MacPortSpikeFuryStatue` uses `Tartarus_Statue_Fury_02`, a texture found only in the mod package. It tests (a) and (b).
- Appends `stage1/spike.lua` to `Content/Scripts/RoomLogic.lua`. On loading the Crossroads (`Hub_Main`) or Training Grounds (`Hub_PreRun`), it waits 2 seconds, calls `LoadPackages`, and spawns the control statue 400 units left of Melinoë and the Fury statue 400 units right.

`./stage1.sh revert` undoes all of this. It removes the added files and restores `RoomLogic.lua` from the copy saved at apply time. `./stage1.sh log` filters the game log for relevant lines.

How to read the result:

| Left statue | Right statue | Meaning |
|---|---|---|
| visible | visible | New sjson is picked up and the new package loads. |
| visible | missing/blank | New sjson works; package loading failed (check the log for `TartarusModsNikkelMHadesBiomes`). |
| missing | missing | New sjson file was not picked up, or a script error occurred. |

### Result: run 1 (2026-11-27 21:43)

- Log: `Loading package: TartarusModsNikkelMHadesBiomes.pkg` → `Package Loaded: TartarusModsNikkelMHadesBiomes 313Mb in 0.14s` on entering `Hub_PreRun`. It stayed loaded into `Hub_Main` and unloaded at 21:45.
- No errors about the new sjson file, the obstacle names, or textures. (Missing `LaunchScreen.sjson`, `InGameUI.sjson`, `*Familiar.pkg_manifest` etc. also appear in vanilla runs.)
- In-game: large, dark, translucent angular shapes covered much of the Crossroads and Training Grounds. These are most likely the two statues: Hades 1 wall statues at full size, spawned at Melinoë's feet and probably faded by the game's occlusion fade. It's not clear which shape is which.
- Conclusion so far: (a) a new `.pkg` loads through vanilla `LoadPackages` with no native hook, and (b) a new file in `Game/Obstacles/` is picked up by the engine. Visual confirmation of the mod-only texture is still pending.

### Run 2 (stage 1b)

`spike.lua` now scales both statues to 25% and places them 500 units left/right and 400 up from Melinoë, so they don't overlap her.

Result (21:46):
- Left: a huge dark shield with a crowned, stern face, which is `Tartarus_Statue_HadesWall_01` (control). It renders, so the new sjson file works.
- Right: a stone statue of a robed woman with a crouched figure at her feet. Unclear: the vanilla `Hub_Main.thing_bin` has a `CrossroadsStoneStatue01`, so it may be part of the map.
- Side finding: `Hub_Main.thing_bin` already places three `TartarusStatueHadesWall01`, so Hades II's Crossroads uses that Tartarus texture itself.
- `DebugPrint` does not write to `Hades II.log` (no `MacPortSpike` lines).

### Run 3 (stage 1c)

Adds a second Fury statue at (+1100, +200). Two identical woman statues means the mod-only texture renders. One woman statue in the same place as before means she's the vanilla `CrossroadsStoneStatue01` and the Fury isn't rendering.

Also adds log feedback:
- Release builds stub `DebugPrint`. The binary contains `function DebugPrint() return end` next to `ScriptManager.cpp`, and launches pass `/VerboseScriptLogging=false`.
- Channel A: Steam launch options get `/VerboseScriptLogging=true /CheckNonExistingTextures=true`.
- Channel B (fallback): `MacPortSpikeLog(msg)` calls `LoadPackages` on a package that doesn't exist, `MacPortSpikeLog_<msg>`. The engine logs the failed file open, which carries the message.

Result (21:51):
- Both flags reached the engine. They're logged after the default `=false` values.
- Channel A failed: no `MacPortSpike: ` text from `DebugPrint`, even with `/VerboseScriptLogging=true`. `/CheckNonExistingTextures=true` logged nothing about our textures.
- **Channel B works**:
  `Loading package: MacPortSpikeLog_map_Hub_Main.pkg` and
  `Loading package: MacPortSpikeLog_spawned_control_2000037_fury_2000038_fury2_2000039.pkg`.
  All three obstacles spawned with valid object IDs.
- In-game: the woman statue moved (now beside Melinoë's spawn point, center-right), and a second dark figure showed at the bottom-right edge. The vanilla `CrossroadsStoneStatue01` can't move, so the woman statue is our `MacPortSpikeFuryStatue`. **The Hades 1 texture in the mod package renders correctly.** (`SetScale(0.25)` had no visible effect; not investigated.)
- Reverted after the run. The game is back to `damage_meter` only.

## Stage 1 conclusions

1. Copying a mod `.pkg` into `Content/Packages/` and calling vanilla `LoadPackages` loads it. Replaces `rom.data.load_package_overrides_set` for at least this case.
2. A new `.sjson` file in `Content/Game/Obstacles/` is picked up at startup. Replaces `rom.data.register_sjson_file` for at least this folder.
3. Hades 1 textures from the mod's prebuilt package render on Mac.
4. Feedback loop: use `MacPortSpikeLog(msg)` (in `stage1/spike.lua`) and grep the log. `DebugPrint` does not reach the log in release builds, even with `/VerboseScriptLogging=true`.

## Stage 2: walk into a Hades 1 room (`A_Combat01`)

Question: can vanilla Hades II on Mac load and render a whole Hades 1 room (map, scenery, textures) and let Melinoë walk in it?

Prep findings:
- `tools/analyze_map.py A_Combat01` sorts every name in the mod's prebuilt `.thing_bin`. **All of its obstacles are already defined in Hades II** (`Tartarus`, `FX`, `Light`, `Atmosphere`, `1_DevObstacles`, `Graybox`, `AmbienceGenerators`, `Gameplay`). None are Hades 1-only. Exceptions: `SpikeTrap` (a unit; Hades II defines it in `Units/Enemies.sjson`) and the mod's own `ModsNikkelMHadesBiomesTartarusBatCluster` (left undefined for now).
- The mod merges Hades 1 obstacles into Hades II's and skips names Hades II already has, so Hades II's definitions win. The textures with those names come from whichever package is loaded. For `A_*` maps, that's the mod's Hades 1 package.
- The Hades 1 `.map_text` has the same structure as Hades II's (Hades II adds only `ShadowPlaneDepth`).
- The map has the usual `_PlayerUnit` / `HeroStart` / `HeroExit` markers.
- When a map loads, `RoomLogic.lua`'s `OnAnyLoad` checks `RoomData[map]` (run room) and then `HubRoomData[map]` (Crossroads-style room, via `DeathAreaRoomTransition`). Stage 2 registers `A_Combat01` as a minimal hub room. That gives walking around with no encounter or reward logic.

`./stage2.sh apply` (refuses if the game is running or Stage 1 is applied):
- Backs up saves to `../save-backups/hades2-<ts>-pre-stage2/`.
- Copies 5 mod packages (Tartarus, FxOriginal, FxModded, RoomManager, DevOriginal) at 1080p and 720p into `Content/Packages/`.
- Copies `A_Combat01.thing_bin` (from the mod) into `Content/Maps/bin/`, and `A_Combat01.map_text` (from Hades 1) into `Content/Maps/`.
- Adds a `TartarusModsNikkelMHadesBiomes` → `A_*` group at the top of `Content/Game/MapGroups.sjson` (`tools/add_map_group.py`, text insert).
- Appends `stage2/spike.lua` to `Content/Scripts/RoomLogic.lua`. It defines `HubRoomData.A_Combat01`. The first time `Hub_PreRun` loads, it waits 3s, loads the 4 extra packages, and calls `LoadMap({ Name = "A_Combat01" })`. In `A_Combat01`, it logs hero/object counts after 3s.
- Every added file is listed in `stage2/state/added-files.txt`, and the modified files' originals are in `stage2/state/orig/`. `./stage2.sh revert` restores both.

Exiting: there's no door back. Quit with Cmd+Q. If the profile later misbehaves after revert, restore the pre-stage2 save backup.

### Result: run 1 (2026-11-27 21:58, Profile3)

- **The room renders**: Hades 1 Tartarus art (Medusa-head fence statues, green skull altar, tiles), lit and complete.
- MapGroups worked: entering `A_Combat01` auto-loaded `TartarusModsNikkelMHadesBiomes`.
- The 4 extra packages loaded from Lua in `Hub_PreRun` were **unloaded on the map change**. Lua-loaded packages don't persist across `LoadMap`, which is what the mod's native override set solves.
- `Could not find thing ... 'ModsNikkelMHadesBiomesTartarusBatCluster'` (x2): expected, mod-only obstacle not defined yet.
- **Script error** `RoomPresentation.lua:359: attempt to index field 'Encounter' (a nil value)`. With no `EntranceFunctionName`, the hub transition ran the run-room `StartRoomPresentation`, which needs an encounter. The error aborted the transition before input was unblocked (one dash, then frozen). It also aborted the rest of the `OnAnyLoad` handlers, so the spike's in-room log line never ran.
- Saves: the only full save was the vanilla one on entering `Hub_PreRun` (21:58:33), before the spike ran. A 9-byte write to `Profile3.v.sav` followed at 21:58:38.

### Run 2

- `HubRoomData.A_Combat01.EntranceFunctionName = "EnterHubRoomPresentation"` (what `Hub_Main`/`Hub_PreRun` use; no encounter needed).
- Removed the Lua `LoadPackages` of the extras. Instead, one MapGroup per package, all `A_*` (5 groups). Question: can a map belong to several groups?

Result (22:01):
- **Melinoë can move, dash and attack.** The in-room log ran: `in_A_Combat01_heroes_1_heroId_40000_bricks22a_161_candles01b_25`.
- **Room was dark**: only `ModsNikkelMHadesBiomesDevOriginal` loaded, the first `A_*` group in the file. **A map gets only its first matching MapGroup.** Without the Tartarus package, floor/wall/statue art was missing; lights, candle flames and glows still drew.

### Run 3

- Back to a single MapGroup: Tartarus for `A_*`.
- Extras go in `HubRoomData.A_Combat01.LoadPackages`, which `DeathAreaRoomTransition` loads after the map (vanilla pattern: `Hub_Main` uses it for `Moros`).

Result (22:03): **success.**
- The room is fully lit with Hades 1 art, and Melinoë can move, dash and attack.
- Log: `TartarusModsNikkelMHadesBiomes` loaded with the map (MapGroup), then the four extras loaded via `LoadPackages`. No script errors. All five unloaded on quit.
- The extras are visible: the floor centerpiece is now the decorated spike-trap plate (it was a black square in run 1), and the candles have smoke wisps.
- No save writes after entering `A_Combat01`. Reverted afterwards.

## Stage 2 conclusions

1. A Hades 1 room from the mod's prebuilt `.thing_bin`, plus the Hades 1 `.map_text`, loads and renders in vanilla Mac Hades II.
2. `A_Combat01`'s obstacles are all already defined by Hades II. Other rooms may need Hades 1-only obstacles added as new sjson files (Stage 1 showed new files are picked up). Check each with `tools/analyze_map.py`.
3. Package loading without the native override set: one MapGroup per map pattern (**first match wins**), plus the room's `LoadPackages` field for extras, loaded right after the map. Extras that must exist before map load could be a problem; none seen in this room.
4. Hub-style rooms need `EntranceFunctionName = "EnterHubRoomPresentation"`. Real run rooms will instead need `RoomData` with an encounter, which is what the mod's converted Hades 1 room data provides.
5. Still to solve: mod-only obstacles (`ModsNikkelMHadesBiomesTartarusBatCluster`), getting into a room as part of a run (RoomData, encounters, enemies, exits/doors), audio banks, the Lua mod loader + ModUtil/ENVY shim, and doing the mod's install steps offline.

## Stage 3: a run room with enemies and an exit door (`A_Combat01`)

Question: can a Hades 1 room work as a real run room in vanilla Mac Hades II, with an encounter, enemies, room clear, an unlocking exit door, and a transition into a vanilla room?

Prep findings (vanilla Hades II Lua):
- `UseEscapeDoor` (leaving the Training Grounds) calls `StartOver(args)`, which passes `args.StartingRoomName` to `StartNewRun` as `RoomName`. Wrapping `StartOver` is enough to start a run in any `RoomData` room.
- `SetupRunData` runs again at every `StartNewRun`. It resolves `InheritFrom` for all `RoomData`/`EncounterData` and sets `RoomSetName` for everything in `RoomSetData`. So a room added at the tail of `RoomLogic.lua` can inherit from `BaseF_Combat`.
- Hades II already defines `TartarusDoor03b` (the Hades 1 Tartarus door in the map) as an `ExitDoor`. Its `SetupEvents` add it to the `ExitDoors` group, which `StartRoom` and `DoUnlockRoomExits` use. No door work needed.
- Run rooms have no room-level `LoadPackages`. Encounters do: `StartRoom` → `LoadSpawnPackages(encounter)` loads `encounterData.LoadPackages` right after the map, the same timing as stage 2's hub `LoadPackages`.
- `ChooseNextRoomData` takes `LinkedRoom` as-is, with no eligibility check.
- `ModsNikkelMHadesBiomesTartarusBatCluster` inherits Hades II's `TartarusBatCluster` (invisible FX). The mod also swaps its graphic to a mod-defined animation; not needed here.

`./stage3.sh apply` (refuses if the game is running or stage 1/2 is applied):
- Same files as stage 2: 5 mod packages, `A_Combat01.thing_bin` + `.map_text`, and the `A_*` → Tartarus MapGroup.
- Adds `Content/Game/Obstacles/ZZMacPortSpikeStage3.sjson`, which defines `ModsNikkelMHadesBiomesTartarusBatCluster`.
- Appends `stage3/spike.lua` to `Content/Scripts/RoomLogic.lua`:
  - `EncounterData.MacPortSpikeTartarusEncounter`: inherits `GeneratedF` (Erebus enemies), and `LoadPackages` loads the 4 extra mod packages.
  - `RoomSetData.F.A_Combat01`: inherits `BaseF_Combat`, uses that encounter, `LinkedRoom = "F_Combat01"`. It is not added to `RoomSets.F`, so vanilla runs never pick it.
  - Wraps `StartOver`: runs without a bounty or explicit starting room start in `A_Combat01`.
  - Logs encounter/reward on load, enemy and door counts after 4s, and the room entered after leaving.
- `./stage3.sh revert` undoes everything, like stage 2.

Save risk: `StartOver` writes a run checkpoint pointing at `A_Combat01`. Don't revert while that run is in progress. Either finish the test by going through the door into `F_Combat01` (the checkpoint then points at a vanilla room) or dying, or restore the pre-stage3 save backup after reverting.

Applied 2026-11-27 22:12. Save backup: `../save-backups/hades2-20261127-221213-pre-stage3`.

Test: load the test profile, walk out of the Training Grounds into a run, clear the room, pick up the reward, take the door.

### Result: run 1 (2026-11-27 22:13)

- **The run room works end to end.** Leaving the Training Grounds went through the `StartOver` wrapper into `A_Combat01`. The log shows `encounter=MacPortSpikeTartarusEncounter reward=Boon set=F`, then after 4s `enemies=3 doors=1 exitGroup=1`.
- Erebus enemies spawned at the map's spawn points, fought and did damage. Melinoë cleared the room, took the Zeus boon, and the door unlocked (Zeus icon on the door, `Proceed` prompt).
- The door led to `F_Combat01` (`World::Begin() A_Combat01 -> F_Combat01`). All five mod packages unloaded and `BiomeF` loaded.
- No script errors and no `Could not find thing` for the bat cluster.
- **Enemies drew as black silhouettes.** Erebus enemy art is in `BiomeF.pkg`, which loads only through the `F_*` MapGroup. `A_Combat01` gets the Tartarus group, and `LoadSpawnPackages` didn't load `BiomeF`.
- `ZeusUpgrade.pkg` not found: also happens in vanilla (no such package; harmless).

### Run 2

- Adds `BiomeF` to `MacPortSpikeTartarusEncounter.LoadPackages`. Expect fully drawn Erebus enemies.
- Applied 2026-11-27 22:15. Save backup: `../save-backups/hades2-20261127-221535-pre-stage3`.
