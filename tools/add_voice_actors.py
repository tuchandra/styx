# /// script
# requires-python = ">=3.14"
# dependencies = [
#     "loguru",
# ]
# ///

"""
Add the mod's voice banks to the Actors list of Hades II's Game/Audio.sjson, so that
sgg::AudioManager::LoadVoiceBank accepts them. The engine only loads a voice bank whose name exactly matches an
actor; Hell2Modding removes that check instead (patch_LoadVoiceBank_actor_check). Each new actor reuses the GUID of
the character it voices (Modsnikkelmhadesbiomeszeus -> Zeus), or Default's.

The voice banks come from the VO .fsb files in the build's placements.tsv. Names that are already actors, or
<Actor>Field (the engine accepts those: ZagreusField and MelinoeField load without an entry), are left alone.
The rest of the file stays byte-identical (CRLF, no BOM).

Usage:
    uv run tools/add_voice_actors.py <vanilla Audio.sjson> <placements.tsv> <out Audio.sjson>
"""

import re
import sys
from dataclasses import dataclass
from pathlib import Path

from loguru import logger

logger.remove()
logger.add(
    sys.stderr,
    format=lambda r: f"<green>{{time:HH:mm:ss}}</green> | <level>{r['level'].name.lower():8}</level> | <cyan>{{name}}</cyan>:<cyan>{{function}}</cyan>:<cyan>{{line}}</cyan> - {{message}}\n",
)

MOD_PREFIX = "modsnikkelmhadesbiomes"
ACTORS_START = b"  Actors = ["


@dataclass
class Actor:
    name: str
    guid: str


def read_actors(raw: bytes) -> list[Actor]:
    section = raw[raw.index(ACTORS_START) :].decode()
    return [Actor(m[1], m[2]) for m in re.finditer(r'Name = "([^"]+)"\s+GUID = "([^"]+)"', section)]


def voice_banks(placements: Path) -> list[str]:
    names = []
    for line in placements.read_text(encoding="utf-8").splitlines():
        rel = line.split("\t")[2]
        if rel.startswith("Audio/Desktop/VO/") and rel.endswith(".fsb"):
            names.append(Path(rel).stem)
    return sorted(set(names))


def character_of(bank: str) -> str:
    name = bank.lower().removeprefix(MOD_PREFIX)
    for suffix in ("home", "field"):
        name = name.removesuffix(suffix)
    return name


def main() -> None:
    vanilla, placements, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    raw = vanilla.read_bytes()
    newline = b"\r\n" if b"\r\n" in raw[:200] else b"\n"
    actors = read_actors(raw)
    by_lower = {a.name.lower(): a for a in actors}
    names = {a.name for a in actors}

    added: list[Actor] = []
    for bank in voice_banks(placements):
        if bank in names or (bank.endswith("Field") and bank.removesuffix("Field") in names):
            continue
        voiced = by_lower.get(character_of(bank), by_lower["default"])
        added.append(Actor(bank, voiced.guid))
        logger.info(f"{bank}: GUID of {voiced.name}")

    # The Actors list ends with the first "  ]" line after its start.
    end = raw.index(newline + b"  ]", raw.index(ACTORS_START))
    entry_lines = []
    for a in added:
        entry_lines += ["    {", f'      Name = "{a.name}"', f'      GUID = "{a.guid}"', "    }"]
    entries = b"".join(newline + line.encode() for line in entry_lines)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(raw[:end] + entries + raw[end:])
    logger.info(f"{out}: added {len(added)} actors to {len(actors)}")


if __name__ == "__main__":
    main()
