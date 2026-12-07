# /// script
# requires-python = ">=3.14"
# dependencies = [
#     "loguru",
#     "lz4",
# ]
# ///

"""
Practice registry: keep room checkpoints and replay them in the practice slot (Profile4).

A checkpoint (ProfileN_Temp.sav) is written on entering almost every room. `keep` copies one
into the registry; `load` puts one into the practice slot so picking Profile4 resumes that room.
The practice slot resumes a checkpoint only if it is newer than the slot's main save
(docs/pitfalls.md, "A checkpoint resumes only if it's newer than the main save"), so `load`
re-stamps the copy's save time when needed.

Usage:
    uv run tools/practice.py keep [note] [--slot ProfileN] [--previous] [--from FILE]
    uv run tools/practice.py list
    uv run tools/practice.py load <number|name> [--quit] [--no-launch]
"""

import argparse
import hashlib
import json
import shutil
import struct
import subprocess
import sys
import time
import zlib
from dataclasses import asdict, dataclass
from datetime import datetime
from pathlib import Path

from loguru import logger

from save_info import describe

logger.remove()
logger.add(
    sys.stderr,
    format=lambda r: f"<green>{{time:HH:mm:ss}}</green> | <level>{r['level'].name.lower():8}</level> | <cyan>{{name}}</cyan>:<cyan>{{function}}</cyan>:<cyan>{{line}}</cyan> - {{message}}\n",
)

REPO = Path(__file__).resolve().parent.parent
SAVES = Path.home() / "Library/Application Support/Supergiant Games/Hades II"
REGISTRY = Path.home() / "Library/Application Support/ZagreusJourneyMac/checkpoints"
BACKUPS = REPO.parent / "save-backups"
PRACTICE_SLOT = "Profile4"
VALID_FLAG = b"SGB1\x12\x00\x00\x00\x01"
TIMESTAMP_OFFSET = 12  # after "SGB1", the Adler-32 and the version


@dataclass
class Entry:
    name: str
    note: str
    kept_at: str
    source: str
    sha256: str
    info: dict

    @property
    def path(self) -> Path:
        return REGISTRY / self.name / "checkpoint.sav"


def game_running() -> bool:
    return subprocess.run(["pgrep", "-x", "Hades II"], capture_output=True).returncode == 0


def active_profile() -> str:
    data = (SAVES / "activeProfile").read_bytes()
    n = struct.unpack_from("<I", data, 4)[0]
    return data[8 : 8 + n].decode()


def save_time(path: Path) -> int:
    return struct.unpack_from("<Q", path.read_bytes(), TIMESTAMP_OFFSET)[0]


def restamped(data: bytes, timestamp: int) -> bytes:
    body = bytearray(data)
    struct.pack_into("<Q", body, TIMESTAMP_OFFSET, timestamp)
    struct.pack_into("<I", body, 4, zlib.adler32(bytes(body[8:])))
    return bytes(body)


def load_entries() -> list[Entry]:
    entries = []
    for meta in sorted(REGISTRY.glob("*/entry.json")):
        entries.append(Entry(**json.loads(meta.read_text())))
    for sav in sorted(REGISTRY.glob("*/checkpoint.sav")):
        if not (sav.parent / "entry.json").exists():
            entries.append(write_entry(sav.parent.name, sav, note="", source="(adopted)"))
    return sorted(entries, key=lambda e: e.info["saved_at"])


def write_entry(name: str, sav: Path, note: str, source: str) -> Entry:
    entry = Entry(
        name=name,
        note=note,
        kept_at=datetime.now().isoformat(timespec="seconds"),
        source=source,
        sha256=hashlib.sha256(sav.read_bytes()).hexdigest(),
        info=asdict(describe(sav)),
    )
    (sav.parent / "entry.json").write_text(json.dumps(asdict(entry), indent=2))
    return entry


def short_label(info: dict) -> str:
    # "Run 451, Depth 14, F_Boss02, BossHecate02 (DreamPointsDrop)" -> "Run 451, Depth 14, F_Boss02, BossHecate02"
    return info["run_label"].split(" (")[0]


