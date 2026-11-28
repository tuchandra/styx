# /// script
# requires-python = ">=3.14"
# dependencies = [
#     "loguru",
# ]
# ///

"""
Classify the names a mod map (.thing_bin) references: defined in Hades II, only in Hades 1, or unknown.

Usage:
    uv run tools/analyze_map.py A_Combat01
"""

import re
import sys
from dataclasses import dataclass, field
from pathlib import Path

from loguru import logger

import sjson
from paths import H1_CONTENT, H2_VANILLA_GAME, MOD_DATA

logger.remove()
logger.add(
    sys.stderr,
    format=lambda r: f"<green>{{time:HH:mm:ss}}</green> | <level>{r['level'].name.lower():8}</level> | <cyan>{{name}}</cyan>:<cyan>{{function}}</cyan>:<cyan>{{line}}</cyan> - {{message}}\n",
)


@dataclass
class ObstacleIndex:
    # obstacle name -> file stem it was defined in
    by_name: dict[str, str] = field(default_factory=dict)


def index_obstacles(game_dir: Path) -> ObstacleIndex:
    index = ObstacleIndex()
    for path in sorted((game_dir / "Obstacles").glob("*.sjson")):
        data = sjson.load(path)
        for entry in data.get("Obstacles", []):
            index.by_name.setdefault(entry["Name"], path.stem)
    logger.info(f"{game_dir}: {len(index.by_name)} obstacles")
    return index


def map_strings(path: Path) -> set[str]:
    raw = path.read_bytes()
    return {m.decode() for m in re.findall(rb"[A-Za-z_][A-Za-z0-9_]{3,}", raw)}


def main() -> None:
    map_name = sys.argv[1]
    names = map_strings(MOD_DATA / "Maps/bin" / f"{map_name}.thing_bin")
    h2 = index_obstacles(H2_VANILLA_GAME)
    h1 = index_obstacles(H1_CONTENT / "Game")

    in_h2 = sorted(n for n in names if n in h2.by_name)
    only_h1 = sorted(n for n in names if n not in h2.by_name and n in h1.by_name)
    unknown = sorted(n for n in names if n not in h2.by_name and n not in h1.by_name)

    print(f"\n{map_name}: {len(names)} distinct strings")
    print(f"\nDefined in Hades II ({len(in_h2)}):")
    for n in in_h2:
        print(f"  {n}  [{h2.by_name[n]}]")
    print(f"\nOnly in Hades 1 ({len(only_h1)}):")
    for n in only_h1:
        print(f"  {n}  [{h1.by_name[n]}]")
    print(f"\nNot an obstacle in either ({len(unknown)}) - group names, ids, binary noise, or mod-added:")
    print("  " + " ".join(unknown))


main()
