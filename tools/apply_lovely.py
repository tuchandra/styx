# /// script
# requires-python = ">=3.14"
# dependencies = [
#     "loguru",
# ]
# ///

"""
Apply lovely pattern patches (the `lovely/*.toml` files mods ship) to game scripts on disk, the way Hell2Modding's
lovely-lib does as the engine loads them (../lovely-lib, commit 19f5a98, crates/lovely-lib/src/patch/pattern.rs):

* each pattern line is trimmed and matched with wildcards (`*`, `?`) against consecutive trimmed source lines
* `match_indent` prefixes every payload line with the first matched line's leading spaces/tabs
* `before`/`after` insert the payload around the match, `at` replaces it; `times` caps the number of matches
* `{{lovely:name}}` in a payload is replaced by the file's `[vars]` value

One difference: payload lines get the target file's own line ending, so CRLF files stay CRLF.
Fails if a patch matches fewer times than `times` asks for (lovely only warns).

Usage:
    uv run tools/apply_lovely.py SCRIPTS_DIR TOML...
"""

import argparse
import re
import sys
import tomllib
from dataclasses import dataclass
from pathlib import Path

from loguru import logger

logger.remove()
logger.add(
    sys.stderr,
    format=lambda r: f"<green>{{time:HH:mm:ss}}</green> | <level>{r['level'].name.lower():8}</level> | <cyan>{{name}}</cyan>:<cyan>{{function}}</cyan>:<cyan>{{line}}</cyan> - {{message}}\n",
)


@dataclass
class PatternPatch:
    source: Path
    target: str
    pattern: str
    position: str
    payload: str
    match_indent: bool
    times: int | None
    priority: int


def wildmatch(pattern: str) -> re.Pattern[str]:
    parts = (".*" if c == "*" else "." if c == "?" else re.escape(c) for c in pattern)
    return re.compile("".join(parts), re.DOTALL)


def read_patches(toml: Path) -> list[PatternPatch]:
    data = tomllib.loads(toml.read_text(encoding="utf-8"))
    variables = data.get("vars", {})
    patches = []
    for entry in data.get("patches", []):
        if "pattern" not in entry:
            raise ValueError(f"{toml}: only pattern patches are supported, got {list(entry)}")
        p = entry["pattern"]
        payload = p["payload"]
        for name, value in variables.items():
            payload = payload.replace(f"{{{{lovely:{name}}}}}", value)
        patches.append(
            PatternPatch(
                source=toml,
                target=p["target"],
                pattern=p["pattern"],
                position=p["position"],
                payload=payload,
                match_indent=p.get("match_indent", False),
                times=p.get("times"),
                priority=data.get("manifest", {}).get("priority", 0),
            )
        )
    return patches


def apply(patch: PatternPatch, lines: list[str], eol: str) -> int:
    """Patch `lines` (each with its line ending) in place; return the number of matches applied."""
    wm = [wildmatch(x.strip()) for x in patch.pattern.splitlines()]
    if not wm:
        raise ValueError(f"{patch.source}: empty pattern")
    matches: list[tuple[int, str]] = []
    i = 0
    while i + len(wm) <= len(lines):
        if all(w.fullmatch(src.strip()) for src, w in zip(lines[i : i + len(wm)], wm)):
            indent = re.match(r"[ \t]*", lines[i]).group(0) if patch.match_indent else ""
            matches.append((i, indent))
            i += len(wm)
        else:
            i += 1
    if patch.times is not None:
        if len(matches) < patch.times:
            raise ValueError(
                f"{patch.source.name}: pattern on {patch.target} matched {len(matches)} times, wanted {patch.times}:\n"
                f"{patch.pattern}"
            )
        matches = matches[: patch.times]

    delta = 0
    for index, indent in matches:
        start = index + delta
        payload = [indent + line + eol for line in patch.payload.split("\n")]
        if patch.payload.endswith("\n"):
            payload.pop()
        match patch.position:
            case "before":
                lines[start:start] = payload
            case "after":
                lines[start + len(wm) : start + len(wm)] = payload
            case "at":
                lines[start : start + len(wm)] = payload
                delta -= len(wm)
            case other:
                raise ValueError(f"{patch.source}: unknown position {other}")
        delta += len(payload)
    return len(matches)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("scripts_dir", type=Path)
    parser.add_argument("tomls", type=Path, nargs="+")
    args = parser.parse_args()

    patches = [p for toml in args.tomls for p in read_patches(toml)]
    # lovely sorts patches by manifest priority; within a priority, file order.
    patches.sort(key=lambda p: p.priority)
    for target in sorted({p.target for p in patches}):
        path = args.scripts_dir / target
        raw = path.read_bytes()
        bom = raw.startswith(b"\xef\xbb\xbf")
        text = raw[3 if bom else 0 :].decode("utf-8")
        eol = "\r\n" if "\r\n" in text else "\n"
        lines = text.splitlines(keepends=True)
        if lines and not lines[-1].endswith(("\n", "\r")):
            lines[-1] += eol
            trailing = False
        else:
            trailing = True
        for patch in (p for p in patches if p.target == target):
            n = apply(patch, lines, eol)
            logger.info(f"{target}: {patch.source.parent.parent.name}/{patch.source.name} {patch.position} x{n}")
        out = "".join(lines)
        if not trailing:
            out = out[: -len(eol)]
        path.write_bytes((b"\xef\xbb\xbf" if bom else b"") + out.encode("utf-8"))


if __name__ == "__main__":
    main()
