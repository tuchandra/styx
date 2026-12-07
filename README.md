# Zagreus' Journey on native Mac Hades II

_AI disclosure: the code and documentation are all written by Claude. I am a professional software engineer in my day job, but I don't know anything about game modding and haven't written a line of C since 2016. I would have no idea where to start were it not for AI coding tools, and the fact that this is even possible has me equal parts amazed & confused._

_I owe a huge thanks to Supergiant Games for making two of my favorite video games of all time; SGG_Modding for hell2modding; NikkelM for Zagreus' Journey; and all the other creators and contributors in the Hades modding scene. I made this for personal use because I wanted to play Zagreus' Journey without owning a PC. I open-sourced the project out of respect for the community, but ultimately I'm just thrilled that this worked at all._

_These paragraphs were written by a human._

---

[Zagreus' Journey](https://thunderstore.io/c/hades-ii/p/NikkelM/Zagreus_Journey/) (NikkelM) brings Hades 1's regions into Hades II. It's built on Hell2Modding, a Windows-only native mod loader. This repo runs the unchanged mod (1.3.1) and its 13 dependencies on the native Mac Steam build, plus [Dream Dive Tweaks](https://thunderstore.io/c/hades-ii/p/zerp/DreamDiveTweaks/) (zerp) for Dream Dives of up to 12 regions. Each Hell2Modding feature the mod uses gets its Mac equivalent. The game's executable is never changed on disk: enginepatch patches it in memory at launch.

A full run works: all four Hades 1 regions with their bosses, the surface ending, Hades 1 voices and music, all text, and the ported keepsakes. Details, known gaps and next steps: [docs/status.md](docs/status.md).

## Install

You need a Mac, Hades II and Hades from Steam, and one specific Hades II build (enginepatch patches fixed addresses). [docs/install.md](docs/install.md) has the full setup: tools, Lua 5.2.4, the mod's source and its dependencies, all at pinned versions (`deps.sh`). `tools/check.sh` lists anything missing.

Then, with the game closed:

```
./install.sh build     # offline, ~40 s; changes nothing in the game
./install.sh apply     # backs up saves, then installs into the game's Content folder
```

To uninstall: `./install.sh revert` (first read the run-checkpoint note in [Pitfalls](docs/pitfalls.md), "Saves").

## Play

**With the launcher app:** `launcher/build.sh` once (or after changing it), then `open launcher/ZJLauncher.app`. Keep the app inside this repo: it finds the scripts by walking up from its own location.
- **Play** backs up the saves, then runs `play.sh`. **Close game** runs `tools/launch.sh quit`.
- **Mod settings**: one tab each for Zagreus' Journey and Dream Dive Tweaks, including the number of Dream Dive regions ([Settings](docs/settings-and-debugging.md)).
- **Install**: build and install, rebuild and reinstall, or remove (`install.sh`). The output appears in the log box.

<p>
  <img src="docs/images/launcher-zagreus-journey.png" alt="Launcher, Zagreus' Journey settings tab" width="49%">
  <img src="docs/images/launcher-dream-dive-tweaks.png" alt="Launcher, Dream Dive Tweaks settings tab" width="49%">
</p>

**From the terminal:**

```
./play.sh
```

`play.sh` starts Hades II with enginepatch and the memory options, and returns once the main menu is up. Pick PLAY → your profile. Quit from the game's menu, or with `tools/launch.sh quit`, which force-quits after 15 s.

**Never launch from Steam while the mod is installed.** It hangs on the title screen. See [Pitfalls](docs/pitfalls.md).

`ENGINEPATCH_AUDIO=1 ./play.sh` also logs every sound bank and voice bank load, and every FMOD event looked up by GUID. The logs go to `enginepatch/logs/play-<timestamp>.log`.

**Practice mode** (from the terminal): retry any room from a kept checkpoint, in Profile4 so your main profile is never rolled back. The game saves a checkpoint on entering each room.

```
uv run tools/practice.py keep [note]       # keep the current room's checkpoint (--previous: the room before)
uv run tools/practice.py list
uv run tools/practice.py load 3 --quit     # put entry 3 into Profile4 and relaunch; then PLAY → Profile4
```

Kept checkpoints live in `~/Library/Application Support/ZagreusJourneyMac/checkpoints/`. To make a practice run your main profile, quit the game and copy `Profile4.*` and `Profile4_Temp.sav` over Profile2's ([Pitfalls](docs/pitfalls.md), "Profiles").

## Safety and undo

- **Save backups.** `./install.sh apply` copies the saves to `../save-backups/hades2-<timestamp>-pre-install/`. The oldest backup, from before any of this work, is `hades2-20261127-213540` (saves plus Steam userdata). To restore one: quit the game, then copy its `Hades II/` folder back into `~/Library/Application Support/Supergiant Games/`.
- **Practice backups.** Every `practice.py load` copies the saves to `../save-backups/hades2-<timestamp>-practice-load/` before writing Profile4's checkpoint files. It never deletes old ones.
- **Launcher backups.** Every Play copies the saves to `../save-backups/hades2-<timestamp>-launcher/` (~10 MB each). It keeps the newest 20 of those and deletes older ones; it never touches other backups.
- **Undo paths:** `./install.sh revert` (checks `Content` against the pre-apply snapshot); `../hades2-mac-mods/tools/restore-vanilla.sh` (Scripts and Game only); Steam → Verify integrity of game files.
- **If revert reports differences:** the files it lists aren't as they were before `apply`. The originals are in `install/state-failed-<timestamp>/orig/`; Steam → Verify integrity restores vanilla (then re-apply `../hades2-mac-mods`' patches, which the build treats as the baseline).

## Docs

- [Status](docs/status.md): what works, what doesn't, next steps.
- [Install from scratch](docs/install.md): full setup on a fresh Mac, and build speed.
- [How it works](docs/how-it-works.md): the offline build, the install, the modloader and enginepatch; each Hell2Modding feature and its Mac equivalent; the tools.
- [Settings and debugging](docs/settings-and-debugging.md): the mod's settings, debug switches.
- [Pitfalls](docs/pitfalls.md): traps found along the way. Read before changing anything.
- [Engine facts](docs/engine-facts.md): what we learned about the Mac engine, and settled non-issues.
- [History](docs/history.md): how we got here, stage by stage.

## Credits and licenses

This repo's code is licensed under [GPL-3.0](LICENSE). The modloader runs alongside the mod's GPL-3.0 plugins.

The repo contains only our code: the modloader, the build and install scripts, enginepatch and the launcher. The mod, its dependencies and the game assets stay in their own folders, and the build reads them from there. Never commit game files or build output.

- The mod: GPL-3.0, with an exclusion notice for all Supergiant assets.
- NikkelM's and zannc's dependencies: GPL-3.0.
- SGG_Modding's dependencies, Hell2Modding, ReturnOfModdingBase and lovely-lib: MIT. The modloader follows Hell2Modding's API, and `tools/apply_lovely.py` ports lovely-lib.
- LuLPeg: WTFPL-style.
