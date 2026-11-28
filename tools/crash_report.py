# /// script
# requires-python = ">=3.14"
# dependencies = [
#     "loguru",
# ]
# ///

"""
Summarise the newest Hades II crash: the macOS crash report (.ips, symbolicated, since the game ships with symbols),
the room being entered (game log), and the tail of the enginepatch log of the run that crashed.

Usage:
    uv run tools/crash_report.py [--frames 15]
"""

import argparse
import json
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

REPORTS = Path.home() / "Library/Logs/DiagnosticReports"
GAME_LOG = Path.home() / "Library/Application Support/Supergiant Games/Hades II/Hades II.log"
ENGINEPATCH_LOGS = Path(__file__).resolve().parent.parent / "enginepatch/logs"


@dataclass
class Frame:
    image: str
    symbol: str
    offset: int


@dataclass
class Crash:
    path: Path
    time: str
    exception: str
    thread: str
    frames: list[Frame]


def newest_report() -> Path | None:
    reports = list(REPORTS.glob("Hades II*.ips")) + list(REPORTS.glob("Retired/Hades II*.ips"))
    return max(reports, key=lambda p: p.stat().st_mtime, default=None)


def parse_report(path: Path) -> Crash:
    header, body = path.read_text().split("\n", 1)
    data = json.loads(body)
    exception = data.get("exception", {})
    indicator = data.get("termination", {}).get("indicator", "")
    thread = data["threads"][data["faultingThread"]]
    images = data["usedImages"]
    frames = [
        Frame(images[f["imageIndex"]].get("name", "?"), f.get("symbol", "?"), f["imageOffset"]) for f in thread["frames"]
    ]
    return Crash(
        path=path,
        time=json.loads(header).get("timestamp", "?"),
        exception=f"{exception.get('type', '?')} {exception.get('signal', '')} {indicator}".strip(),
        thread=thread.get("name") or thread.get("queue") or f"thread {data['faultingThread']}",
        frames=frames,
    )


def game_log_context(lines: int) -> list[str]:
    if not GAME_LOG.exists():
        return []
    text = GAME_LOG.read_text(errors="replace").splitlines()
    rooms = [line for line in text if "World::Begin()" in line]
    errors = [line for line in text if re.search(r"Script error|Lua error|Assert|ModloaderLog_boot", line)]
    return rooms[-3:] + ["…errors:"] + errors[-5:] + ["…last lines:"] + text[-lines:]


def newest_enginepatch_log() -> Path | None:
    logs = [p for p in ENGINEPATCH_LOGS.glob("*.log")]
    return max(logs, key=lambda p: p.stat().st_mtime, default=None)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--frames", type=int, default=15)
    args = parser.parse_args()

    report = newest_report()
    if report is None:
        logger.info("no Hades II crash reports in {}", REPORTS)
    else:
        crash = parse_report(report)
        print(f"== crash report {crash.path}\n{crash.time}  {crash.exception}  ({crash.thread})")
        for frame in crash.frames[: args.frames]:
            print(f"  {frame.image:24} {frame.symbol}  +{frame.offset:#x}")

    print(f"\n== game log {GAME_LOG}")
    for line in game_log_context(8):
        print("  " + line[:220])

    log = newest_enginepatch_log()
    if log is not None:
        print(f"\n== enginepatch log {log}")
        lines = log.read_text(errors="replace").splitlines()
        notable = [line for line in lines if not re.match(r"\s*[\d.]+ items ", line)]
        for line in notable[-12:]:
            print("  " + line)


if __name__ == "__main__":
    main()
