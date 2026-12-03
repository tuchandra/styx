# Pitfalls, traps and quirks

**Launching**
- **A Steam launch hangs with the mod installed.** Without enginepatch, the engine's string table (262,144 slots) overflows and loops forever on the title screen. Without the pool options, Lua or FMOD runs out of memory later.
- **`DYLD_*` variables are stripped by any SIP-protected program** in the launch chain: `nohup` and other `/usr/bin` tools. `launch.sh` runs the game's executable directly. That works with Steam running, and the game doesn't relaunch itself through Steam.
- **enginepatch is tied to one game build** (UUID `35CD2E50-…`; addresses come from `nm`). After a Hades II update it logs a UUID mismatch and does nothing, so the game hangs as if launched from Steam. The fix is to look up the new addresses, all in `enginepatch/addresses.h`, and recheck the expected instructions each fix compares before patching. A Steam update or "Verify integrity" can also overwrite installed files, so revert and re-apply afterwards.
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
