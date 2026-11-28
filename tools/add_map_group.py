# /// script
# requires-python = ">=3.14"
# dependencies = []
# ///

"""
Insert a MapGroups entry (package name -> map name pattern) into Hades II's MapGroups.sjson as text,
so the rest of the vanilla file (including any BOM) stays byte-identical.

Usage:
    uv run tools/add_map_group.py <MapGroups.sjson> <PackageName> <MapPattern>
"""

import sys
from pathlib import Path

BOM = b"\xef\xbb\xbf"
HEADER = b"MapGroups =\n\t[\n"


def main() -> None:
    path, package, pattern = Path(sys.argv[1]), sys.argv[2], sys.argv[3]
    raw = path.read_bytes()
    if f'Name = "{package}"'.encode() in raw:
        raise SystemExit(f"{path}: already has a group named {package}")
    newline = b"\r\n" if b"\r\n" in raw[:200] else b"\n"
    header = HEADER.replace(b"\n", newline)
    at = raw.index(header) + len(header)
    lines = [
        "\t\t{",
        f'\t\t\tName = "{package}"',
        "\t\t\tMaps = [",
        "\t\t\t\t{",
        f'\t\t\t\t\tName = "{pattern}"',
        "\t\t\t\t}",
        "\t\t\t]",
        "\t\t}",
    ]
    entry = newline.join(line.encode() for line in lines) + newline
    path.write_bytes(raw[:at] + entry + raw[at:])
    print(f"{path}: added MapGroup {package} for {pattern} (bom={raw.startswith(BOM)})")


main()
