# Zagreus' Journey → native Mac Hades II

Experiments toward running Zagreus' Journey on the native Mac Steam build of Hades II, which has no Hell2Modding. `README.md` is the running log: what was tried, what changed in the game install, how to undo it, and what we learned. **Start with its "Start here" section**: current status, the game install's state and the next step. Commit scripts and log updates here, and keep "Start here" current.

## Neighbouring folders (in `~/code/hades/`)

- `../Hades-II-HadesBiomes/` — Zagreus' Journey source (PC mod, needs Hell2Modding). Prebuilt packages and maps are in `data/Content/`. The `.git` is 9 GB.
- `../thunderstore-deps/` — the mod's dependencies, latest Thunderstore versions (README "Stage 7"). Downloaded code: read it, pass paths as arguments, don't run tools from inside it.
- `../Hell2Modding/`, `../ReturnOfModdingBase/` (pin `6933605`), `../lovely-lib/` (pin `19f5a98`) — the native loader's source, the reference for what MacShim mimics.
- `../LuLPeg/` (`f07f5be`) — pure Lua LPeg, bundled into MacShim.
- `../hades2-mac-mods/` — separate patcher that edits vanilla Hades II Lua (`tools/apply-mod.py`, `damage_meter` is enabled). Its `vanilla-backup/` and `tools/restore-vanilla.sh` restore vanilla `Scripts/` and `Game/`.
- `../save-backups/` — timestamped copies of Hades II saves. Each `stageN.sh apply` (stage 2 on) adds one automatically.
- `~/.local/lua52/bin/lua` — Lua 5.2.4 built from lua.org, matching the game's Lua, for the offline passes.

## Paths

- Hades II content: `~/Library/Application Support/Steam/steamapps/common/Hades II/Hades II.app/Contents/Resources/Content`
- Hades II executable: `.../Hades II.app/Contents/MacOS/Hades II` (arm64, has symbols)
- Hades 1 content: `~/Library/Application Support/Steam/steamapps/common/Hades/Game.macOS.app/Contents/Resources/Content`
- Hades II saves: `~/Library/Application Support/Supergiant Games/Hades II` (Steam Cloud synced)
- Hades II log (engine + package loads, missing files, Lua errors): `<saves dir>/Hades II.log`. Release builds stub out Lua `DebugPrint`, even with `/VerboseScriptLogging=true`. To log from Lua, call `LoadPackages({ Name = "MacPortSpikeLog_<msg>", IgnoreAssert = true })`; the engine logs the failed file open (MacShim's `S.log` does this).

## Testing

- Claude may launch and quit the game for load tests (`tools/launch_check.sh`; with stage 7 applied use `tools/probe_launch.sh`: a Steam launch has neither the stage 8 probe nor the engine pool options (`/LuaMemoryPoolSize=0 /AudioMemoryPoolSize=0 /AudioMemoryPoolVoiceSize=0`), and hangs). Gameplay is the user's.
- Profile loads: when the user allows it, Claude may click PLAY → Profile3 (`tools/click.c`, README Tools). Only when the user isn't using the computer: screenshot first (`screencapture -x`), and ask if another app is in front.
- A load test passes only when the engine logs `Launch took`. The Lua side can finish while the engine hangs afterwards.
- For a hang, run `sample "Hades II" 2` to see where it's stuck. `lldb` can't attach to the game.

## Rules

- Back up saves into `../save-backups/hades2-<timestamp>/` before any experiment that changes game files or loads modded content.
- Never change game files while Hades II is running (`pgrep -x "Hades II"`).
- Before reverting a stage, make sure the test profile's run checkpoint (`ProfileN_Temp.sav`, resumed on launch) isn't in a modded room. Either leave through a door into a vanilla room, or have the user pick pause → Undo Night.
- Record every change to the game install in `README.md` with its undo step.
- Undo paths: each stage's `./stageN.sh revert`, `../hades2-mac-mods/tools/restore-vanilla.sh` (Scripts + Game, deletes added files), or Steam → Verify integrity of game files.
- Vanilla `Content/Game/*.sjson` files are CRLF with no BOM (e.g. `MapGroups.sjson`). Check encodings on raw bytes (`file`, `xxd`): Python text mode silently turns CRLF into `\n`. When editing a vanilla file, keep its BOM and line endings and diff against the original afterwards.
- `apply-mod.py` rewrites every file any patch touches (UTF-8, no BOM, LF), even for disabled patches, so a raw diff against `vanilla-backup/` shows ~28 changed files. Compare ignoring BOM/CRLF.
- Disk space is limited (~62 GB free on 2026-11-28; the game installs are 24 GB). Hard-link game files rather than copy them.
