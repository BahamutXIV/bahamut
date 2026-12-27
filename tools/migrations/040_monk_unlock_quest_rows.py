"""Add the Monk unlock quest's placements, content area and enemy lists."""

TABLES = (
    "actor_spawn_locations",
    "actor_spawn_quest_gates",
    "zone_private_areas",
    "mob_skill_lists",
    "mob_spell_lists",
)

QUEST_ID = 111221
ZONE_ID = 171

ENTRY_CLASS_ID = 1090008
ENTRY_UNIQUE_ID = "Mnk0j1_Battle_Entry"
ENTRY_POSITION = (1283.360, 256.390, -155.490, 0.000)

# Class path, name, type, day music, night music, battle music.
AREA = (
    "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent",
    "SimpleContentMnk0j101",
    1,
    68,
    68,
    25,
)

# Table, list column, id column, list id, ids.
LISTS = (
    ("mob_skill_lists", "skill_list_id", "skill_id", 99, (23116, 23119)),
    ("mob_spell_lists", "spell_list_id", "spell_id", 97, (28967,)),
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


def _missing_rows(cur) -> list[tuple[str, str, str, int, int]]:
    missing = []
    for table, list_column, id_column, list_id, ids in LISTS:
        for row_id in ids:
            cur.execute(
                f"SELECT 1 FROM `{table}` WHERE {list_column} = ? AND {id_column} = ?",
                (list_id, row_id),
            )
            if cur.fetchone() is None:
                missing.append((table, list_column, id_column, list_id, row_id))
    return missing


def migration_name() -> str:
    return "add the Monk unlock quest rows"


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
        or bool(_missing_rows(cur))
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
    for table, list_column, id_column, list_id, row_id in _missing_rows(cur):
        cur.execute(
            f"INSERT INTO `{table}` ({list_column}, {id_column}) VALUES (?, ?)",
            (list_id, row_id),
        )
