# Zagreus' Journey on native Mac Hades II

[Zagreus' Journey](https://thunderstore.io/c/hades-ii/p/NikkelM/Zagreus_Journey/) (NikkelM) brings Hades 1's regions into Hades II. It's built on Hell2Modding, a Windows-only native mod loader. This repo runs the unchanged mod (1.3.1) and its 13 dependencies on the native Mac Steam build. Each Hell2Modding feature the mod uses gets its Mac equivalent. No game binary is patched.

How we got here: [docs/history.md](docs/history.md).

## Status (2026-11-28)

**Works: a full run, cleared (play-tested 2026-11-28):**
- the main menu with the mod's logo, and the "installation successful" screen;
- Tartarus, Asphodel, Elysium and Styx, with their minibosses, shops and bosses (Megaera, the Bone Hydra, Theseus and Asterius, Hades), then the surface ending with Persephone;
- death back to the Crossroads;
- Hades 1 voices, music (regions, shop, bosses) and Hades 1's original effects;
- all English text, including the full dialogue.

**Doesn't work yet:**
- **Tethers** (`rom.tethers.add`). Some Hades 1 enemies are tied to an anchor; here they roam free.
- **The in-game mod settings overlay** (Hell2Modding's ImGui, "press Insert"). The launcher app sets them instead; see [Settings](#changing-the-mods-settings).
- **Languages other than English.** They aren't tested.
- **A few voice lines are missing** (FMOD error 74 in the probe log), e.g. the mod's custom Chaos and Melinoë lines and a few Zagreus lines.

| File | What it does |
|---|---|
| `play.sh` | Launch the game with the mod (probe and memory options) |
| `launcher/` | The launcher app (SwiftUI). `launcher/build.sh` builds `launcher/ZJLauncher.app` |
| `tools/test_launcher_settings.lua` | Offline check of MacShim's settings overlay and start region |
| `install.sh` | `build` (offline), `apply`, `revert`, `log` (grep the game log) |
| `shim/macshim.lua` | MacShim, the Lua side of Hell2Modding |
| `tools/offline.lua` | The offline `install`, `runtime` and `check` passes |
| `tools/build_shim.py` | Builds the MacShim folder: plugins, recorded files, indexes |
| `tools/place_files.py` | Hard-links or replaces files in `Content`, and reverts them |
| `tools/apply_lovely.py` | Lovely patches on script files (a port of lovely-lib `19f5a98`) |
| `tools/add_voice_actors.py` | Adds the mod's voice banks to `Audio.sjson` Actors |
| `probe/intern_probe.c` | The probe dylib. Env: `MPS_LOG`; `MPS_INTERN_MODE=observe\|replace`; `MPS_AUDIO=1` logs audio; `MPS_SKIP_BANKS`/`MPS_SKIP_VOICE` skip loads, for bisecting |
| `tools/crash_report.py` | Summarises the newest crash: stack, room, probe log |
| `tools/build_probe.sh` | Builds the probe; safe while the game runs |
| `tools/probe_launch.sh` | `start <observe\|replace> <log-name> [options]`, `quit` |
| `tools/launch_check.sh` | A Steam launch to the menu: passes on `Launch took` within 10 s (vanilla installs only) |
| `tools/click.c` | Clicks a screen point (`clang -framework ApplicationServices -o probe/build/click tools/click.c`) |
