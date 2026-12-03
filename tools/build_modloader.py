# /// script
# requires-python = ">=3.14"
# dependencies = [
#     "loguru",
# ]
# ///

"""
Build a Modloader folder: modloader/modloader.lua, the plugins it loads (in dependency order) and virtual files for the text
files plugins read with io (the game's Lua has no io).

ROOT is the absolute path the folder will have in the game (Content/Scripts/Modloader); it defaults to OUT_DIR. Each
PLUGIN_DIR is one of:
  * a Thunderstore package folder (`Namespace-Name-1.2.3` with manifest.json), with its Lua either at the top level or
    in `plugins/`, and optional data files in `plugins_data/`
  * a mod repo with thunderstore.toml (Lua in `src/`, data in `data/`, as Zagreus' Journey's build copies them)

From the offline passes (tools/offline.lua):
  --vfs-list FILE       lines "VIRTUAL_PATH<TAB>SOURCE_PATH": extra text files served as virtual files
  --exists-list FILE    lines "VIRTUAL_PATH": files that exist in the install, for rom.path.exists and io.open
  --config-values FILE  config_values.lua, the plugins' saved config
  --extra FILE          another file to put in the folder as-is (package_overrides.tsv, decoded_index.lua)
  --decoded-dir DIR     saved sjson decodes (decoded/NNNN.lua) for Modloader's decode cache

Usage:
    uv run tools/build_modloader.py OUT_DIR --lpeg ../LuLPeg/lulpeg.lua [--root ROOT] [--vfs-list FILE]
        [--exists-list FILE] [--config-values FILE] [--extra FILE]... [--decoded-dir DIR] PLUGIN_DIR...
"""

import argparse
import json
import re
import shutil
import sys
import tomllib
from dataclasses import dataclass, field
from pathlib import Path

from loguru import logger

logger.remove()
logger.add(
    sys.stderr,
    format=lambda r: f"<green>{{time:HH:mm:ss}}</green> | <level>{r['level'].name.lower():8}</level> | <cyan>{{name}}</cyan>:<cyan>{{function}}</cyan>:<cyan>{{line}}</cyan> - {{message}}\n",
)

MODLOADER_LUA = Path(__file__).resolve().parent.parent / "modloader" / "modloader.lua"
DEBUG_SWITCHES_LUA = MODLOADER_LUA.with_name("debug_switches.lua")
# Not needed at runtime.
SKIP_SUFFIXES = {".png", ".md"}
SKIP_NAMES = {"LICENSE", "manifest.json"}
# Provided by Modloader itself.
NATIVE_DEPS = {"Hell2Modding-Hell2Modding"}


@dataclass
class Plugin:
    source: Path
    data: Path | None
    guid: str
    version: str
    dependencies: list[str]
    dependency_guids: list[str] = field(default_factory=list)


def strip_version(dep: str) -> str:
    return re.sub(r"-\d+\.\d+\.\d+$", "", dep)


