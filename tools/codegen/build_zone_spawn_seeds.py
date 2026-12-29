"""Emit the actor spawn seeds from the per-zone `spawns.yaml` files.

Usage:

    python -m tools.codegen.build_zone_spawn_seeds
    python -m tools.codegen.build_zone_spawn_seeds --check

Each `data/zones/<dir>/spawns.yaml` authors that zone's actor placements. A
record's optional `replay` and `quest_gate` blocks nest the rows of
`spawn_actor_replays` and `actor_spawn_quest_gates` that key on its id, so the
three seeds share one source: `sql/actor_spawn_locations.sql`,
`sql/spawn_actor_replays.sql` and `sql/actor_spawn_quest_gates.sql`. Rows are
written in spawn id order. `quest_gate.quest_id` is one quest id or a list of
them, and a gated placement is visible while any of them is held. Placements whose `zone_id` has no `zones` row (the
source zone 1 rows the native zone registry skips) live in
`data/zones/unregistered_spawns.yaml`. `--check` compares the committed seeds
byte for byte and exits nonzero on drift.
"""

from __future__ import annotations

import argparse
import sys
from dataclasses import dataclass, fields
from pathlib import Path

from . import common
from .engine import sql_string
from .zone_data import ZoneDataError, load_yaml, load_zone_files, zone_directories

SPAWN_FILE = "spawns.yaml"
UNREGISTERED_FILE = Path("data") / "zones" / "unregistered_spawns.yaml"

SPAWN_SQL = Path("sql") / "actor_spawn_locations.sql"
REPLAY_SQL = Path("sql") / "spawn_actor_replays.sql"
GATE_SQL = Path("sql") / "actor_spawn_quest_gates.sql"


@dataclass(frozen=True)
class Replay:
    """One `spawn_actor_replays` row minus its spawn id."""

    replay_kind: int
    map_obj_layout: int
    map_obj_instance: int
    opening_active_target: int


@dataclass(frozen=True)
class Spawn:
    """One `actor_spawn_locations` row with its nested replay and gate."""

    id: int
    actor_class_id: int
    unique_id: str
    zone_id: int
    private_area_name: str
    private_area_level: int
    position_x: float
    position_y: float
    position_z: float
    rotation: float
    actor_state: int
    animation_id: int
    custom_display_name: str | None
    replay: Replay | None = None
    quest_ids: tuple[int, ...] = ()

    def identity(self) -> tuple[str, int, int, str, int]:
        """The placement identity migrations resolve a spawn by.

        Ids come from file order in `sql/` and may differ in an installed
        database, so a case-insensitive unique id, class, zone, private area
        name and level stand in for the id.
        """

        return (
            self.unique_id.lower(),
            self.actor_class_id,
            self.zone_id,
            self.private_area_name,
            self.private_area_level,
        )


_COLUMNS = [f.name for f in fields(Spawn) if f.name not in ("replay", "quest_ids")]
_STRING_COLUMNS = {"unique_id", "private_area_name"}
_FLOAT_COLUMNS = {"position_x", "position_y", "position_z", "rotation"}
_REPLAY_COLUMNS = [f.name for f in fields(Replay)]


def _is_int(value: object) -> bool:
    return isinstance(value, int) and not isinstance(value, bool)


def _int_block(path: Path, where: str, block: object, keys: list[str]) -> dict:
    if not isinstance(block, dict) or set(block) != set(keys):
        raise ZoneDataError(f"{path}: {where} keys must be exactly {', '.join(keys)}")
    for name in keys:
        if not _is_int(block[name]) or block[name] < 0:
            raise ZoneDataError(
                f"{path}: {where} {name} must be a non-negative integer"
            )
    return block


def _gate_quest_ids(path: Path, where: str, block: object) -> tuple[int, ...]:
    if not isinstance(block, dict) or set(block) != {"quest_id"}:
        raise ZoneDataError(f"{path}: {where} keys must be exactly quest_id")
    value = block["quest_id"]
    ids = value if isinstance(value, list) else [value]
    if (
        not ids
        or not all(_is_int(quest_id) and quest_id > 0 for quest_id in ids)
        or len(set(ids)) != len(ids)
    ):
        raise ZoneDataError(
            f"{path}: {where} quest_id must be a positive integer"
            " or a list of distinct ones"
        )
    return tuple(ids)


