# History: how we got here (2026-11-27 to 29)

A condensed log of the spike, stage by stage. The full play-by-play is in git history (README.md before commit "Compact docs"). Launch logs are in `enginepatch/logs/` (not committed).

**Names today:** stage 7's script is `install.sh` (its build and state live in `install/`); MacShim is the **modloader** and stage 8's probe is **enginepatch** (renamed 11-28). The stage 1–6 scripts and their helpers were deleted on 11-28; they're in git history before commit "Remove stages 1–6".

## Stages 1–4: file drops and hand-ported Lua (11-27)

Vanilla Lua and file drops only, no loader.
1. **Stage 1.** A new `.pkg` loads through `LoadPackages`, and a new sjson file in `Game/Obstacles` is picked up. `MacPortSpikeLog` logging was born here.
2. **Stage 2.** Hades 1's `A_Combat01` loads as a hub room (the mod's `.thing_bin`, Hades 1's `.map_text`, a MapGroup). Found: the first MapGroup match wins; hub rooms need `EnterHubRoomPresentation`.
3. **Stage 3.** `A_Combat01` as a run room, with an Erebus encounter, a Zeus boon and an exit door into vanilla `F_Combat01`. Enemies drew black until `BiomeF` was loaded.
4. **Stage 4.** A hand-ported Wretched Thug spawns, attacks and dies. The glitches (lingering body, no spawn-in) came from mod code we'd skipped. A resumed checkpoint kept a broken encounter, which led to the checkpoint rule.

**Conclusion:** hand-porting doesn't scale, so run the real mod.

## Stage 5: probe the game's Lua (11-27)

The game's Lua is plain 5.2 with the full `debug` library, `load`, `loadfile` and `string.dump`. It has no `io`, `os`, `require` or `package`. ENVY can run as-is, but the rest of Hell2Modding (`rom.*`, file reads, sjson hooks, Lovely patches) has to be supplied in Lua or done offline.

## Stage 6: MacShim loads the dependencies in-game (11-27)

MacShim ran ENVY, SJSON, Chalk, ReLoad, DemonDaemon, ModUtil and a test plugin in-game. A `modutil.mod.Path.Wrap` on `StartOver` redirected a run. Found: `loadfile` takes absolute paths, and the scripts rerun when a profile loads.

## Stage 7: Zagreus' Journey through MacShim (11-27/28)

- **Dependencies.** The latest Thunderstore versions are used, because the mod's listed minimum versions conflict (SharedKeepsakePort 1.5.0 needs GodsAPI 2.1+). They're kept in `../thunderstore-deps/`.
- **Load test 1.** All 14 plugins loaded, then the mod ran out of Lua memory: in-game LuLPeg decoding sjson peaked at ~250 MB. Fixed with the offline decode cache.
- **Load test 2.** The Lua side ran without errors: "Mod loaded successfully!"
- **User launch.** It hung on the title screen at full CPU in `ReadTextData` → `StringIntern`. That's the string-intern limit.
- **Text bisection.** With no mod text, it launched. With only the trait, screen, misc and subtitle text, it launched. Adding the help text, codex or dialogue hung it.
- **Play-test 1.** With the text trimmed, the menu worked, but the profile load hung in `StringIntern` from the map and texture loaders. Trimming text isn't enough; the table itself has to grow.
- **"Corrupted Save Data".** The mod's `OnAnyLoad` read a cache file the offline pass hadn't seen. The engine reports *any* Lua error during a load as corrupted save data. Fixed by serving the mod's whole `cache/` folder.

## Stage 8: the injected dylib, memory pools and audio (11-28)

