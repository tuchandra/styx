# /// script
# requires-python = ">=3.14"
# dependencies = [
#     "lz4",
# ]
# ///

"""
Describe a Hades II save (e.g. a room checkpoint, ProfileN_Temp.sav) without
the game: run, room, fear, health, weapon and boons. Read-only.

Format (docs/engine-facts.md, "Save files"): "SGB1", Adler-32 of bytes 8.., a
plain header, then an LZ4 block holding the Lua state as luabins.

Usage:
    uv run tools/save_info.py <save.sav> [--json]
"""

import json
import struct
import sys
import zlib
from dataclasses import asdict, dataclass, field
from datetime import datetime
from pathlib import Path

import lz4.block


class Reader:
    def __init__(self, data: bytes, offset: int = 0):
        self.data = data
        self.offset = offset

    def take(self, fmt: str):
        value = struct.unpack_from(fmt, self.data, self.offset)
        self.offset += struct.calcsize(fmt)
        return value[0]

    def string(self) -> str:
        n = self.take("<I")
        value = self.data[self.offset : self.offset + n].decode("utf-8", "replace")
        self.offset += n
        return value


def load_luabins(data: bytes) -> list:
    r = Reader(data, 1)

    def value():
        tag = r.take("<c")
        match tag:
            case b"-":
                return None
            case b"0":
                return False
            case b"1":
                return True
            case b"N":
                return r.take("<d")
            case b"S":
                return r.string()
            case b"T":
                count = r.take("<I") + r.take("<I")
                table = {}
                for _ in range(count):
                    key = value()
                    table[key] = value()
                return table
        raise ValueError(f"unknown luabins tag {tag!r} at {r.offset - 1}")

    values = [value() for _ in range(data[0])]
    if r.offset != len(data):
        raise ValueError(f"luabins: {len(data) - r.offset} trailing bytes")
    return values


@dataclass
class Header:
    checksum_ok: bool
    version: int
    saved_at: datetime
    location: str
    runs: int
    unknown: list[int]
    summary_names: list[str]
    previous_map: str
    next_map: str


@dataclass
class Boon:
    name: str
    slot: str | None
    rarity: str | None
    level: int | None


@dataclass
class SaveInfo:
    path: str
    saved_at: str
    checksum_ok: bool
    run_label: str
    room: str
    previous_room: str
    region: str
    fear_total: int
    fear: dict[str, int]
    health: str
    mana: str
    weapon: str | None
    aspect: str | None
    keepsake: str | None
    boons: list[Boon] = field(default_factory=list)


def read_save(path: Path) -> tuple[Header, dict]:
    data = path.read_bytes()
    if data[:4] != b"SGB1":
        raise ValueError(f"{path}: not an SGB1 save")
    r = Reader(data, 4)
    checksum = r.take("<I")
    version = r.take("<I")
    saved_at = datetime.fromtimestamp(r.take("<Q"))
    location = r.string()
    runs = r.take("<Q")
    unknown = [r.take("<I") for _ in range(3)]
    r.offset += 2  # two flag bytes, both 0 so far
    summary_names = [r.string() for _ in range(r.take("<I"))]
    previous_map, next_map = r.string(), r.string()
    compressed = r.take("<I")
    body = lz4.block.decompress(
        data[r.offset : r.offset + compressed], uncompressed_size=256 * 1024 * 1024
    )
    header = Header(
        checksum_ok=zlib.adler32(data[8:]) == checksum,
        version=version,
        saved_at=saved_at,
        location=location,
        runs=runs,
        unknown=unknown,
        summary_names=summary_names,
        previous_map=previous_map,
        next_map=next_map,
    )
    return header, load_luabins(body)[0]


def describe(path: Path) -> SaveInfo:
    header, state = read_save(path)
    run = state["CurrentRun"]
    hero = run["Hero"]
    traits = list(hero.get("Traits", {}).values())
    by_slot = {t.get("Slot"): t["Name"] for t in traits if t.get("Slot")}
    dev_name = next(
        (n.removeprefix("DevSaveName=") for n in header.summary_names if n.startswith("DevSaveName=")),
        "",
    )
    weapon = next(
        (n for n in header.summary_names if n.startswith("Weapon") and n.count("Weapon") == 1
         and n not in ("WeaponCast", "WeaponSprint", "WeaponBlink") and not n.endswith("Special")),
        None,
    )
    fear = {k.removesuffix("ShrineUpgrade"): int(v) for k, v in state["GameState"]["ShrineUpgrades"].items() if v}
    boons = [
        Boon(t["Name"], t.get("Slot"), t.get("Rarity"), int(t["StackNum"]) if t.get("StackNum") else None)
        for t in traits
        if t.get("Rarity") and "MetaUpgrade" not in t["Name"] and t.get("Slot") not in ("Aspect", "Keepsake")
    ]
    return SaveInfo(
        path=str(path),
        saved_at=header.saved_at.isoformat(timespec="seconds"),
        checksum_ok=header.checksum_ok,
        run_label=dev_name,
        room=header.next_map,
        previous_room=header.previous_map,
        region=header.location,
        fear_total=int(state["GameState"].get("SpentShrinePointsCache", 0)),
        fear=fear,
        health=f"{hero['Health']:.0f}/{hero['MaxHealth']:.0f}",
        mana=f"{hero['Mana']:.0f}/{hero['MaxMana']:.0f}",
        weapon=weapon,
        aspect=by_slot.get("Aspect"),
        keepsake=by_slot.get("Keepsake"),
        boons=boons,
    )


def print_info(info: SaveInfo) -> None:
    print(f"{info.run_label}")
    print(f"  saved     {info.saved_at}  (checksum {'ok' if info.checksum_ok else 'BAD'})")
    print(f"  room      {info.room}  (from {info.previous_room}), {info.region}")
    print(f"  fear      {info.fear_total}: " + ", ".join(f"{k} {v}" for k, v in info.fear.items()))
    print(f"  hero      health {info.health}, mana {info.mana}")
    print(f"  loadout   {info.weapon}, {info.aspect}, keepsake {info.keepsake}")
    print("  boons")
    for b in info.boons:
        level = f" lv{b.level}" if b.level else ""
        print(f"    {b.slot or '-':10} {b.name} ({b.rarity}{level})")


def main() -> None:
    path = Path(sys.argv[1])
    info = describe(path)
    if "--json" in sys.argv:
        print(json.dumps(asdict(info), indent=2))
    else:
        print_info(info)


if __name__ == "__main__":
    main()
