# /// script
# requires-python = ">=3.14"
# dependencies = [
#     "loguru",
# ]
# ///

"""
Build a MacShim folder: shim/macshim.lua, the plugins it loads (in dependency order) and virtual files for the text
files plugins read with io (the game's Lua has no io).

ROOT is the absolute path the folder will have in the game (Content/Scripts/MacShim); it defaults to OUT_DIR. Each
PLUGIN_DIR is a Thunderstore package folder (`Namespace-Name-1.2.3`, or `Namespace-Name` with version_number in its
manifest.json).

Usage:
    uv run tools/build_shim.py OUT_DIR --lpeg ../LuLPeg/lulpeg.lua [--root ROOT] PLUGIN_DIR...
"""

import argparse
import json
import re
import shutil
import sys
from dataclasses import dataclass, field
from pathlib import Path

from loguru import logger

logger.remove()
logger.add(
    sys.stderr,
    format=lambda r: f"<green>{{time:HH:mm:ss}}</green> | <level>{r['level'].name.lower():8}</level> | <cyan>{{name}}</cyan>:<cyan>{{function}}</cyan>:<cyan>{{line}}</cyan> - {{message}}\n",
)

SHIM_LUA = Path(__file__).resolve().parent.parent / "shim" / "macshim.lua"
# Not needed at runtime.
SKIP_SUFFIXES = {".png", ".md"}
SKIP_NAMES = {"LICENSE", "manifest.json"}
# Provided by MacShim itself.
NATIVE_DEPS = {"Hell2Modding-Hell2Modding"}


@dataclass
class Plugin:
    source: Path
    guid: str
    version: str
    dependencies: list[str]
    dependency_guids: list[str] = field(default_factory=list)


def strip_version(dep: str) -> str:
    return re.sub(r"-\d+\.\d+\.\d+$", "", dep)


def read_plugin(source: Path) -> Plugin:
    manifest = json.loads((source / "manifest.json").read_text(encoding="utf-8-sig"))
    guid = strip_version(source.name)
    deps = manifest.get("dependencies", [])
    return Plugin(
        source=source,
        guid=guid,
        version=manifest["version_number"],
        dependencies=deps,
        dependency_guids=[strip_version(d) for d in deps],
    )


def load_order(plugins: list[Plugin]) -> list[Plugin]:
    by_guid = {p.guid: p for p in plugins}
    ordered: list[Plugin] = []
    visiting: set[str] = set()

    def visit(p: Plugin) -> None:
        if p in ordered:
            return
        if p.guid in visiting:
            raise ValueError(f"dependency cycle at {p.guid}")
        visiting.add(p.guid)
        for dep in p.dependency_guids:
            if dep in by_guid:
                visit(by_guid[dep])
            elif dep not in NATIVE_DEPS:
                logger.warning(f"{p.guid} depends on {dep}, which isn't being built")
        visiting.discard(p.guid)
        ordered.append(p)

    for p in sorted(plugins, key=lambda p: p.guid):
        visit(p)
    return ordered


def lua_long_string(text: str) -> str:
    level = 0
    while f"]{'=' * level}]" in text:
        level += 1
    eq = "=" * level
    # A newline right after the opening bracket is dropped by Lua, so add one.
    return f"[{eq}[\n{text}]{eq}]"


def lua_quote(text: str) -> str:
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'


def build(out_dir: Path, root: str, lpeg: Path, plugin_dirs: list[Path]) -> None:
    plugins = load_order([read_plugin(d) for d in plugin_dirs])
    if out_dir.exists():
        shutil.rmtree(out_dir)
    (out_dir / "vfs").mkdir(parents=True)
    shutil.copy2(SHIM_LUA, out_dir / "macshim.lua")
    shutil.copy2(lpeg, out_dir / "lulpeg.lua")

    vfs: dict[str, str] = {}
    entries = []
    for p in plugins:
        dest = out_dir / "plugins" / p.guid
        for src in sorted(p.source.rglob("*")):
            if src.is_dir() or src.suffix in SKIP_SUFFIXES or src.name in SKIP_NAMES:
                continue
            rel = src.relative_to(p.source)
            (dest / rel).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src, dest / rel)
            if src.suffix != ".lua":
                name = f"{len(vfs):04d}.lua"
                text = src.read_bytes().decode("utf-8-sig")
                (out_dir / "vfs" / name).write_text(f"return {lua_long_string(text)}\n", encoding="utf-8")
                vfs[f"{root}/plugins/{p.guid}/{rel.as_posix()}"] = name
        if not (dest / "main.lua").exists():
            logger.warning(f"{p.guid} has no main.lua; it won't run")
        deps = ", ".join(lua_quote(d) for d in p.dependencies)
        entries.append(
            f"\t{{ guid = {lua_quote(p.guid)}, version = {lua_quote(p.version)}, folder = {lua_quote(p.guid)}, "
            f"dependencies = {{ {deps} }} }},"
        )
        logger.info(f"{p.guid} {p.version}")

    (out_dir / "plugins.lua").write_text("return {\n" + "\n".join(entries) + "\n}\n", encoding="utf-8")
    index = "\n".join(f"\t[{lua_quote(path)}] = {lua_quote(name)}," for path, name in vfs.items())
    (out_dir / "vfs_index.lua").write_text("return {\n" + index + "\n}\n", encoding="utf-8")
    logger.info(f"{out_dir}: {len(plugins)} plugins, {len(vfs)} virtual files, root {root}")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("out_dir", type=Path)
    parser.add_argument("plugin_dirs", type=Path, nargs="+")
    parser.add_argument("--root")
    parser.add_argument("--lpeg", type=Path, required=True, help="LuLPeg's single-file lulpeg.lua")
    args = parser.parse_args()
    out_dir = args.out_dir.resolve()
    build(out_dir, args.root or str(out_dir), args.lpeg, args.plugin_dirs)


if __name__ == "__main__":
    main()
