"""Add the Bard unlock quest's placements, actor classes and content area.

The two actor classes are filled only while they still carry no class path.
"""

TABLES = (
    "actor_class",
    "actor_spawn_locations",
    "actor_spawn_quest_gates",
    "zone_private_areas",
)

QUEST_ID = 111301
ZONE_ID = 154

CLASS_PATH = "/Chara/Npc/Populace/PopulaceStandard"
PROPERTY_FLAGS = 19
EVENT_CONDITIONS = (
    '{"talkEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"talkDefault"}],'
    '"noticeEventConditions":[{"unknown1":0,"unknown2":1,"conditionName":"noticeEvent"}]}'
)

# Jehantel and Pukno Poki.
CLASS_IDS = (1060039, 1001936)

ENTRY_CLASS_ID = 1090008
ENTRY_UNIQUE_ID = "Brd0j1_Battle_Entry"

# Class id, unique id, x, y, z, rotation.
PLACEMENTS = (
    (1060039, "Jehantel", 737.490, 0.120, 1025.730, -1.570),
    (1001936, "Pukno_Poki", 1139.020, -25.020, 1012.670, 1.570),
    (ENTRY_CLASS_ID, ENTRY_UNIQUE_ID, 1540.310, 0.070, 1018.760, 0.000),
)

# Class path, name, type, day music, night music, battle music.
AREA = (
    "/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent",
    "SimpleContentBrd0j101",
    1,
    52,
    52,
    13,
)

# Only rows still in the unfilled shape are changed.
_UNFILLED = (
    f"id IN ({', '.join(str(class_id) for class_id in CLASS_IDS)}) AND class_path = ''"
)


def _spawn_id(cur, class_id: int, unique_id: str) -> int | None:
    cur.execute(
        "SELECT id FROM `actor_spawn_locations` WHERE actor_class_id = ? "
        "AND unique_id = ? AND zone_id = ? AND private_area_name = '' "
        "AND private_area_level = 0",
        (class_id, unique_id, ZONE_ID),
    )
    row = cur.fetchone()
    return None if row is None else row[0]


def _unfilled_class(cur) -> bool:
    cur.execute(f"SELECT 1 FROM `actor_class` WHERE {_UNFILLED} LIMIT 1")
    return cur.fetchone() is not None


def _missing_placements(cur) -> list[tuple]:
    return [row for row in PLACEMENTS if _spawn_id(cur, row[0], row[1]) is None]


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


def migration_name() -> str:
    return "add the Bard unlock quest rows"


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
    if _unfilled_class(cur) or _missing_placements(cur) or _area_missing(cur):
        return True
    entry = _spawn_id(cur, ENTRY_CLASS_ID, ENTRY_UNIQUE_ID)
    return _gate_missing(cur, entry)


def migrate(cur, db) -> None:
    cur.execute(
        "UPDATE `actor_class` SET class_path = ?, property_flags = ?, "
        f"event_conditions = ? WHERE {_UNFILLED}",
        (CLASS_PATH, PROPERTY_FLAGS, EVENT_CONDITIONS),
    )
    for placement in _missing_placements(cur):
        cur.execute(
            "INSERT INTO `actor_spawn_locations` (actor_class_id, unique_id, zone_id, "
            "private_area_name, private_area_level, position_x, position_y, "
            "position_z, rotation, actor_state, animation_id) "
            "VALUES (?, ?, ?, '', 0, ?, ?, ?, ?, 0, 0)",
            (placement[0], placement[1], ZONE_ID, *placement[2:]),
        )
    entry = _spawn_id(cur, ENTRY_CLASS_ID, ENTRY_UNIQUE_ID)
    if _gate_missing(cur, entry):
        cur.execute(
            "INSERT INTO `actor_spawn_quest_gates` (spawn_location_id, quest_id) "
            "VALUES (?, ?)",
            (entry, QUEST_ID),
        )
    if _area_missing(cur):
        cur.execute(
            "INSERT INTO `zone_private_areas` (parent_zone_id, class_path, "
            "private_area_name, private_area_type, day_music, night_music, "
            "battle_music) VALUES (?, ?, ?, ?, ?, ?, ?)",
            (ZONE_ID, *AREA),
        )