def cmd_keep(args) -> None:
    if args.from_file:
        source = Path(args.from_file)
    else:
        slot = args.slot or active_profile()
        source = SAVES / f"{slot}_Temp.sav{'.bak' if args.previous else ''}"
    data = source.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    for e in load_entries():
        if e.sha256 == digest:
            logger.info(f"already kept as {e.name}")
            return
    info = describe(source)
    stamp = datetime.fromisoformat(info.saved_at).strftime("%Y%m%d-%H%M%S")
    name = f"{stamp}-{info.room}"
    folder = REGISTRY / name
    folder.mkdir(parents=True, exist_ok=False)
    shutil.copy2(source, folder / "checkpoint.sav")
    entry = write_entry(name, folder / "checkpoint.sav", note=" ".join(args.note), source=str(source))
    logger.info(f"kept {name}: {short_label(entry.info)}, fear {entry.info['fear_total']}, health {entry.info['health']}")


def cmd_list(args) -> None:
    for i, e in enumerate(load_entries(), 1):
        info = e.info
        print(f"{i:3}  {e.name}")
        print(f"     {short_label(info)}  |  fear {info['fear_total']}  |  health {info['health']}  |  {info['aspect']}")
        if e.note:
            print(f"     note: {e.note}")


def find_entry(key: str) -> Entry:
    entries = load_entries()
    if key.isdigit():
        return entries[int(key) - 1]
    matches = [e for e in entries if e.name.startswith(key)]
    if len(matches) != 1:
        raise SystemExit(f"'{key}' matches {len(matches)} entries; use the number from `list`")
    return matches[0]


def cmd_load(args) -> None:
    entry = find_entry(args.entry)
    if game_running():
        if not args.quit:
            raise SystemExit("Hades II is running: quit it first, or pass --quit")
        subprocess.run([REPO / "tools/launch.sh", "quit"], check=True)
        while game_running():
            time.sleep(0.5)

    main = SAVES / f"{PRACTICE_SLOT}.sav"
    if not main.exists():
        raise SystemExit(f"{main} is missing: the practice slot needs a profile")
    backup = BACKUPS / f"hades2-{datetime.now():%Y%m%d-%H%M%S}-practice-load"
    shutil.copytree(SAVES, backup, symlinks=True)
    logger.info(f"backed up saves to {backup}")

    data = entry.path.read_bytes()
    if save_time(entry.path) <= save_time(main):
        data = restamped(data, max(int(time.time()), save_time(main) + 1))
        logger.info("re-stamped the checkpoint newer than the slot's main save")
    (SAVES / f"{PRACTICE_SLOT}_Temp.sav").write_bytes(data)
    (SAVES / f"{PRACTICE_SLOT}.v.sav").write_bytes(VALID_FLAG)

    settings = SAVES / f"{PRACTICE_SLOT}.sjson"
    if settings.exists():
        lines = settings.read_bytes().split(b"\n")
        kept = [line for line in lines if b"ValidCheckpoint" not in line]
        if len(kept) != len(lines):
            settings.write_bytes(b"\n".join(kept))
            logger.info(f"removed ValidCheckpoint from {settings.name}")

    logger.info(f"{PRACTICE_SLOT} now resumes {entry.name}: {short_label(entry.info)}")
    if not args.no_launch:
        subprocess.run([REPO / "play.sh"], check=True)
        logger.info(f"game is at the main menu: pick PLAY → {PRACTICE_SLOT}")


def main() -> None:
    parser = argparse.ArgumentParser(description="Keep room checkpoints and replay them in the practice slot.")
    sub = parser.add_subparsers(dest="command", required=True)

    keep = sub.add_parser("keep", help="copy a room checkpoint into the registry")
    keep.add_argument("note", nargs="*")
    keep.add_argument("--slot", help="profile to take it from (default: the active profile)")
    keep.add_argument("--previous", action="store_true", help="take the previous room's checkpoint (_Temp.sav.bak)")
    keep.add_argument("--from", dest="from_file", help="take it from a file, e.g. in save-backups")
    keep.set_defaults(func=cmd_keep)

    sub.add_parser("list", help="list kept checkpoints").set_defaults(func=cmd_list)

    load = sub.add_parser("load", help=f"put a kept checkpoint into {PRACTICE_SLOT} and launch")
    load.add_argument("entry", help="number from `list`, or a name prefix")
    load.add_argument("--quit", action="store_true", help="quit the game first if it's running")
    load.add_argument("--no-launch", action="store_true")
    load.set_defaults(func=cmd_load)

    args = parser.parse_args()
    logger.info(f"practice.py {' '.join(sys.argv[1:])}: started")
    args.func(args)


if __name__ == "__main__":
    main()
