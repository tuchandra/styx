# /// script
# requires-python = ">=3.14"
# dependencies = [
#     "loguru",
# ]
# ///

"""
Put the files from the offline install pass (STAGING/placements.tsv, lines "KIND<TAB>SOURCE<TAB>PATH_IN_CONTENT")
into the game's Content folder, and take them out again.

* add      a new file. Hard-linked from SOURCE (Hades 1 videos, the mod's packages: ~6 GB, so no copies). Refuses to
           replace an existing file.
* replace  a vanilla file edited by sjson hooks. The original is moved to STATE/orig/ and SOURCE is copied in.

Every change is recorded in STATE (added.txt, replaced.txt, added-dirs.txt) as it happens, so revert also undoes a
partial apply.

Usage:
    uv run tools/place_files.py apply PLACEMENTS CONTENT STATE
    uv run tools/place_files.py revert CONTENT STATE
"""

import argparse
import os
import shutil
import sys
from dataclasses import dataclass
from pathlib import Path

from loguru import logger

logger.remove()
logger.add(
    sys.stderr,
    format=lambda r: f"<green>{{time:HH:mm:ss}}</green> | <level>{r['level'].name.lower():8}</level> | <cyan>{{name}}</cyan>:<cyan>{{function}}</cyan>:<cyan>{{line}}</cyan> - {{message}}\n",
)


@dataclass
class Placement:
    kind: str
    source: Path
    rel: str


def read_placements(path: Path) -> list[Placement]:
    out = []
    for line in path.read_text(encoding="utf-8").splitlines():
        kind, source, rel = line.split("\t")
        if kind not in ("add", "replace") or rel.startswith("/") or ".." in Path(rel).parts:
            raise ValueError(f"bad placement: {line}")
        out.append(Placement(kind, Path(source), rel))
    return out


def record(state: Path, name: str, rel: str) -> None:
    with (state / name).open("a", encoding="utf-8") as f:
        f.write(rel + "\n")


def make_parents(content: Path, state: Path, dest: Path) -> None:
    missing = []
    parent = dest.parent
    while not parent.exists():
        missing.append(parent)
        parent = parent.parent
    for d in reversed(missing):
        d.mkdir()
        record(state, "added-dirs.txt", d.relative_to(content).as_posix())


def apply(placements: list[Placement], content: Path, state: Path) -> None:
    clashes = [p.rel for p in placements if p.kind == "add" and (content / p.rel).exists()]
    if clashes:
        raise FileExistsError(f"{len(clashes)} files to add already exist, e.g. {clashes[:5]}")
    missing = [p.rel for p in placements if p.kind == "replace" and not (content / p.rel).is_file()]
    if missing:
        raise FileNotFoundError(f"{len(missing)} files to replace don't exist, e.g. {missing[:5]}")
    state.mkdir(parents=True, exist_ok=True)
    added = replaced = 0
    for p in placements:
        dest = content / p.rel
        if p.kind == "add":
            make_parents(content, state, dest)
            os.link(p.source, dest)
            record(state, "added.txt", p.rel)
            added += 1
        else:
            orig = state / "orig" / p.rel
            orig.parent.mkdir(parents=True, exist_ok=True)
            os.rename(dest, orig)
            record(state, "replaced.txt", p.rel)
            shutil.copyfile(p.source, dest)
            replaced += 1
    logger.info(f"added {added} files (hard links), replaced {replaced} vanilla files")


def read_list(path: Path) -> list[str]:
    return path.read_text(encoding="utf-8").splitlines() if path.exists() else []


def revert(content: Path, state: Path) -> None:
    added = read_list(state / "added.txt")
    for rel in added:
        (content / rel).unlink(missing_ok=True)
    replaced = read_list(state / "replaced.txt")
    for rel in replaced:
        orig = state / "orig" / rel
        if orig.exists():
            os.replace(orig, content / rel)
    for rel in reversed(read_list(state / "added-dirs.txt")):
        d = content / rel
        if d.is_dir() and not any(d.iterdir()):
            d.rmdir()
    for name in ("added.txt", "replaced.txt", "added-dirs.txt"):
        (state / name).unlink(missing_ok=True)
    logger.info(f"removed {len(added)} added files, restored {len(replaced)} vanilla files")


def main() -> None:
    parser = argparse.ArgumentParser()
    sub = parser.add_subparsers(dest="command", required=True)
    a = sub.add_parser("apply")
    a.add_argument("placements", type=Path)
    a.add_argument("content", type=Path)
    a.add_argument("state", type=Path)
    r = sub.add_parser("revert")
    r.add_argument("content", type=Path)
    r.add_argument("state", type=Path)
    args = parser.parse_args()
    if args.command == "apply":
        apply(read_placements(args.placements), args.content, args.state)
    else:
        revert(args.content, args.state)


if __name__ == "__main__":
    main()
