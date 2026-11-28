from pathlib import Path

STEAM = Path.home() / "Library/Application Support/Steam/steamapps/common"
H2_CONTENT = STEAM / "Hades II/Hades II.app/Contents/Resources/Content"
H1_CONTENT = STEAM / "Hades/Game.macOS.app/Contents/Resources/Content"
SPIKE = Path(__file__).resolve().parent.parent
MOD = SPIKE.parent / "Hades-II-HadesBiomes"
MOD_DATA = MOD / "data/Content"
H2_VANILLA_GAME = SPIKE.parent / "hades2-mac-mods/vanilla-backup/Game"
