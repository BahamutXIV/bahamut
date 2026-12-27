"""Add the Black Mage unlock quest's placements, content area and enemy lists.

Shock Spikes gains a script route, so its row takes the client magnitude.
"""

TABLES = (
    "actions",
    "actor_spawn_locations",
    "actor_spawn_quest_gates",
    "zone_private_areas",
    "mob_skill_lists",
    "mob_spell_lists",
)

QUEST_ID = 111261
ZONE_ID = 172

ENTRY_CLASS_ID = 1090008
ENTRY_UNIQUE_ID = "Blm0j1_Battle_Entry"
ENTRY_POSITION = (-828.540, 120.150, -59.150, 0.000)

# Class path, name, type, day music, night music, battle music.
AREA = (
    "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent",
    "SimpleContentBlm0j101",
    1,
    68,
    68,
    25,
)

LIST_ID = 96
# Table, list column, id column, ids.
LISTS = (
    ("mob_skill_lists", "skill_list_id", "skill_id", (23063, 23064, 23066)),
    ("mob_spell_lists", "spell_list_id", "spell_id", (28953, 28978, 29027)),
)

SHOCK_SPIKES_ID = 29027
# The unrouted placeholder, then the client magnitude. Only the former is replaced.
SHOCK_SPIKES_POTENCY = (50, 120)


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


def _missing_rows(cur) -> list[tuple[str, str, str, int]]:
    missing = []
    for table, list_column, id_column, ids in LISTS:
        for row_id in ids:
            cur.execute(
                f"SELECT 1 FROM `{table}` WHERE {list_column} = ? AND {id_column} = ?",
                (LIST_ID, row_id),
            )
            if cur.fetchone() is None:
                missing.append((table, list_column, id_column, row_id))
    return missing


def _potency_stale(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM `actions` WHERE id = ? AND base_potency = ?",
        (SHOCK_SPIKES_ID, SHOCK_SPIKES_POTENCY[0]),
    )
    return cur.fetchone() is not None


def migration_name() -> str:
    return "add the Black Mage unlock quest rows"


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
        or _potency_stale(cur)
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
    for table, list_column, id_column, row_id in _missing_rows(cur):
        cur.execute(
            f"INSERT INTO `{table}` ({list_column}, {id_column}) VALUES (?, ?)",
            (LIST_ID, row_id),
        )
    cur.execute(
        "UPDATE `actions` SET base_potency = ? WHERE id = ? AND base_potency = ?",
        (SHOCK_SPIKES_POTENCY[1], SHOCK_SPIKES_ID, SHOCK_SPIKES_POTENCY[0]),
    )
