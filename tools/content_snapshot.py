# /// script
# requires-python = ">=3.14"
# dependencies = [
#     "loguru",
# ]
# ///

"""
Record the game's Content folder before `install.sh apply`, and check after `revert` that it's back the way it was.
Scripts/ and Game/ (~160 MB, where apply edits and replaces files) are compared by SHA-256; everything else (~17 GB of
packages and movies, where apply only adds files) by path and size. Modification times aren't compared.

Usage:
    uv run tools/content_snapshot.py take CONTENT SNAPSHOT
    uv run tools/content_snapshot.py compare CONTENT SNAPSHOT
"""

import argparse
import hashlib
import json
import sys
from dataclasses import asdict, dataclass
from pathlib import Path

from loguru import logger

logger.remove()
logger.add(
    sys.stderr,
    format=lambda r: f"<green>{{time:HH:mm:ss}}</green> | <level>{r['level'].name.lower():8}</level> | <cyan>{{name}}</cyan>:<cyan>{{function}}</cyan>:<cyan>{{line}}</cyan> - {{message}}\n",
)

HASHED_TOP_LEVEL = {"Scripts", "Game"}


@dataclass(frozen=True)
class Entry:
    size: int
    sha256: str | None


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as f:
        while chunk := f.read(1 << 20):
            digest.update(chunk)
    return digest.hexdigest()


def take(content: Path) -> dict[str, Entry]:
    entries = {}
    for path in sorted(content.rglob("*")):
        if path.is_symlink() or not path.is_file():
            continue
        rel = path.relative_to(content)
        hashed = rel.parts[0] in HASHED_TOP_LEVEL
        entries[rel.as_posix()] = Entry(path.stat().st_size, sha256(path) if hashed else None)
    return entries


def compare(before: dict[str, Entry], after: dict[str, Entry]) -> list[str]:
    problems = []
    for rel in sorted(before.keys() - after.keys()):
        problems.append(f"missing: {rel}")
    for rel in sorted(after.keys() - before.keys()):
        problems.append(f"left behind: {rel}")
    for rel in sorted(before.keys() & after.keys()):
        if before[rel] != after[rel]:
            problems.append(f"changed: {rel}")
    return problems


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("action", choices=["take", "compare"])
    parser.add_argument("content", type=Path)
    parser.add_argument("snapshot", type=Path)
    args = parser.parse_args()

    current = take(args.content)
    if args.action == "take":
        args.snapshot.write_text(json.dumps({rel: asdict(e) for rel, e in current.items()}))
        logger.info(f"snapshot of {len(current)} files")
        return

    before = {rel: Entry(**e) for rel, e in json.loads(args.snapshot.read_text()).items()}
    problems = compare(before, current)
    for problem in problems[:50]:
        logger.error(problem)
    if len(problems) > 50:
        logger.error(f"... and {len(problems) - 50} more")
    if problems:
        sys.exit(1)
    logger.info(f"Content matches the pre-apply snapshot ({len(current)} files)")


if __name__ == "__main__":
    main()
