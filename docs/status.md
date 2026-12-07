# Status

Last updated 2026-11-29. Open work is under [Next steps](#next-steps).

**Works: a full run, cleared (play-tested 2026-11-28):**
- the main menu with the mod's logo, and the "installation successful" screen;
- Tartarus, Asphodel, Elysium and Styx, with their minibosses, shops and bosses (Megaera, the Bone Hydra, Theseus and Asterius, Hades), then the surface ending with Persephone;
- death back to the Crossroads;
- Hades 1 voices, music (regions, shop, bosses) and Hades 1's original effects;
- all English text, including the full dialogue; the mod's text in all 15 languages reaches the main menu, and a profile loaded in French showed French menus (2026-11-29);
- the Hades 1 keepsakes (SharedKeepsakePort): names, descriptions and icons;
- (play-tested 11-29) tethers: the Bone Hydra's necks stay attached, and break apart when a head dies;
- (play-tested 11-29) the white flash on Hades 1 enemies, and outlines on sprites and Bink-animated enemies, including elites' outlines in a normal run; tethers (the Bone Hydra's chains, the Brimstones' crystals).

**Replaced:** the in-game mod settings overlay (Hell2Modding's ImGui, "press Insert"). The launcher app sets the same settings; see [Settings](settings-and-debugging.md).

**Won't do:** under Traditional Chinese (zh-TW), the mod's untranslated English text can overflow its text boxes: the zh-TW line-break rules forbid breaking at a space. Hell2Modding hooks `CanStartLine`/`CanEndLine`; on Mac those are inlined into text layout. Fixing it means patching that layout code; without someone who reads Traditional Chinese to check the result, it isn't planned.

**Same as on Windows (not port issues):** `ZagreusField_3936` ("I do not appreciate that!", Hydra fight) logs FMOD error 74: it isn't in Hades II's Zagreus voice bank, the mod's banks, or the mod's list of usable Zagreus lines (`ZagreusFieldVoicelines.lua`). The mod's newly written lines (`/VO/Modsnikkelmhadesbiomescustom*`) also log error 74; they have no recording on PC either, the cue names only key the text.

**Works: Dream Dive Tweaks 1.16.1 (play-tested 2026-12-02):** an 8-region Dream Dive set from the launcher, with ZJ's Elysium as the fourth region. A 12-region dive is untested.

**Untested:** the launcher's mod settings, other weapons and keepsakes in these regions, the max-bond keepsake stickers, the Erebus challenge rooms, and runs past the first clear (the mod's later story and its Dream Dive integration).

## Next steps

1. **Play a 12-region Dream Dive** (all of Hades II's and ZJ's regions): set Regions to 12 in the launcher's Dream Dive Tweaks tab.
2. **Tell NikkelM about the port** on the mod's Discord, and mention `ZagreusField_3936` (above, "Same as on Windows").
3. **Check the text-order and `LoadPackages` fixes in game** (installed 2026-12-01), and that tethers and outlines still work after the enginepatch split (2026-12-02; it passed a launch to the menu): die to Chronos once to check the death taunt plays, and check that an equipped Evergreen Acorn shows its name in the keepsake rack mid-run. Report the GodsAPI bug upstream (issue draft and diff: `docs/upstream-godsapi-keepsake-text-order.md`).
4. **Find why some graphics break late in a session** ([Pitfalls](pitfalls.md), "Drawing"). Note when it starts (room count, time, which biomes). Then compare one long session with `ENGINEPATCH_NO_BINK=1`, and if possible one on vanilla Hades II.
5. **Try Flip the Arcana** (feasibility in [History](history.md), 12-04): pin it and BlueRaja-IncantationsAPI in `deps.sh`, build, and load-test. Its card art adds 168 MiB of textures for the whole session.
6. **Practice mode** ([History](history.md), 12-06): the save format is decoded (`tools/save_info.py`). `tools/practice.py` keeps, lists and loads checkpoints into the practice slot (Profile4). Next: check its re-stamp path in game (a practice main save newer than the checkpoint; the profile screen logs `tempSaveIndex >` when the slot will resume), then the launcher browser; reload the room checkpoint mid-room with `ValidateCheckpoint` + `LoadCheckpoint`; and find how the mod can ask the launcher to keep one.
7. **More play:** runs past the first clear (the mod's story continues), other weapons, the Erebus challenge rooms, Dream Dives. `../hades2-mac-mods`' own dream-dive patches (`dream_length` and others, partly ported from Dream Dive Tweaks) aren't needed now and shouldn't be combined with it.