def _spawn_from_record(path: Path, record: object) -> Spawn:
    if not isinstance(record, dict):
        raise ZoneDataError(f"{path}: each spawn must be a mapping")
    extra = {"replay", "quest_gate"} & set(record)
    if set(record) - extra != set(_COLUMNS):
        raise ZoneDataError(
            f"{path}: spawn keys must be exactly {', '.join(_COLUMNS)}"
            " plus optional replay and quest_gate"
        )
    where = f"spawn {record.get('id')!r}"
    for name in _COLUMNS:
        value = record[name]
        if name in _STRING_COLUMNS:
            ok = isinstance(value, str)
        elif name == "custom_display_name":
            ok = value is None or isinstance(value, str)
        elif name in _FLOAT_COLUMNS:
            ok = isinstance(value, (int, float)) and not isinstance(value, bool)
        else:
            ok = _is_int(value)
        if not ok:
            raise ZoneDataError(f"{path}: {where} has an invalid {name}")
    if record["id"] <= 0:
        raise ZoneDataError(f"{path}: {where} id must be positive")
    replay = None
    if "replay" in record:
        replay = Replay(
            **_int_block(path, f"{where} replay", record["replay"], _REPLAY_COLUMNS)
        )
    quest_ids = ()
    if "quest_gate" in record:
        quest_ids = _gate_quest_ids(path, f"{where} quest_gate", record["quest_gate"])
    values = {name: record[name] for name in _COLUMNS}
    for name in _FLOAT_COLUMNS:
        values[name] = float(values[name])
    return Spawn(**values, replay=replay, quest_ids=quest_ids)


def _spawns_of(path: Path, document: object) -> list[Spawn]:
    if not isinstance(document, dict) or set(document) != {"spawns"}:
        raise ZoneDataError(f"{path}: expected a single top-level `spawns` list")
    records = document["spawns"]
    if not isinstance(records, list) or not records:
        raise ZoneDataError(f"{path}: spawns must be a nonempty list")
    return [_spawn_from_record(path, record) for record in records]


def load_spawns(root: Path) -> list[Spawn]:
    """Read and validate every placement, sorted by spawn id."""

    directories = zone_directories(root)
    spawns: list[Spawn] = []
    for zone_id, path, document in load_zone_files(root, SPAWN_FILE):
        for spawn in _spawns_of(path, document):
            if spawn.zone_id != zone_id:
                raise ZoneDataError(
                    f"{path}: spawn {spawn.id} names zone {spawn.zone_id}, "
                    f"but the directory is zone {zone_id}"
                )
            spawns.append(spawn)
    unregistered = root / UNREGISTERED_FILE
    if unregistered.is_file():
        for spawn in _spawns_of(unregistered, load_yaml(unregistered)):
            if spawn.zone_id in directories:
                raise ZoneDataError(
                    f"{unregistered}: spawn {spawn.id} names zone {spawn.zone_id}, "
                    f"which has a directory; move it to that zone's {SPAWN_FILE}"
                )
            spawns.append(spawn)

    seen: dict[int, Spawn] = {}
    for spawn in spawns:
        if spawn.id in seen:
            raise ZoneDataError(f"duplicate spawn id {spawn.id}")
        seen[spawn.id] = spawn
    spawns.sort(key=lambda spawn: spawn.id)

    # Migrations match a gated placement by identity, so the identity of a
    # gated record must name exactly one placement.
    owners: dict[tuple, int] = {}
    for spawn in spawns:
        owners[spawn.identity()] = owners.get(spawn.identity(), 0) + 1
    for spawn in spawns:
        if spawn.quest_ids and owners[spawn.identity()] > 1:
            raise ZoneDataError(
                f"spawn {spawn.id} is quest gated, but its unique id, class, zone, "
                "private area name and level match another placement"
            )
    return spawns


def _sql_float(value: float) -> str:
    """Three decimals at least, as authored: 3.5 -> 3.500, 40.2116 stays."""

    text = repr(value)
    if "e" in text or "inf" in text or "nan" in text:
        raise ZoneDataError(f"unsupported coordinate {text}")
    whole, _, fraction = text.partition(".")
    return f"{whole}.{fraction.ljust(3, '0')}"


