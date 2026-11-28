# Zagreus' Journey → native Mac Hades II

Experiments toward running Zagreus' Journey on the native Mac Steam build of Hades II, which has no Hell2Modding. `README.md` is the running log: what was tried, what changed in the game install, how to undo it, and what we learned. Commit scripts and log updates here.

## Neighbouring folders (in `~/code/hades/`)

- `../Hades-II-HadesBiomes/` — Zagreus' Journey source (PC mod, needs Hell2Modding). Prebuilt packages and maps are in `data/Content/`.
- `../hades2-mac-mods/` — separate patcher that edits vanilla Hades II Lua (`tools/apply-mod.py`, `damage_meter` is enabled). Its `vanilla-backup/` and `tools/restore-vanilla.sh` restore vanilla `Scripts/` and `Game/`.
- `../save-backups/` — timestamped copies of Hades II saves. Each `stageN.sh apply` (stage 2 on) adds one automatically.

## Paths

- Hades II content: `~/Library/Application Support/Steam/steamapps/common/Hades II/Hades II.app/Contents/Resources/Content`
- Hades 1 content: `~/Library/Application Support/Steam/steamapps/common/Hades/Game.macOS.app/Contents/Resources/Content`
- Hades II saves: `~/Library/Application Support/Supergiant Games/Hades II` (Steam Cloud synced)
- Hades II log (engine + package loads, missing files, Lua errors): `<saves dir>/Hades II.log`. Release builds stub out Lua `DebugPrint`, even with `/VerboseScriptLogging=true`. To log from Lua, call `LoadPackages({ Name = "MacPortSpikeLog_<msg>", IgnoreAssert = true })`; the engine logs the failed file open (see `MacPortSpikeLog` in `stage3/spike.lua`).

## Rules

- Back up saves into `../save-backups/hades2-<timestamp>/` before any experiment that changes game files or loads modded content.
- Never change game files while Hades II is running (`pgrep -x "Hades II"`).
- Before reverting a stage, make sure the test profile's run checkpoint (`ProfileN_Temp.sav`, resumed on launch) isn't in a modded room. Either leave through a door into a vanilla room, or have the user pick pause → Undo Night.
- Record every change to the game install in `README.md` with its undo step.
- Undo paths: each stage's `./stageN.sh revert`, `../hades2-mac-mods/tools/restore-vanilla.sh` (Scripts + Game, deletes added files), or Steam → Verify integrity of game files.
- Vanilla `Content/Game/*.sjson` files are CRLF with no BOM (e.g. `MapGroups.sjson`). Check encodings on raw bytes (`file`, `xxd`): Python text mode silently turns CRLF into `\n`. When editing a vanilla file, keep its BOM and line endings and diff against the original afterwards.
- `apply-mod.py` rewrites every file any patch touches (UTF-8, no BOM, LF), even for disabled patches, so a raw diff against `vanilla-backup/` shows ~28 changed files. Compare ignoring BOM/CRLF.
