# Pinned inputs of the build: every external thing install.sh needs, at the versions tested.
# Sourced by install.sh, tools/fetch_deps.sh and tools/check.sh; docs/install.md explains each.
# shellcheck shell=bash

# The folder holding this repo and its neighbours (Hades-II-HadesBiomes/, thunderstore-deps/, LuLPeg/, lpeg-1.0.2/).
DEPS_PARENT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

# Hades II build enginepatch's addresses are for (enginepatch/addresses.h, kExpectedUUID).
GAME_UUID="35CD2E50-2D78-3A63-835B-3EB1224C6D65"

# Zagreus' Journey (github.com/NikkelM/Hades-II-HadesBiomes): 1.3.1 plus 9 commits.
MOD_REPO="https://github.com/NikkelM/Hades-II-HadesBiomes.git"
MOD_COMMIT="a32dda827b1e108fa47cb5f89f22c258a3622925"

# LuLPeg: pure-Lua LPeg, bundled into the modloader.
LULPEG_REPO="https://github.com/pygy/LuLPeg.git"
LULPEG_COMMIT="f07f5be09d0461b1e83a8f811ca2c9cb79a69ab2"

# Lua matching the game's, for the offline build passes.
LUA_VERSION="5.2.4"
LUA_URL="https://www.lua.org/ftp/lua-5.2.4.tar.gz"
LUA_SHA256="b9e2e4aad6789b3b63a056d442f7b39f0ecfca3ae0f1fc0ae4e9614401b69f4b"
LUA="$HOME/.local/lua52/bin/lua"

# Native LPeg for the offline passes (optional; docs/install.md, "Build speed").
LPEG_URL="https://www.inf.puc-rio.br/~roberto/lpeg/lpeg-1.0.2.tar.gz"
LPEG_SHA256="48d66576051b6c78388faad09b70493093264588fcd0f258ddaab1cdd4a15ffe"

# Thunderstore packages (the mod's dependencies, then other mods): "namespace name version sha256-of-the-zip". These are the newest
# versions, not the mod's listed minimums, which conflict (docs/history.md, stage 7). Each unzips into
# thunderstore-deps/<namespace>-<name>-<version>/. Checksums of the downloads on 2026-11-28 (stable across downloads).
THUNDERSTORE_PACKAGES=(
  "LuaENVY ENVY 1.2.1 e21e1aaff9b04b7243dd5d767576ca8f07916c3f67847cbc9dc5e26550dcb5cd"
  "SGG_Modding ENVY 1.2.1 6248ab35de517678bcf1927ca1b301780c3bc5f9e6d243a944f8206cd5dc8660"
  "SGG_Modding SJSON 1.0.3 240745aa55fe0353d87e09f04192d5ea7c9cd16c9811e6dd33857aac22140c25"
  "SGG_Modding Chalk 2.1.2 b4951d814939aaa66a669f01cc1744ddeee9697818229824ecf6bee0b647de15"
  "SGG_Modding ReLoad 1.0.3 6829c70e0859144d6cf37549df49b6b30c44142176bf540f36c8db020a317a2c"
  "SGG_Modding DemonDaemon 1.1.1 c7d2a3550aba2471801407a4a86612dfd941967411ed722981b651d6b837d437"
  "SGG_Modding ModUtil 4.0.1 74f402cd3ac5d6fe62d0b5b88ef49ac3a7c2b20820ce607813b29a0c224059fb"
  "zannc GodsAPI 2.1.5 4f988d0ce77b642bb9cc247c597499a80393e9b308f0fb82692dec52aa997542"
  "zannc KeepsakeExtender 2.0.4 a777624bc9e9e68132663b4932107667876f3d63b4ede2d5d471f7bb34bd3e1d"
  "zannc SharedKeepsakePort 1.5.0 e7e585acae2b3bc4755ea76dc685267fe0e1236eee7623185f48a676bc1ad5ac"
  "NikkelM Cosmetics_API 3.0.2 f25e8daaf35bf4913a7b70408807e84a9c1f2ddea49b8670c8efc0c4f42a2406"
  "NikkelM Music_Maker_API 1.1.0 3f2785171c653413c7417ee0384ac7036407011cc831bffcd8b0c10798860e18"
  "NikkelM Hades_OST_for_the_Music_Maker 1.5.4 fb3888ad3bf31b307360d77e6881ff4e0c9f2afb4268a636dc6ca97d525d2edd"
  # Dream Dive Tweaks (longer Dream Dives, 12 regions with ZJ) and the dependencies it adds; checksums of 2026-12-02.
  "zerp DreamDiveTweaks 1.16.1 626553e3e0cb002f473f9e55622540dc9b6462b49cebf456820961108901b37a"
  "NikkelM Resources_In_Chaos_Trials 1.1.0 3f1573f5739814ea247959d6414ba47462e84f7b25cd85f87b791d9e96cde6a9"
  "zerp BoonOverflowFix 1.0.2 1912419e752cc62f1dc14719fae2d8ab7ffddd529748ca1af28a4ed99a84147b"
  "zerp MultiDressHelper 1.0.1 05f014af983ceb66d9960eb407e19807b4ce98917c679656a28e145a93135354"
)
THUNDERSTORE_DIR="$DEPS_PARENT/thunderstore-deps"

# thunderstore-deps/<namespace>-<name>-<version> for "namespace name" (e.g. dep_dir NikkelM Cosmetics_API).
dep_dir() {
  local entry ns name version _sha
  for entry in "${THUNDERSTORE_PACKAGES[@]}"; do
    read -r ns name version _sha <<< "$entry"
    if [[ "$ns" == "$1" && "$name" == "$2" ]]; then
      echo "$THUNDERSTORE_DIR/$ns-$name-$version"
      return
    fi
  done
  echo "deps.sh: no Thunderstore package $1/$2" >&2
  return 1
}