def _spawn_row(spawn: Spawn) -> str:
    values = []
    for name in _COLUMNS:
        value = getattr(spawn, name)
        if name in _FLOAT_COLUMNS:
            values.append(_sql_float(value))
        elif isinstance(value, str) or value is None:
            values.append(sql_string(value))
        else:
            values.append(str(value))
    return f"INSERT INTO `actor_spawn_locations` VALUES ({', '.join(values)});"


def _replay_row(spawn: Spawn) -> str:
    replay = spawn.replay
    values = [spawn.id, *(getattr(replay, name) for name in _REPLAY_COLUMNS)]
    return f"INSERT INTO `spawn_actor_replays` VALUES ({', '.join(map(str, values))});"


def _gate_rows(spawn: Spawn) -> list[str]:
    return [
        f"INSERT INTO `actor_spawn_quest_gates` VALUES ({spawn.id}, {quest_id});"
        for quest_id in spawn.quest_ids
    ]


GENERATED = (
    "-- Generated from data/zones/*/spawns.yaml by "
    "tools/codegen/build_zone_spawn_seeds.py. Do not edit.\n"
)

SPAWN_HEADER = (
    GENERATED
    + """\
DROP TABLE IF EXISTS `actor_spawn_locations`;
CREATE TABLE IF NOT EXISTS `actor_spawn_locations` (
  `id` int(10) unsigned NOT NULL AUTO_INCREMENT,
  `actor_class_id` int(10) unsigned NOT NULL,
  `unique_id` varchar(64) NOT NULL DEFAULT '',
  `zone_id` int(10) unsigned NOT NULL,
  `private_area_name` varchar(32) NOT NULL DEFAULT '',
  `private_area_level` int(11) NOT NULL DEFAULT 0,
  `position_x` float NOT NULL,
  `position_y` float NOT NULL,
  `position_z` float NOT NULL,
  `rotation` float NOT NULL,
  `actor_state` smallint(5) unsigned NOT NULL DEFAULT 0,
  `animation_id` int(10) unsigned NOT NULL DEFAULT 0,
  `custom_display_name` varchar(32) DEFAULT NULL,
  PRIMARY KEY (`id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
"""
)

REPLAY_HEADER = (
    GENERATED
    + """\
DROP TABLE IF EXISTS `spawn_actor_replays`;
CREATE TABLE IF NOT EXISTS `spawn_actor_replays` (
  `spawn_location_id` int(10) unsigned NOT NULL,
  `replay_kind` tinyint(3) unsigned NOT NULL DEFAULT 0,
  `map_obj_layout` int(10) unsigned NOT NULL DEFAULT 0,
  `map_obj_instance` int(10) unsigned NOT NULL DEFAULT 0,
  `opening_active_target` tinyint(1) NOT NULL DEFAULT 0,
  PRIMARY KEY (`spawn_location_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
"""
)

GATE_HEADER = (
    GENERATED
    + """\
DROP TABLE IF EXISTS `actor_spawn_quest_gates`;
CREATE TABLE IF NOT EXISTS `actor_spawn_quest_gates` (
  `spawn_location_id` int(10) unsigned NOT NULL,
  `quest_id` int(10) unsigned NOT NULL,
  PRIMARY KEY (`spawn_location_id`, `quest_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
"""
)


def _file(header: str, rows: list[str]) -> str:
    return "\n".join([header.rstrip("\n"), "", *rows, ""])


def render(root: Path) -> dict[Path, str]:
    spawns = load_spawns(root)
    return {
        root / SPAWN_SQL: _file(SPAWN_HEADER, [_spawn_row(s) for s in spawns]),
        root / REPLAY_SQL: _file(
            REPLAY_HEADER, [_replay_row(s) for s in spawns if s.replay is not None]
        ),
        root / GATE_SQL: _file(
            GATE_HEADER, [row for s in spawns for row in _gate_rows(s)]
        ),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Build the spawn seeds from spawns.yaml"
    )
    parser.add_argument("--root", default=".", help="repo root")
    parser.add_argument(
        "--check",
        action="store_true",
        help="verify the committed seeds match the spawn files; do not write",
    )
    args = parser.parse_args(argv)

    root = Path(args.root).resolve()
    try:
        want = render(root)
    except ZoneDataError as error:
        print(error, file=sys.stderr)
        return 1
    return common.write_or_check(
        want, args.check, root, "python -m tools.codegen.build_zone_spawn_seeds"
    )


if __name__ == "__main__":
    sys.exit(main())
