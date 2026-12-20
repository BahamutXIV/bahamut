#!/usr/bin/env python3
"""Drift guard: MapObj door spawns vs spawn_actor_replays pairs.

The `replay` record on a door's placement in data/zones/*/spawns.yaml is the
canonical source of its (layout, instance) pair; this checker reads the seeds
tools/codegen/build_zone_spawn_seeds.py writes from it. Without a row the pair
is 0/0 and the door renders permanently closed. selectActorInitReturnTail
(src/map/actor/script/script_actors.cpp) turns the row into both the 0x00CC
init tail slots 5/6 and the 0x00D8 SetActorBGProperties packet; the server
never calls a Lua entity.init.

This checker asserts that every door-kind replay row carries a nonzero pair
and names a real spawn row. A per-actor Lua under
scripts/zones/<ZoneDir>/npcs/<UniqueId>.lua that still returns a door tuple
(5th value layout, 6th instance, hex or decimal) must agree with its row.

Read-only. Never writes. Needs PyYAML. CI runs it as a
drift check.

Run from repo root: python -m tools.ci.check_mapobj_replay
"""

from __future__ import annotations

import pathlib
import re
import sys

from tools.codegen.zone_data import load_zone_files

ACTORCLASS_SQL = "sql/actor_class.sql"
SPAWN_SQL = "sql/actor_spawn_locations.sql"
REPLAY_SQL = "sql/spawn_actor_replays.sql"
LAYOUT_CPP = "src/map/lua/lua_host_runtime.cpp"
MAPOBJ_PREFIX = "/Chara/Npc/MapObj/"

ACTORCLASS_ROW_RE = re.compile(r"INSERT INTO actor_class VALUES \((\d+),\s*'([^']*)'")

SPAWN_ROW_RE = re.compile(
    r"INSERT INTO `actor_spawn_locations` VALUES \("
    r"(\d+),\s*(\d+),\s*'([^']*)',\s*(\d+),"
)

REPLAY_ROW_RE = re.compile(
    r"INSERT INTO `spawn_actor_replays` VALUES \("
    r"(\d+),\s*(\d+),\s*(\d+),\s*(\d+),\s*\d+\)"
)

# replay_kind values whose rows carry a door pair (kActorSpawnKindMapObjDoor
# and kActorSpawnKindMapObjDoorServer in src/map/actor/script/script_actors.h).
DOOR_REPLAY_KINDS = {1, 3}

# MapObj spawns with no door replay row yet. Every other MapObj spawn needs a
# door-kind row, so a new door or a dropped row fails until it is paired here.
UNPAIRED_MAPOBJ_SPAWNS = frozenset(
    {
        498,
        499,
        909,
        1799,
        1800,
        2168,
        2169,
        2747,
        2748,
        2915,
        3034,
        3043,
        3044,
        3045,
        3046,
        3047,
        3048,
        3049,
        3050,
        3051,
        3052,
        3053,
        3054,
        3055,
        3056,
        3109,
        3110,
        3111,
        3112,
        3113,
        3114,
        3115,
        3117,
        3118,
        3119,
        3120,
        3121,
        3122,
        3123,
        3124,
        3125,
        3126,
        3127,
        3128,
        3129,
        3130,
        3131,
        3132,
        3133,
        3134,
        3135,
        3136,
        3137,
        3138,
        3139,
        3140,
        3141,
        3142,
        3143,
        3144,
        3145,
        3146,
        3153,
        3154,
        3155,
        3156,
        3157,
        3158,
        3159,
        3160,
        3161,
        3162,
        3163,
        3164,
        3165,
        3166,
        3167,
        3168,
        3169,
        3170,
        3171,
        3172,
        3173,
        3174,
        3175,
        3176,
        3177,
        3178,
        3179,
        3180,
        3181,
        3182,
        3183,
        3184,
        3185,
        3186,
        3187,
        3188,
        3189,
        3190,
        3191,
        3192,
        3221,
        3222,
        3307,
        3313,
        3314,
        3317,
        3318,
    }
)

# Per-actor entity.init bodies return a single-line literal tuple; the Lua
# style has no statement semicolons, so the trailing one is optional.
INIT_RETURN_RE = re.compile(
    r"function\s+entity\.init\s*\([^)]*\)\s*\n\s*return\s+([^\n;]+);?"
)


def load_actorclass_paths(root: pathlib.Path) -> dict[int, str]:
    text = (root / ACTORCLASS_SQL).read_text(encoding="utf-8")
    return {int(m.group(1)): m.group(2) for m in ACTORCLASS_ROW_RE.finditer(text)}


def load_spawn_rows(root: pathlib.Path) -> list[tuple[int, int, str, int]]:
    text = (root / SPAWN_SQL).read_text(encoding="utf-8")
    return [
        (int(m.group(1)), int(m.group(2)), m.group(3), int(m.group(4)))
        for m in SPAWN_ROW_RE.finditer(text)
    ]


def load_replay_rows(root: pathlib.Path) -> dict[int, tuple[int, int, int]]:
    """Return spawn id -> (replay_kind, layout, instance)."""
    text = (root / REPLAY_SQL).read_text(encoding="utf-8")
    return {
        int(m.group(1)): (int(m.group(2)), int(m.group(3)), int(m.group(4)))
        for m in REPLAY_ROW_RE.finditer(text)
    }