def read_plugin(folder: Path) -> Plugin:
    folder = folder.resolve()
    if (folder / "thunderstore.toml").exists():
        package = tomllib.loads((folder / "thunderstore.toml").read_text(encoding="utf-8"))["package"]
        guid = f"{package['namespace']}-{package['name']}"
        version = package["versionNumber"]
        deps = [f"{name}-{ver}" for name, ver in package.get("dependencies", {}).items()]
        source, data = folder / "src", folder / "data"
    else:
        manifest = json.loads((folder / "manifest.json").read_text(encoding="utf-8-sig"))
        guid = strip_version(folder.name)
        version = manifest["version_number"]
        deps = manifest.get("dependencies", [])
        source = folder / "plugins" if (folder / "plugins").is_dir() else folder
        data = folder / "plugins_data"
    return Plugin(
        source=source,
        data=data if data.is_dir() else None,
        guid=guid,
        version=version,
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


def add_virtual_file(out_dir: Path, vfs: dict[str, str], virtual_path: str, source: Path) -> None:
    name = f"{len(vfs):04d}.lua"
    text = source.read_bytes().decode("utf-8-sig")
    (out_dir / "vfs" / name).write_text(f"return {lua_long_string(text)}\n", encoding="utf-8")
    vfs[virtual_path] = name


def build(
    out_dir: Path,
    root: str,
    lpeg: Path,
    plugin_dirs: list[Path],
    vfs_list: Path | None,
    exists_list: Path | None,
    config_values: Path | None,
    extras: list[Path],
    decoded_dir: Path | None,
) -> None:
    plugins = load_order([read_plugin(d) for d in plugin_dirs])
    if out_dir.exists():
        shutil.rmtree(out_dir)
    (out_dir / "vfs").mkdir(parents=True)
    shutil.copy2(MODLOADER_LUA, out_dir / "modloader.lua")
    shutil.copy2(DEBUG_SWITCHES_LUA, out_dir / "debug_switches.lua")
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
                add_virtual_file(out_dir, vfs, f"{root}/plugins/{p.guid}/{rel.as_posix()}", src)
        if not (dest / "main.lua").exists():
            logger.warning(f"{p.guid} has no main.lua; it won't run")
        deps = ", ".join(lua_quote(d) for d in p.dependencies)
        entries.append(
            f"\t{{ guid = {lua_quote(p.guid)}, version = {lua_quote(p.version)}, folder = {lua_quote(p.guid)}, "
            f"dependencies = {{ {deps} }} }},"
        )
        logger.info(f"{p.guid} {p.version}")

    if vfs_list is not None:
        for line in vfs_list.read_text(encoding="utf-8").splitlines():
            virtual_path, source = line.split("\t")
            add_virtual_file(out_dir, vfs, virtual_path, Path(source))

    exists: list[str] = []
    if exists_list is not None:
        exists = [line for line in exists_list.read_text(encoding="utf-8").splitlines() if line]
    if config_values is not None:
        shutil.copy2(config_values, out_dir / "config_values.lua")
    for extra in extras:
        shutil.copy2(extra, out_dir / extra.name)
    if decoded_dir is not None:
        shutil.copytree(decoded_dir, out_dir / "decoded")

    (out_dir / "plugins.lua").write_text("return {\n" + "\n".join(entries) + "\n}\n", encoding="utf-8")
    index = "\n".join(f"\t[{lua_quote(path)}] = {lua_quote(name)}," for path, name in vfs.items())
    (out_dir / "vfs_index.lua").write_text("return {\n" + index + "\n}\n", encoding="utf-8")
    exists_lua = "\n".join(f"\t{lua_quote(path)}," for path in exists)
    (out_dir / "exists_index.lua").write_text("return {\n" + exists_lua + "\n}\n", encoding="utf-8")
    # Only the desktop passes use this: where each plugin's plugins_data files really are.
    data = "\n".join(f"\t[{lua_quote(p.guid)}] = {lua_quote(str(p.data))}," for p in plugins if p.data)
    (out_dir / "plugin_data_sources.lua").write_text("return {\n" + data + "\n}\n", encoding="utf-8")
    logger.info(f"{out_dir}: {len(plugins)} plugins, {len(vfs)} virtual files, {len(exists)} existing files, root {root}")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("out_dir", type=Path)
    parser.add_argument("plugin_dirs", type=Path, nargs="+")
    parser.add_argument("--root")
    parser.add_argument("--lpeg", type=Path, required=True, help="LuLPeg's single-file lulpeg.lua")
    parser.add_argument("--vfs-list", type=Path)
    parser.add_argument("--exists-list", type=Path)
    parser.add_argument("--config-values", type=Path)
    parser.add_argument("--extra", type=Path, action="append", default=[])
    parser.add_argument("--decoded-dir", type=Path)
    args = parser.parse_args()
    out_dir = args.out_dir.resolve()
    build(
        out_dir,
        args.root or str(out_dir),
        args.lpeg,
        args.plugin_dirs,
        args.vfs_list,
        args.exists_list,
        args.config_values,
        args.extra,
        args.decoded_dir,
    )


if __name__ == "__main__":
    main()
