"""Add the Warrior unlock quest's placements, content area and enemy skills.

Curious Gorge moves to the captured position, and only a row still at the old
position is moved.
"""

TABLES = (
    "actor_spawn_locations",
    "actor_spawn_quest_gates",
    "zone_private_areas",
    "mob_skill_lists",
)

QUEST_ID = 111201
ZONE_ID = 172

# Position and rotation: x, y, z, rotation.
GORGE_OLD = (-1115.450, 53.260, 285.721, -1.726)
GORGE_NEW = (-1116.040, 53.180, 285.490, -1.460)

ENTRY_CLASS_ID = 1090008
ENTRY_UNIQUE_ID = "War0j1_Battle_Entry"
ENTRY_POSITION = (-1090.640, 56.660, 43.220, 0.000)

# Class path, name, type, day music, night music, battle music.
AREA = (
    "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent",
    "SimpleContentWar0j101",
    1,
    68,
    68,
    25,
)

SKILL_LIST_ID = 95
SKILL_IDS = (23003, 23005, 23226)

_GORGE_AT_OLD = (
    "actor_class_id = 1060028 AND unique_id = 'Curious_Gorge' "
    f"AND zone_id = {ZONE_ID} AND private_area_name = '' AND private_area_level = 0 "
    f"AND ABS(position_x - ({GORGE_OLD[0]})) < 0.01 "
    f"AND ABS(position_z - ({GORGE_OLD[2]})) < 0.01"
)


def _entry_spawn_id(cur) -> int | None:
    cur.execute(
        "SELECT id FROM `actor_spawn_locations` WHERE actor_class_id = ? "
        "AND unique_id = ? AND zone_id = ? AND private_area_name = '' "
        "AND private_area_level = 0",
        (ENTRY_CLASS_ID, ENTRY_UNIQUE_ID, ZONE_ID),
    )
    row = cur.fetchone()
    return None if row is None else row[0]


def _gorge_needs_move(cur) -> bool:
    cur.execute(f"SELECT 1 FROM `actor_spawn_locations` WHERE {_GORGE_AT_OLD} LIMIT 1")
    return cur.fetchone() is not None


def _gate_missing(cur, spawn_id: int) -> bool:
    cur.execute(
        "SELECT 1 FROM `actor_spawn_quest_gates` WHERE spawn_location_id = ?",
        (spawn_id,),
    )
    return cur.fetchone() is None


def _area_missing(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM `zone_private_areas` "
        "WHERE parent_zone_id = ? AND private_area_name = ?",
        (ZONE_ID, AREA[1]),
    )
    return cur.fetchone() is None


def _missing_skills(cur) -> list[int]:
    missing = []
    for skill_id in SKILL_IDS:
        cur.execute(
            "SELECT 1 FROM `mob_skill_lists` WHERE skill_list_id = ? AND skill_id = ?",
            (SKILL_LIST_ID, skill_id),
        )
        if cur.fetchone() is None:
            missing.append(skill_id)
    return missing


def migration_name() -> str:
    return "add the Warrior unlock quest rows"


def check_preconditions(cur) -> bool:
    for table in TABLES:
        cur.execute(
            "SELECT 1 FROM information_schema.tables "
            "WHERE table_schema = DATABASE() AND table_name = ?",
            (table,),
        )
        if cur.fetchone() is None:
            return False
    return True


def needs_to_run(cur) -> bool:
    spawn_id = _entry_spawn_id(cur)
    return (
        _gorge_needs_move(cur)
        or spawn_id is None
        or _gate_missing(cur, spawn_id)
        or _area_missing(cur)
        or bool(_missing_skills(cur))
    )


def migrate(cur, db) -> None:
    cur.execute(
        "UPDATE `actor_spawn_locations` SET position_x = ?, position_y = ?, "
        f"position_z = ?, rotation = ? WHERE {_GORGE_AT_OLD}",
        GORGE_NEW,
    )
    spawn_id = _entry_spawn_id(cur)
    if spawn_id is None:
        cur.execute(
            "INSERT INTO `actor_spawn_locations` (actor_class_id, unique_id, zone_id, "
            "private_area_name, private_area_level, position_x, position_y, "
            "position_z, rotation, actor_state, animation_id) "
            "VALUES (?, ?, ?, '', 0, ?, ?, ?, ?, 0, 0)",
            (ENTRY_CLASS_ID, ENTRY_UNIQUE_ID, ZONE_ID, *ENTRY_POSITION),
        )
        spawn_id = _entry_spawn_id(cur)
    if _gate_missing(cur, spawn_id):
        cur.execute(
            "INSERT INTO `actor_spawn_quest_gates` (spawn_location_id, quest_id) "
            "VALUES (?, ?)",
            (spawn_id, QUEST_ID),
        )
    if _area_missing(cur):
        cur.execute(
            "INSERT INTO `zone_private_areas` (parent_zone_id, class_path, "
            "private_area_name, private_area_type, day_music, night_music, "
            "battle_music) VALUES (?, ?, ?, ?, ?, ?, ?)",
            (ZONE_ID, *AREA),
        )
    for skill_id in _missing_skills(cur):
        cur.execute(
            "INSERT INTO `mob_skill_lists` (skill_list_id, skill_id) VALUES (?, ?)",
            (SKILL_LIST_ID, skill_id),
        )
