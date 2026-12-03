# Install from scratch

**On a fresh Mac.** These commands set up everything the build needs. Every pinned version and checksum is in `deps.sh`. They were checked on 2026-11-28. Everything goes in one parent folder, here `~/code/hades`. The scripts only need the other folders to sit next to this repo.

1. **Both games, from Steam:** Hades II and Hades (the Mac version). Launch each once.
   - enginepatch only works with one Hades II build. Check you have it: `dwarfdump --uuid ~/Library/Application\ Support/Steam/steamapps/common/Hades\ II/Hades\ II.app/Contents/MacOS/Hades\ II` must print `35CD2E50-2D78-3A63-835B-3EB1224C6D65`.
   - Any other build needs new addresses in `enginepatch/addresses.h` first ([Pitfalls](pitfalls.md), "Launching").
2. **Tools:** Xcode's command-line tools (`clang`, `swift`) and `uv`. The build's Python scripts use uv, which fetches its own Python.
   ```
   xcode-select --install
   curl -LsSf https://astral.sh/uv/install.sh | sh     # or: brew install uv
   ```
3. **Lua 5.2.4,** the game's Lua version, installed to `~/.local/lua52`:
   ```
   cd /tmp && curl -fLO https://www.lua.org/ftp/lua-5.2.4.tar.gz
   shasum -a 256 lua-5.2.4.tar.gz   # b9e2e4aad6789b3b63a056d442f7b39f0ecfca3ae0f1fc0ae4e9614401b69f4b
   tar xzf lua-5.2.4.tar.gz && cd lua-5.2.4 && make macosx && make install INSTALL_TOP="$HOME/.local/lua52"
   ```
4. **This repo, the mod, and LuLPeg:**
   - The mod's `data/` folder is 1.8 GB; its git history is another 9 GB.
   - Fetching only the tested commit skips the history.
   ```
   mkdir -p ~/code/hades && cd ~/code/hades
   git clone https://github.com/tuchandra/styx.git mac-port-spike
   mkdir Hades-II-HadesBiomes && cd Hades-II-HadesBiomes && git init -q \
     && git fetch --depth 1 https://github.com/NikkelM/Hades-II-HadesBiomes.git a32dda827b1e108fa47cb5f89f22c258a3622925 \
     && git checkout -q FETCH_HEAD && cd ..
   git clone https://github.com/pygy/LuLPeg.git && git -C LuLPeg checkout -q f07f5be
   ```
5. **The 17 Thunderstore packages** (the mod's 13 dependencies, and Dream Dive Tweaks with the 3 it adds):
   ```
   mac-port-spike/tools/fetch_deps.sh
   ```
   It downloads each package at the version pinned in `deps.sh`, checks the download against the pinned SHA-256, and unzips it into `thunderstore-deps/<namespace>-<name>-<version>/`. It prints each URL and folder, and skips packages already there. These are the newest versions, not the mod's listed minimums, which conflict ([history](history.md), stage 7).
6. **Native LPeg** (optional; the build takes ~40 s with it, ~3.5 min without):
   ```
   curl -fLO https://www.inf.puc-rio.br/~roberto/lpeg/lpeg-1.0.2.tar.gz
   shasum -a 256 lpeg-1.0.2.tar.gz   # 48d66576051b6c78388faad09b70493093264588fcd0f258ddaab1cdd4a15ffe
   tar xzf lpeg-1.0.2.tar.gz && rm lpeg-1.0.2.tar.gz && cd lpeg-1.0.2 \
     && cc -O2 -bundle -undefined dynamic_lookup -I"$HOME/.local/lua52/include" lpcap.c lpcode.c lpprint.c lptree.c lpvm.c -o lpeg.so \
     && cd ..
   ```
7. **Check:** `mac-port-spike/tools/check.sh` lists anything still missing or at the wrong version, and how to fix it. `install.sh build` runs it first too.
8. **Build and install** (below). Then optionally build the launcher with `mac-port-spike/launcher/build.sh`.

The result, in `~/code/hades/`: `mac-port-spike/`, `Hades-II-HadesBiomes/`, `thunderstore-deps/` (17 folders), `LuLPeg/` and `lpeg-1.0.2/`.

**Build and install,** in `mac-port-spike/`, with the game closed:

```
./install.sh build     # offline, ~40 s (~3.5 min without native LPeg); changes nothing in the game
./install.sh apply     # backs up saves, then installs into the game's Content folder
./play.sh             # builds the enginepatch dylib on first use
```

**To uninstall:** `./install.sh revert`. Mind the run-checkpoint rule in [Pitfalls](pitfalls.md) ("Saves") first.

**To rebuild** (after changing the modloader, the mod or its dependencies): `./install.sh revert`, then `build`, then `apply`. The build reads the game's own files, so it refuses to run while the mod is applied.

**Build speed:**
- **Native LPeg.** About 96% of the install pass was LuLPeg, the pure-Lua parser. With `../lpeg-1.0.2/lpeg.so` present, the install and runtime passes use the C library instead (183 s → 14 s). The game and the check pass still use LuLPeg. `ZJ_LPEG_SO=` (empty) forces LuLPeg.
- **Install-pass cache.** If the pass's inputs are unchanged, its output is reused from `install/cache/install-pass/`, and a build takes about 10 seconds. The inputs are the install pass's modloader build, the plugins' data folders, `offline.lua`, the Lua binary, LPeg, and the Hades II / Hades 1 files it reads. `ZJ_NO_CACHE=1` reruns it.
