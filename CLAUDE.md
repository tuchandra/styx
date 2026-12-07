# Zagreus' Journey → native Mac Hades II

Runs Zagreus' Journey on the native Mac Steam build of Hades II, which has no Hell2Modding. **`README.md`** covers install, play and safety, and links the rest in `docs/`: `status.md` (what works, next steps), `install.md`, `how-it-works.md` (incl. the tools table), `settings-and-debugging.md`, **`pitfalls.md`** (read before changing anything), `engine-facts.md` (incl. settled non-issues) and `history.md` (the condensed stage log). Keep `docs/status.md` current, add new traps to `docs/pitfalls.md`, and add a short entry to history for each finding. Keep the README short, and keep its human-written AI disclosure verbatim.

## Neighbouring folders (in `~/code/hades/`)

- `../Hades-II-HadesBiomes/` — Zagreus' Journey source (PC mod, needs Hell2Modding). Prebuilt packages and maps are in `data/Content/`. The `.git` is 9 GB.
- `../thunderstore-deps/` — the mod's dependencies, latest Thunderstore versions (docs/history.md, stage 7), fetched by `tools/fetch_deps.sh`. Downloaded code: read it, pass paths as arguments, don't run tools from inside it.
- Pinned versions of every external input live in `deps.sh`; `tools/check.sh` verifies them.
- `../Hell2Modding/`, `../ReturnOfModdingBase/` (pin `6933605`), `../lovely-lib/` (pin `19f5a98`) — the native loader's source, the reference for what the modloader mimics.
- `../LuLPeg/` (`f07f5be`) — pure Lua LPeg, bundled into the modloader.
- `../lpeg-1.0.2/` — C LPeg built for Lua 5.2 (`lpeg.so`); the offline build passes use it when present (`docs/install.md`, "Build speed").
- `../hades2-mac-mods/` — separate patcher that edits vanilla Hades II Lua (`tools/apply-mod.py`, `damage_meter` is enabled). Its `vanilla-backup/` and `tools/restore-vanilla.sh` restore vanilla `Scripts/` and `Game/`.
- `../save-backups/` — timestamped copies of Hades II saves. `./install.sh apply` and each launcher Play add one automatically.
- `~/.local/lua52/bin/lua` — Lua 5.2.4 built from lua.org, matching the game's Lua, for the offline passes.

## Paths

- Hades II content: `~/Library/Application Support/Steam/steamapps/common/Hades II/Hades II.app/Contents/Resources/Content`
- Hades II executable: `.../Hades II.app/Contents/MacOS/Hades II` (arm64, has symbols)
- Hades 1 content: `~/Library/Application Support/Steam/steamapps/common/Hades/Game.macOS.app/Contents/Resources/Content`
- Hades II saves: `~/Library/Application Support/Supergiant Games/Hades II` (Steam Cloud synced)
- Hades II log (engine + package loads, missing files, Lua errors): `<saves dir>/Hades II.log`. Release builds stub out Lua `DebugPrint`, even with `/VerboseScriptLogging=true`. To log from Lua, call `LoadPackages({ Name = "ModloaderLog_<msg>", IgnoreAssert = true })`; the engine logs the failed file open (the modloader's `S.log` does this).

## Testing

- The launcher app (`launcher/`, README "Play") is a front end for the same scripts, plus a settings file outside Content (`~/Library/Application Support/ZagreusJourneyMac/settings.lua`) that the modloader reads; writing it isn't a game-file change. Don't open the app while the user is playing: it takes focus.
- Claude may launch and quit the game for load tests. With the mod installed: `./play.sh` or `tools/launch.sh start replace <log-name>` (adds enginepatch and `/LuaMemoryPoolSize=0 /AudioMemoryPoolSize=0 /AudioMemoryPoolVoiceSize=0`; a Steam launch hangs), and `tools/launch.sh quit`. `tools/launch_check.sh` (Steam) is for vanilla installs only. Gameplay is the user's.
- Rebuild enginepatch only with `tools/build_enginepatch.sh` (never overwrite the loaded dylib in place).
- Profile loads: when the user allows it, Claude may click PLAY → a profile (Profile2 main, Profile3 the user's fresh playthrough, Profile4 practice; any of them for load tests, but never overwrite their saves without asking) (`tools/click.c`; `docs/pitfalls.md`, "Driving the game"). Only when the user isn't using the computer: screenshot first (`screencapture -x`), and ask if another app is in front.
- A load test passes only when the engine logs `Launch took`. The Lua side can finish while the engine hangs afterwards.
- In this shell `ls` is `eza`, where `-t` takes an argument: use `command ls -t` to sort by time.
- For a hang, run `sample "Hades II" 2` to see where it's stuck. `lldb` can't attach to the game.

## Rules

- Back up saves into `../save-backups/hades2-<timestamp>/` before any experiment that changes game files or loads modded content.
- Never change game files while Hades II is running (`pgrep -x "Hades II"`).
- Before leaving the mod uninstalled (`./install.sh revert` without a following `apply`), make sure the test profile's run checkpoint (`ProfileN_Temp.sav`, resumed on launch) isn't in a modded room. Either leave through a door into a vanilla room, or have the user pick pause → Undo Night. A revert → build → apply with no launch in between is safe.
- Record every change to the game install in the docs (`docs/how-it-works.md` for what `apply` does, or README "Safety and undo") with its undo step.
- Undo paths: `./install.sh revert`, `../hades2-mac-mods/tools/restore-vanilla.sh` (Scripts + Game, deletes added files), or Steam → Verify integrity of game files.
- Vanilla `Content/Game/*.sjson` files are CRLF with no BOM (e.g. `MapGroups.sjson`). Check encodings on raw bytes (`file`, `xxd`): Python text mode silently turns CRLF into `\n`. When editing a vanilla file, keep its BOM and line endings and diff against the original afterwards.
- `apply-mod.py` rewrites every file any patch touches (UTF-8, no BOM, LF), even for disabled patches, so a raw diff against `vanilla-backup/` shows ~28 changed files. Compare ignoring BOM/CRLF.
- Disk space is limited (~62 GB free on 2026-11-28; the game installs are 24 GB). Hard-link game files rather than copy them.