def load_zone_script_folders(root: pathlib.Path) -> dict[int, str]:
    """Return zone id -> script folder as the map resolves it.

    The map looks up each zone's `zone_name` in kZoneLayoutMap
    (buildZoneLayoutPath in lua_host_runtime.cpp).
    """
    text = (root / LAYOUT_CPP).read_text(encoding="utf-8")
    start = text.find("kZoneLayoutMap")
    end = re.compile(r"\}\s*\};").search(text, start) if start != -1 else None
    if end is None:
        raise SystemExit(f"kZoneLayoutMap initializer not found in {LAYOUT_CPP}")
    layout = dict(
        re.findall(r'\{\s*"([^"]+)"\s*,\s*"([^"]+)"\s*\}', text[start : end.start()])
    )
    folders = {}
    for zone_id, _directory, zone in load_zone_files(root, "zone.yaml"):
        folder = layout.get(zone["zone_name"])
        if folder:
            folders[zone_id] = folder
    return folders


def find_npc_lua(
    root: pathlib.Path, script_folder: str, unique_id: str
) -> pathlib.Path | None:
    npc_dir = root / "scripts" / script_folder / "npcs"
    if not npc_dir.is_dir():
        return None
    target = unique_id.lower()
    for path in sorted(npc_dir.iterdir()):
        if path.suffix == ".lua" and path.stem.lower() == target:
            return path
    return None


def parse_init_pair(lua_path: pathlib.Path) -> tuple[int, int] | None:
    """Return the (layout, instance) pair from entity.init's 5th/6th values.

    None if entity.init is missing, has fewer than 6 return values, or the
    5th value is zero (no door pair to replay).
    """
    text = lua_path.read_text(encoding="utf-8")
    m = INIT_RETURN_RE.search(text)
    if not m:
        return None
    values = [v.strip() for v in m.group(1).split(",")]
    if len(values) < 6:
        return None
    try:
        layout = int(values[4], 0)
        instance = int(values[5], 0)
    except ValueError:
        return None
    if layout == 0:
        return None
    return layout, instance


def main() -> int:
    root = pathlib.Path(__file__).resolve().parents[2]

    actor_class = load_actorclass_paths(root)
    spawns = load_spawn_rows(root)
    replay_rows = load_replay_rows(root)
    replay = {spawn_id: row[1:] for spawn_id, row in replay_rows.items()}
    zone_folders = load_zone_script_folders(root)
    spawn_ids = {row[0] for row in spawns}

    mapobj_rows = [
        row for row in spawns if actor_class.get(row[1], "").startswith(MAPOBJ_PREFIX)
    ]

    errors: list[str] = []
    skipped_empty_uid = 0
    skipped_no_lua = 0
    skipped_no_pair = 0
    checked = 0

    for spawn_id, _actor_class_id, unique_id, zone_id in mapobj_rows:
        if not unique_id:
            skipped_empty_uid += 1
            continue

        script_folder = zone_folders.get(zone_id)
        lua_path = (
            find_npc_lua(root, script_folder, unique_id) if script_folder else None
        )
        if lua_path is None:
            skipped_no_lua += 1
            continue

        expected = parse_init_pair(lua_path)
        if expected is None:
            skipped_no_pair += 1
            continue

        checked += 1
        rel_lua = lua_path.relative_to(root)
        found = replay.get(spawn_id)
        if found is None:
            errors.append(
                f"spawn {spawn_id} ({unique_id}): expected layout/instance "
                f"{expected[0]}/{expected[1]} from {rel_lua}, MISSING from "
                f"spawn_actor_replays"
            )
        elif found != expected:
            errors.append(
                f"spawn {spawn_id} ({unique_id}): expected "
                f"{expected[0]}/{expected[1]} from {rel_lua}, found "
                f"{found[0]}/{found[1]} in spawn_actor_replays"
            )

    for spawn_id, _actor_class_id, unique_id, _zone_id in mapobj_rows:
        row = replay_rows.get(spawn_id)
        paired = row is not None and row[0] in DOOR_REPLAY_KINDS
        if spawn_id in UNPAIRED_MAPOBJ_SPAWNS:
            if paired:
                errors.append(
                    f"spawn {spawn_id} ({unique_id}): has a door replay row; "
                    f"remove it from UNPAIRED_MAPOBJ_SPAWNS"
                )
        elif not paired:
            errors.append(
                f"spawn {spawn_id} ({unique_id}): MapObj spawn has no door "
                f"replay row in spawn_actor_replays"
            )
    mapobj_ids = {row[0] for row in mapobj_rows}
    for spawn_id in sorted(UNPAIRED_MAPOBJ_SPAWNS - mapobj_ids):
        errors.append(f"UNPAIRED_MAPOBJ_SPAWNS: {spawn_id} is not a MapObj spawn row")

    door_rows = 0
    for replay_spawn_id, (kind, layout, instance) in sorted(replay_rows.items()):
        if kind not in DOOR_REPLAY_KINDS:
            continue
        door_rows += 1
        if layout == 0 or instance == 0:
            errors.append(
                f"spawn_actor_replays: spawn_location_id {replay_spawn_id} is a "
                f"door row (kind {kind}) with layout/instance {layout}/{instance}"
            )

    for replay_spawn_id in sorted(replay):
        if replay_spawn_id not in spawn_ids:
            errors.append(
                f"spawn_actor_replays: spawn_location_id {replay_spawn_id} has no "
                f"matching row in actor_spawn_locations"
            )

    print("MapObj door replay parity")
    print("==========================")
    print(f"Door replay rows: {door_rows} checked for a nonzero pair")
    print(
        f"MapObj spawn rows: {len(mapobj_rows)} total, {checked} checked against Lua, "
        f"{skipped_empty_uid} skipped (empty unique_id), "
        f"{skipped_no_lua} skipped (no per-actor Lua found), "
        f"{skipped_no_pair} skipped (no door layout/instance pair in Lua)"
    )

    if errors:
        print("")
        print("MAPOBJ REPLAY DRIFT:", file=sys.stderr)
        for err in errors:
            print(f"  {err}", file=sys.stderr)
        print(f"\n{len(errors)} error(s).", file=sys.stderr)
        return 1

    print("Result: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
