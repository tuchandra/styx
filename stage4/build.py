# /// script
# requires-python = ">=3.14"
# dependencies = [
#     "loguru",
# ]
# ///

"""
Build stage 4's sjson files: the Wretched Thug (HeavyMelee) unit, weapon, projectile and animations, copied from
Hades 1 with the same edits Zagreus' Journey applies at load time.

Usage:
    uv run stage4/build.py OUT_DIR
"""

import copy
import sys
from dataclasses import dataclass, field
from pathlib import Path

from loguru import logger

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import sjson  # noqa: E402
from paths import H1_CONTENT  # noqa: E402

logger.remove()
logger.add(
    sys.stderr,
    format=lambda r: f"<green>{{time:HH:mm:ss}}</green> | <level>{r['level'].name.lower():8}</level> | <cyan>{{name}}</cyan>:<cyan>{{function}}</cyan>:<cyan>{{line}}</cyan> - {{message}}\n",
)


@dataclass
class EntryFile:
    source: Path
    list_key: str
    out_name: str
    # None copies every entry.
    names: list[str] | None
    # Entry name -> keys to set (nested dicts merge; None deletes the key).
    overrides: dict[str, dict] = field(default_factory=dict)


FILES = [
    EntryFile(
        source=H1_CONTENT / "Game/Units/Enemies.sjson",
        list_key="Units",
        out_name="Units/ZZMacPortSpikeThug.sjson",
        names=["BaseThug", "HeavyMelee"],
        overrides={
            # Same as the mod's Enemies.sjson.lua. Hades 1's BaseThug has no InheritFrom.
            "BaseThug": {
                "InheritFrom": "1_BaseEnemy",
                "DefaultAngle": sjson.Bare("0"),
                # Hades 1's BaseCollisionWeapon inherits 1_BaseTrapWeapon, which Hades II lacks. Not needed to fight.
                "CollisionWeapon": None,
                "CollisionWeaponRequiredVelocity": None,
                "CollisionDamagePerVelocity": None,
            },
        },
    ),
    EntryFile(
        source=H1_CONTENT / "Game/Weapons/EnemyWeapons.sjson",
        list_key="Weapons",
        out_name="Weapons/ZZMacPortSpikeThug.sjson",
        names=["HeavyMelee"],
        # The mod copies ClipSize into NumProjectiles; HeavyMelee already sets both.
    ),
    EntryFile(
        source=H1_CONTENT / "Game/Projectiles/EnemyProjectiles.sjson",
        list_key="Projectiles",
        out_name="Projectiles/ZZMacPortSpikeThug.sjson",
        names=["HeavyMelee"],
    ),
    EntryFile(
        source=H1_CONTENT / "Game/Animations/CharacterAnim_Enemies_WretchThug.sjson",
        list_key="Animations",
        out_name="Animations/ZZMacPortSpikeThug.sjson",
        names=None,
        # Same as the mod's RequiredFileData.lua fixes for this file.
        overrides={
            "EnemyActivationWretchThugFade": {"ChainTo": "EnemyWretchThugIdle"},
            "EnemyWretchThugDeath": {"SortMode": "Isometric"},
        },
    ),
]


def apply_overrides(entry: dict, overrides: dict) -> None:
    for key, value in overrides.items():
        if value is None:
            entry.pop(key, None)
        elif isinstance(value, dict) and isinstance(entry.get(key), dict):
            apply_overrides(entry[key], value)
        else:
            entry[key] = value


def build(spec: EntryFile, out_dir: Path) -> None:
    entries = sjson.load(spec.source)[spec.list_key]
    by_name = {e["Name"]: e for e in entries if isinstance(e, dict) and "Name" in e}
    names = spec.names if spec.names is not None else list(by_name)
    picked = []
    for name in names:
        entry = copy.deepcopy(by_name[name])
        apply_overrides(entry, spec.overrides.get(name, {}))
        picked.append(entry)
    missing = set(spec.overrides) - set(names)
    if missing:
        raise ValueError(f"overrides for entries not copied: {missing}")
    out = out_dir / spec.out_name
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(sjson.dumps({spec.list_key: picked}), encoding="utf-8")
    logger.info(f"{out}: {len(picked)} entries from {spec.source.name}")


def main() -> None:
    out_dir = Path(sys.argv[1])
    for spec in FILES:
        build(spec, out_dir)


if __name__ == "__main__":
    main()
