# Engine facts

**Hell2Modding's engine hooks** (`../Hell2Modding` `a800697`, each checked against the Mac binary on 2026-11-29):
- **Ported to enginepatch:** the string-intern table; FMOD `getEvent` (we match the `event:` prefix, Hell2Modding uses `strstr`); `LoadPackage` override lists; `Obstacle::IsObscuring` returns false for an obstacle with no animation (`pAnim`, 0x110; Hell2Modding leaves the argument's own `pAnim` unchecked too); the thread frame allocator size (the Mac constructor ignores its argument and loads 200 KB twice, for the allocation and the capacity; both become 20 MB); tethers (below).
- **Covered another way:** sjson and plugin file overlays (`fsGetFilesWithExtension`, `fsAppendPathComponent`, `PlatformFile_CreateStream`, `BinkOpen`), by files placed in `Content`. Hell2Modding redirects plugin files by file name for `.pkg`, `.pkg_manifest`, `.gpk`, `.map_text`, `.thing_bin`, `.fsb`, `.bik` and `.bik_atlas`; placing them covers a superset. Memory pools, by engine options.
- **Ported differently:** `bink_rendering` and `sprite_outline` (see "Rendering" below).
- **Ported:** `sStringsBuffer`/`sTempStringsBuffer` (see "Text" below).
- **Won't do:** zh-TW line-break and line-spacing hooks ([Status](status.md)).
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
- **Save files** (`tools/save_info.py` reads them; checked 2026-12-06):
  - Layout: `SGB1`, a u32 Adler-32 of bytes 8 onwards, u32 version (`0x10012`), u64 Unix save time, the location text key, u64 run count, three unknown u32s, two zero bytes, a list of strings for the profile screen (vows, weapon, keepsake, boons, then `DevSaveName=Run 451, Depth 36, Y_Boss01, BossTheseusAndMinotaur (…)`), previous and next map names, a u32 length, then one LZ4 block. The block decompresses to the Lua state in luabins (`-` nil, `0`/`1` bools, `N` double, `S` string, `T` table), the same format Hades 1 uses: `GameState`, `CurrentRun`, `MapState`, `CodexStatus`, `AudioState` and more.
  - `ProfileN_Temp.sav` is the room checkpoint: `RoomLogic.lua:4411` writes it at every door unless the room has `SkipSave`. It holds the whole profile, not only the run, so loading an old one rolls back everything since. The state never names the slot, so a checkpoint works in another slot under that slot's file name.
  - `ProfileN.v.sav` (9 bytes, `SGB1` + `12000000` + one byte) holds what `ValidateCheckpoint` set: `01` valid. `InvalidateCheckpoint()` (`RunLogic.lua:2698`, called on death and about ten other places) clears it, which is what stops quit-and-relaunch retries.
  - Which file a profile loads: the newer of `ProfileN.sav` and `ProfileN_Temp.sav` ([Pitfalls](pitfalls.md), "A checkpoint resumes only if it's newer than the main save"). A checkpoint copied into another slot resumed there (2026-12-06).
  - Fear ranks are `GameState.ShrineUpgrades` (fixed while a run is on); `GameState.SpentShrinePointsCache` is the total.
  - The engine's `LoadCheckpoint({})` script action is in the release build (`sgg::ScriptAction::LoadCheckpoint`); only `Debug.lua`'s Ctrl+Shift+L calls it. Whether it works mid-room is untested.