- **Binary analysis.** Only `StringIntern`, `Lookup` and the `App` constructor touch the intern tables. Everything else reads strings through the `gStringBuffer` pointer. So replacing two functions and redirecting one pointer is the whole change. (Windows needs mid-function hooks for this; Mac doesn't.)
- **Tests 1–5.**
  - Vanilla fills 233,925 of 262,144 slots (89%).
  - With all English mod text, observe mode hangs at exactly 262,144.
  - Replace mode launches with 275,152 strings, and Profile3 loads into the Crossroads with the mod's "installation successful" screen.
- **Play-test 2.** A full Tartarus run works. On death, the Hub load failed with Lua "not enough memory" (the engine's 150 MB Lua pool). Fixed with `/LuaMemoryPoolSize=0`.
- **Audio.**
  - God voices were silent: the engine only loads voice banks named in `Audio.sjson` Actors. Fixed by adding actors (`tools/add_voice_actors.py`).
  - Music banks were dropped (`rom.audio.load_bank`). They're now loaded through `LoadPackages`, which also loads a same-named bank.
- **FMOD crash and freeze.**
  - An intermittent segfault on an FMOD thread, then a 10-minute freeze with 1,147 `FMOD error 38 - Not enough memory`. The fixed 115 + 500 MB FMOD pool was exhausted.
  - A bisect with `MPS_SKIP_BANKS` didn't reproduce the crash, because the pool ran out at a slightly different point each run.
  - Fixed with `/AudioMemoryPoolSize=0 /AudioMemoryPoolVoiceSize=0`, as Hell2Modding does: 0 FMOD errors since.
- **Play-test 4.** No freezes; voices play, but there's no music. The mod names tracks by FMOD GUID, and the engine asks FMOD for `event:{guid}`, which fails silently. Fixed with a dyld interpose of `getEvent` that strips `event:`, as Hell2Modding does.
- **Clean-room check (14:52).** The documented steps from scratch: `revert` (0.4 s); `build` (3 min 27 s, check pass valid, Lua peak 183 MB); `apply` with full English text by default (0.8 s); `./play.sh` reached the menu in 5.7 s with 275,209 strings and all three pools at 0.
- **Play-test 5.** Tartarus music, the shop theme and the Megaera boss music play. The fight is smooth, and death → Crossroads works.

## Launcher (11-28)

- **A SwiftUI launcher** (`launcher/`), modelled on `../hades2-mac-mods/launcher`. It runs `play.sh`, `install.sh` (then `stage7.sh`) and `probe_launch.sh`, and backs up saves before each Play.
- **Mod settings and start region** come from a launcher-written Lua file outside `Content`, which MacShim reads. Settings apply at launch.
- **The start region** copies the mod's debug region trials: `StartingBiome` plus `RunOverrides`.
- **Status:** unit-tested offline (`tools/test_launcher_settings.lua`), not yet in the game.
- **Play-test 6: the X_Intro crash.** After Megaera, the route map played, then the game aborted on Asphodel's first frame:
  - The crash report shows `__stack_chk_fail` in `sgg::Obstacle::UpdateSortScore`, a 64-entry attached-obstacle list on the stack with no bounds check.
  - The probe now raises that function's frame from 816 to 4080 bytes (880 entries).
  - Added `tools/crash_report.py`.
- **Play-test 7: Asphodel and Elysium.** The X_Intro fix held. Two findings:
  - **Effects looked wrong** (projectiles with glow but no core, off-colour ash). `ModsNikkelMHadesBiomesFxOriginal` had never loaded in any region:
    - MacShim's after-load override emulation never fired;
    - its map list missed groups written `Map=` (Asphodel, Elysium, Styx, Erebus challenges).
    - Replaced by a native `LoadPackage` hook in the probe, as in Hell2Modding; the lists come from `package_overrides.tsv`.
  - **A crash after Asterius:** SIGSEGV in `Obstacle::IsObscuring` reading `pAnim` (0x110) of an obstacle with no animation. Ported Hell2Modding's guard; my first review of that hook missed this path.
- **Play-test 8: the first full clear.** Profile4 resumed at Asterius (checkpoint flag restored) and cleared the run: Theseus and Asterius, Styx, Hades, the surface ending.
  - No crashes and no Lua errors.
  - Package overrides applied in Elysium, Styx and the Surface.
  - Only missing voice lines (FMOD error 74).
- **After the clear:**
  - The install success screen reopened on every return to the hub. Lua restarts there, and the mod's "shown" flag lives in a cache file MacShim can't write. The build now marks it shown.
  - Odysseus and Melinoë's new dialogue is silent: the mod wrote those lines, so no recordings exist.
- **Faster builds.** Profiling put about 96% of the 183 s install pass in LuLPeg. Two changes:
  - The offline install and runtime passes now use C LPeg 1.0.2 (14 s). Their output has the same content as with LuLPeg. Only list order differs, and it also differed between two LuLPeg builds.
  - The install pass's output is cached by an input fingerprint, so a rebuild with unchanged inputs takes about 10 s.
  - Full build: 3.5 min → 41 s.
- **Renamed** for clarity: MacShim → **modloader** (`modloader/`, installed as `Content/Scripts/Modloader`, globals `Modloader*`, log prefix `ModloaderLog_`). The probe → **enginepatch** (`enginepatch/`, `enginepatch.dylib`, env `ENGINEPATCH_*`). `tools/probe_launch.sh` → `tools/launch.sh`. Entries above keep the old names.
- **Fresh-Mac setup** added to the README: tools, Lua 5.2.4, the mod at `a32dda82` (shallow), LuLPeg, the 13 Thunderstore packages by URL, and native LPeg. The dependency loop was run and produced folders identical to the ones in use, and the mod's pinned commit fetches.
- **Setup scripts.** `deps.sh` pins every input; `install.sh` reads its plugin list from there.
  - `tools/fetch_deps.sh` downloads the Thunderstore packages, checksum-verified. Into an empty folder it produced folders identical to the ones in use, and it refused a wrong checksum.
  - `tools/check.sh` checks the whole setup. `install.sh build` runs it first.

## Audit of "never happens" claims (11-29)

- **Ported keepsakes showed raw Ids** (e.g. `zannc-SharedKeepsakePort-PerfectClearDamageBonusKeepsake`, "Asset has no description", `Signoffzannc-…`) and blank icons. Seen for Thanatos and Achilles.
  - Cause: the build skipped sjson hooks with relative paths. The reasoning had two steps. Step 1 was checked: `rom.path.combine` with an uncalled `rom.paths.Content` gives a relative path. Step 2 was never checked: "so it never matches on Windows". Hell2Modding's `check_path` is a substring match, so they fire there.
  - What it lost: `TraitText.en` (keepsake text), `GUI_Boons_VFX` (icons), `HelpText.en` (SharedKeepsakePort's combat popups), and the OST mod's `HelpText` in every language.
  - Same pattern as the `IsObscuring` crash: an unverified "isn't needed".
- **Fix:** the build now applies hooks with Hell2Modding's substring match, in registration order.
- **Build checks added** (README Pitfalls, "Build checks"): every skip needs a stated reason in `tools/build_allowlist.lua`; a hook that matches no file fails; keepsake text and icons are checked in the installed files.
- **Audit results.** Three read-only reviews of the engine hooks, the modloader's `rom.*` functions and the build, each claim checked against Hell2Modding's source and the Mac binary. New gaps: Bink flash/outline shaders, 2D outlines, the thread frame allocator, `sStringsBuffer` (README Next steps). Settled items are in README Engine facts. Fixed now: `os.clock` rises, so a FirstTimeSetup busy-wait can end.
- **Logging fixes.** `print` is now replaced for the whole Lua state, as in Hell2Modding (ENVY's `import_as_fallback` had sent Zagreus' Journey's errors to the game's no-op print). Vfs misses, `rom.path.exists` false, and reads of files the build didn't record are now skips, logged in game and checked in the build.
  - First build with it: 1,670 "unrecorded" hits were the mod's required-file check, which opens and closes each file (`FileHandling.lua:96`). Logging moved from open to read.
- **Debug tools** (README, Debug switches): `debug.lua` next to the launcher settings outlines and flashes every unit, or explains why a Cauldron item is hidden; `ZJ_PROBE` inspects the loaded game data offline.
- **Bink flashes confirmed missing** with the debug switches, in Styx. The urns (sprites) and the raven (Hades II) flash, but Cerberus (Bink-animated) neither flashes nor outlines. This matches the audit's `bink_rendering` finding: Hades 1 enemies lose the pre-attack and hit flashes.
- **Sound banks stay loaded:** the banks loaded through `rom.audio.load_bank` were never unloaded across ~40 map loads, so the audit's bank-lifetime concern is settled.

## Flashes and outlines (11-29)

- **Bink flashes.** `DoDraw` sends anything with a movie through its Bink case (YUVA), whatever its `mShader`. The Mac build ships YRB flasher effects that take the Bink planes; enginepatch swaps them in from a `CmdRecord_CalculateCamera` hook that only acts when called from the Bink case. Checked with `ENGINEPATCH_BINK_TEST=flash:ff000080`: the menu's Bink background tinted half red, with its alpha intact.
- **Bink outlines.** Windows remaps the R8 planes' alpha; the Mac build instead ships an `OutlineBink` shader (reads red) with no effect slot. The first attempt only remapped names in `getShaderEffectFromName` and crashed the launch: the loader goes slot by slot, reading each slot's file by name, so `OutlineBink` was never read and the slot stayed empty. Now the slot's entry in the name table points at `OutlineBink`. Checked with `ENGINEPATCH_BINK_TEST=outline`: the menu movie's edges drew as outlines.
- **2D outlines.** Mac `AddOutline` only sets the colour that 3D models draw, so the Bink fix alone would never be reached: Hades 1's elite enemies (yellow outline) had none. Ported `sprite_outline`: requests are queued for non-3D things; removal marks them expired for `World::Update`. The originals' `Ids` loop rereads `Ids[1]` forever, a vanilla bug the game never hits.
- **Status:** Profile3 loads into the Crossroads with both hooks; a fight hasn't been seen yet (README Next steps 1).
- **Thread frame allocator.** Hell2Modding patches two `0x32000` constants. On Mac they're the two mov/movk pairs in `ThreadBumpAllocator`'s constructor (the size it allocates and the capacity it checks); the constructor ignores its size argument. Both now load 20 MB. No overflow had been logged before.
- **Tethers.** Hell2Modding's `tethers.cpp` is engine physics (hooks on `PhysicsSystem::UpdateThing`/`OfInterest`, `Unit::ApplyShift`, `World::Reset`), so it went into enginepatch rather than Lua. The Lua API reaches the game through a global table registered after `luaL_openlibs`. Differences: `Thing::ShiftLocation` is inlined on Mac (`SetLocation(mLocation + delta)` instead), and `OfInterest` is copied rather than trampolined (its 4th instruction is a branch). Psychic Leash (Aspect of Circe) was considered: it's a laser projectile between two units and doesn't hold positions, so it can't stand in.
- **Starting in one room.** Vanilla `StartNewRun` takes `args.RoomName` (it creates that room instead of choosing a first room). The modloader's `startRoom` debug switch sets it on Crossroads-door runs, so a boss fight can be tested without a run.
- **Tethers play-tested.** With `startRoom = "X_Boss01"` and `heroHealth`/`heroMana = 1000`, the Bone Hydra fight ran with its neck chains attached (10 `tethers.add` calls, chain links only). The same fight logged the first Bink draw with `mShader 5`, so the flash path runs in play.
- **`startRoom` and the modded-run flag.** The first version passed `args.RoomName`, which skips `ChooseStartingRoom`; the mod marks a run as modded there (`ModsNikkelMHadesBiomesIsModdedRun`), so in the Hydra test dead heads kept their necks (the mod's `KillPresentation` wrap checks the flag). Now the run goes through `ChooseStartingRoom` and its `CreateRoom` call gets the chosen room.
- **Outlines play-tested.** With `outlineEnemies`, the Hydra's Bink-animated heads drew magenta outlines: the log showed the 2D outline requests and the first `mShader 2` Bink draw through `OutlineBink`. With `startRoom` fixed, the necks broke apart on a head's death and the region timer counted down.
- **Missing Zagreus line settled.** The only Zagreus cue logging FMOD error 74, `ZagreusField_3936`, is in Hades 1's `VO.fsb` but not in Hades II's `ZagreusField` bank, the mod's banks, or the mod's own list of playable Zagreus lines, so it's silent on Windows too.

## Languages (11-29)

- **Text buffers.** Hell2Modding moves `sStringsBuffer`/`sTempStringsBuffer` to 8x allocations by patching every instruction that loads their address. On Mac only `CopyToStringsBuffer` and `CleanupAndCopyVerbatimString` touch them (both static), so enginepatch replaces the two functions; a startup self-test runs the engine's versions and ours on sample strings first. English text use came out byte-identical (3,692,504).
- **All 15 languages** reached the main menu with `/Language=<id>` (no saved setting changed). Russian needs 7.28 MB, 99% of the original buffer; everything else is under 84%. `install.sh` now installs every language's text by default.
- **zh-TW line breaks** (Hell2Modding's `CanStartLine`/`CanEndLine` hooks) are inlined on Mac; left as a next step.
- **French in play:** the user loaded their profile with `/Language=fr`; the menus showed French. Profiles aren't tied to a language. But the game saved `Language = "fr"` to `GlobalSettingsmacOS.sjson` on quit, so the next normal launch was French too; removed the line.

## Start region removed (11-29)

- The launcher's "Next run starts in" (added for testing; the mod has no such option) is gone. `debug.lua` `startRoom` with `heroHealth`/`heroMana` covers the same need and lands in a chosen room.
- **Elite outlines seen** in a normal run (the Asphodel witches' miniboss room). Crystal elastic tethers were added in the same runs (`elasticity 1000`); their motion not yet confirmed.
- **Brimstone crystals** (elastic tethers) looked right in play. Next step 1 done.
- **zh-TW line breaks: won't do.** No one to check Traditional Chinese layout; recorded in Status.
- **Erebus gate door icon** (boon icon plus the miniboss marker) is the mod's choice, not a missing texture. Added to Settled.

## Late-session drawing glitch (12-01)

- **Symptom:** after a few days of play, the user saw blue/green hard-edged shapes on Tartarus floors (`A_Combat13`, `A_Combat15`, `A_Combat07`), octagonal torch halos, and later the Crossroads wisp above Nemesis flicking to a flat shard (a window-capture burst confirmed it).
- **Ruled out:** missing textures (every light texture in those rooms is in a loaded package, including all 30 `Ellipse02-Light` frames); Hades 1 data (it showed up in vanilla Crossroads content); the Medium graphics preset (Medium since at least 11-29). enginepatch's Bink hook only changes flash/outline draws, and the log shows only flashes (mShader 5).
- **Restart fixed it,** so it builds up over a session. Theory: animation colour data going stale while the alpha/shape stays right (blank YUV decodes to dark green). Added to Pitfalls and next steps.


## Keepsake names (12-01)

- **Symptom:** an equipped Evergreen Acorn showed its description but no name in the keepsake rack mid-run.
- **Cause:** mid-run the rack shows `<keepsake>_Tray`, which takes its name from the base entry via `InheritFrom`. GodsAPI's `CreateKeepsake` writes its entries with `pairs()`; Lua 5.2 randomises that order per process (six runs of our Lua 5.2 gave six orders). In the installed `TraitText.en.sjson`, 5 of 8 ported keepsakes had `_Tray` before the base entry: the only 5 child-before-parent entries among ~55,000 inheriting entries in all English text files.
- **Fix:** the build moves such entries after their parent (Pitfalls). Tested offline on the installed file: exactly those 5 moved, same entries and size, no child before its parent; a file without the problem stays byte-identical. Installed 12-01 with the Chronos fix below (no child before its parent in the installed `TraitText.en.sjson`).
- **Upstream issue draft and fix diff:** `docs/upstream-godsapi-keepsake-text-order.md` (not posted).

## Stuck after dying to Chronos (12-01)

- **Symptom:** after dying to Chronos (`I_Boss01`, vanilla run), the game sat on the "Time cannot be stopped" screen.
- **Cause:** `Hades II.log` showed `modloader.lua:623: bad argument #1 to 'ipairs' (table expected, got string)`. Vanilla's Chronos death taunt calls `LoadPackages({ Names = "Chronos", IgnoreAssert = true })`; the engine takes a bare string, the modloader's wrapper assumed a list.
- **Fix:** the wrapper wraps a string `Names` in a list. Installed 12-01 (revert → build → apply); not yet checked in game.
- **Test:** `tools/test_package_hooks.lua` runs the wrapper against a stub engine: every vanilla shape, plugins_data renames, odd shapes (which must pass through untouched), and the 9 vanilla calls written with literal arguments. On the pre-fix wrapper it fails on exactly the Chronos and Chaos `Names = "<string>"` calls. `install.sh build` now runs both desktop tests first. The other wrappers (`StartNewRun`, `Import`, sjson decode, `SetupUnit`, `OpenGhostAdminScreen`) pass their arguments through and check types first.

## Build and revert checks (12-01)

- **Text order:** the check pass now fails on any text entry before its `InheritFrom` parent, in all 3,288 installed text files (all languages; vanilla has none). With the reorder switched off, it failed on the three keepsake `_Tray` entries GodsAPI put first that run. Its memory figure now covers only the game's load (182 MB); reading every text file had pushed it to 336 MB.
- **Revert check:** `apply` snapshots `Content` (`tools/content_snapshot.py`, 5,866 files, ~3 s) and `revert` compares (under 1 s). Tested: a clean apply → revert matched; a stray file in `Scripts` made revert fail, list it, and keep the state as `install/state-failed-<timestamp>`.

## enginepatch split into files (12-02)

- **Change:** `enginepatch.c` (1,700 lines) became one file per fix plus `common.c` (logging, patching helpers) and `main.c` (env docs, observer, `init`). Every game address moved to `addresses.h`, including one that was inline in the text-buffer self-check.
- **Checked offline:** every non-blank line of the old file appears once in the new files, apart from includes, declarations and the address move. Imports are unchanged, and the only new exported symbols are the shared helpers and `install_*` functions. No warnings with `-Wall -Wextra -Wmissing-prototypes -Wshadow`.

## Debug switches split out of the modloader (12-02)

- **Change:** the `debug.lua` wrappers (`startRoom`, hero boost, outline/flash, Cauldron explainer; ~200 lines) moved from `modloader.lua` to `modloader/debug_switches.lua`. `modloader.lua` loads it from `ModloaderRoot`, where the build copies it. The desktop tests point `ModloaderRoot` at a scratch folder, so they fall back to the folder `modloader.lua` was loaded from.
- **Checked:** both desktop tests pass, the build's check pass runs the wrappers (0 failures), and a launch to the menu booted the modloader with no Lua errors.

## Dream Dive Tweaks (12-02)

- **Added:** zerp-DreamDiveTweaks 1.16.1 and the three dependencies it adds (Resources_In_Chaos_Trials, BoonOverflowFix, MultiDressHelper), pinned in `deps.sh`. All pure Lua. Their only Hell2Modding calls the modloader didn't cover were ImGui menu ones, which never run here; `rom.ImGuiSliderFlags` was added to the stub tables.
- **Lovely patches** are now found like lovely-lib (`PatchTable::load`): every plugin's `lovely/*.toml`, plugins sorted by lowercased name. `install.sh` used to list three folders by hand, ZJ first; ZJ's patches give byte-identical scripts in the new order. The new mods patch `CostumeLogic.lua`, `TraitLogic.lua` and `TraitTrayLogic.lua`, so the changed-scripts list now comes from the patch targets and is saved for `revert`.
- **Checked offline:** check pass clean (0 unexplained skips); a probe of ModUtil's registry showed Dream Dive Tweaks registered, ZJ detected and 12 regions allowed. Its sjson hook path uses backslashes, which the modloader already normalises like Hell2Modding's `check_path`.
- **Launcher:** one tab per mod, two columns, wider window. Settings can be numbers (Regions 2–12) and default to on; old `settings.json` files migrate. Every launcher key and default was checked against the build's `config_values.lua`.

## Flip the Arcana: feasibility (12-04)

- **Package:** ReadEmAndWeep-Flip_the_Arcana_Mod 3.0.18 (2026-11-11) ships one 57 MB package, `NewCardArt.pkg`, in the same format as vanilla and ZJ packages. Its texel data is 168 MiB: eleven atlases of format 28 (1 byte/pixel), ten of them 4096² and 75–90% full. Each card has a separate full-size `_inactive` copy (811×1261). It loads in every `SetupMap` and stays loaded for the session. For scale: ZJ's Asphodel package holds 378 MiB, Elysium 327 MiB, vanilla `GUI.pkg` 544 MiB.
- **No low-res option** in any release, commit, branch or issue up to 3.0.18. The engine has its own switch: with `UseLowResAssets` (or auto-detected low RAM or resolution) it reads `Packages/720p`. The mod ships no 720p package, so with that switch the card art would be missing here, because we place packages only in `1080p`. Hell2Modding redirects packages by file name, so the art still shows on PC.
- **Lua:** only APIs the modloader covers: 73 ModUtil wraps, 7 overrides, `sjson.hook` registered in `on_ready`, backslash paths. No Lovely patches. New dependency: BlueRaja-IncantationsAPI 1.0.0 (pure Lua). It reads `mods['NikkelM-Zagreus_Journey']` when `main.lua` runs, to choose its ZJ patch; our GUID-sorted load order puts ZJ first, as Hell2Modding does. It adds English text only (other languages show missing text, as on PC).
- **Not yet tried:** a build and load test.

## Save format for a practice mode (12-06)

- **Goal:** a practice mode that keeps chosen room checkpoints (and every retried room) in a registry, browsed from the launcher and played in a dedicated practice slot, so the main profile is never rolled back.
- **Decoded** the save format offline from a backup ([Engine facts](engine-facts.md), "Save files"): header, Adler-32, LZ4, luabins. `tools/save_info.py` describes a save: run, depth, room, boss, fear ranks, health, weapon, aspect, keepsake and boons with slot, rarity and level. Checked on a boss-room checkpoint, the checkpoint before it and a hub save; all checksums verify.
- **Practice slot v0, by hand:** the main profile moved to Profile2 and Profile4 became the practice slot. Profile4 got the checkpoint from entering the endless-mode Hecate fight (Run 451, dream Erebus, kept in `~/Library/Application Support/ZagreusJourneyMac/checkpoints/`). The first try loaded the Crossroads: the slot's main save was the post-death hub save, newer than the checkpoint, and its `.sjson` had `ValidCheckpoint = false`. With the pre-run main save and that line removed, the profile screen showed "Erebus" and the fight loaded straight away.
- **`tools/practice.py`:** `keep` copies a slot's checkpoint (or the previous room's `_Temp.sav.bak`, or a backup file) into the registry with its `save_info` summary, skipping duplicates. `load` backs up the saves, writes the checkpoint, the valid flag and the cleaned `.sjson` into Profile4, and launches. When the slot's main save is newer, it re-stamps the copy's save time and recomputes the Adler-32 (only bytes 4–7 and 12–19 change). Seeded with the Theseus and Asterius, Hades and Hecate checkpoints from Run 451.
- **Re-stamp checked in game:** after a death saved Profile4's main save (21:44) over a 21:40 Scylla checkpoint, `load` re-stamped it and the fight resumed (log: `tempSaveIndex >`), twice.
- **Practice run kept:** the user then made the Profile4 practice run their main profile (copied over Profile2, backup `hades2-20261206-221301-pre-practice-to-main`). Registry: 7 checkpoints from Run 451.
- **Detecting resume without clicking:** for each slot the profile screen logs `Getting Preferred Save` and then `mainSaveIndex >` or, when the checkpoint wins, also `tempSaveIndex >`.
- **Not yet tried:** `LoadCheckpoint({})` mid-room, and how the in-game side asks the launcher to keep a checkpoint (game Lua has no `io`).
