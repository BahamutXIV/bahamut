"""Add the Paladin unlock quest's duty entry, content area and enemy skills."""

TABLES = (
    "actor_spawn_locations",
    "actor_spawn_quest_gates",
    "zone_private_areas",
    "mob_skill_lists",
)

QUEST_ID = 111281
ZONE_ID = 172

ENTRY_CLASS_ID = 1090008
ENTRY_UNIQUE_ID = "Pld0j1_Battle_Entry"
# x, y, z, rotation.
ENTRY_POSITION = (-1800.800, 72.259, 0.820, 0.000)

# Class path, name, type, day music, night music, battle music.
AREA = (
    "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent",
    "SimpleContentPld0j101",
    1,
    68,
    68,
    25,
)

# Skill list id and action: the soldier's, then the wisp's two.
SKILLS = ((97, 23232), (98, 23258), (98, 23260))


def _entry_spawn_id(cur) -> int | None:
    cur.execute(
        "SELECT id FROM `actor_spawn_locations` WHERE actor_class_id = ? "
        "AND unique_id = ? AND zone_id = ? AND private_area_name = '' "
        "AND private_area_level = 0",
        (ENTRY_CLASS_ID, ENTRY_UNIQUE_ID, ZONE_ID),
    )
    row = cur.fetchone()
    return None if row is None else row[0]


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


def _missing_skills(cur) -> list[tuple[int, int]]:
    missing = []
    for row in SKILLS:
        cur.execute(
            "SELECT 1 FROM `mob_skill_lists` WHERE skill_list_id = ? AND skill_id = ?",
            row,
        )
        if cur.fetchone() is None:
            missing.append(row)
    return missing


def migration_name() -> str:
    return "add the Paladin unlock quest rows"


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
        spawn_id is None
        or _gate_missing(cur, spawn_id)
        or _area_missing(cur)
        or bool(_missing_skills(cur))
    )


def migrate(cur, db) -> None:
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
    for row in _missing_skills(cur):
        cur.execute(
            "INSERT INTO `mob_skill_lists` (skill_list_id, skill_id) VALUES (?, ?)",
            row,
        )
