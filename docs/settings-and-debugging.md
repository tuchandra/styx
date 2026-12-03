# Settings and debugging

## Changing the mod's settings

The launcher has a tab per mod. Zagreus' Journey's settings are the ones in `../Hades-II-HadesBiomes/src/config.lua`:
- Gameplay: keep the Hades 1 regions out of Dream Dives.
- Accessibility: Goddess Mode (lower enemy health and armour), and fade to black instead of white before Hades.
- Speedrunning options.
- Cheats: unlock incantations, cosmetics or keepsakes.
- Debugging.

Dream Dive Tweaks' are from its `config.lua` and in-game menu (`imgui.lua`), with the menu's ranges: the number of regions (2–12; 12 needs Zagreus' Journey's regions in the pool, otherwise 8), the region pool, gameplay and misc tweaks. Left at their defaults: the custom region order and endless-mode scaling (past 12 regions). Its biome pool settings take effect on the next run from the Crossroads.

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

The code is in `modloader/debug_switches.lua`. The modloader reads the file at each run start, unit spawn and Cauldron opening, so edits apply while the game runs. Delete the file to turn everything off. The first use of each switch per unit type is logged (`ModloaderLog_debug_switch_…`), which shows the call was made even if nothing draws.

**enginepatch switches** (environment variables for `./play.sh` or `tools/launch.sh`):
- `ENGINEPATCH_BINK_TEST=flash:RRGGBBAA` or `outline`: draws every plain Bink draw as a flash in that colour, or as an outline (of the luma plane). The main menu's background is a Bink movie, so this checks both shader paths without playing.
- `ENGINEPATCH_NO_BINK=1`, `ENGINEPATCH_NO_SPRITE_OUTLINE=1`, `ENGINEPATCH_NO_TETHERS=1`: leave out those fixes, to compare.
- The enginepatch log notes the first Bink draw with each `mShader` value (`bink draw: first with mShader 5` is a flash, 2 an outline) and the first few 2D outline requests.

**Inspecting the loaded game data offline:** `ZJ_PROBE=<file.lua>` runs a Lua snippet after the check pass loads the game and all plugins (it gets `print` as its argument). While the mod is installed, the game scripts carry our hook lines, so point `ZJ_SCRIPTS` at a folder of the originals (links to `Content/Scripts/*.lua`, overridden by `install/state/orig/Scripts/*.lua`):

```
ZJ_SCRIPTS=<dir> ZJ_PROBE=<file.lua> ~/.local/lua52/bin/lua tools/offline.lua check "<Content>/Scripts/Modloader" install/build/Modloader install/build/staging "<Hades 1 Resources>"
```
