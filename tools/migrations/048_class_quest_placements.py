"""Add the class quest placements and let one placement take several quests."""

TABLES = ("actor_spawn_locations", "actor_spawn_quest_gates", "actor_class")

GATES = "actor_spawn_quest_gates"

AREA = "PrivateAreaMasterPast"

# Gc_1000370's class needs a talk condition to be talkable.
TALKER_CLASS_ID = 1000370
TALKER_CONDITIONS = (
    '{"talkEventConditions":[{"unknown1":4,"unknown2":0,'
    '"conditionName":"talkDefault"}],'
    '"noticeEventConditions":[{"unknown1":0,"unknown2":1,'
    '"conditionName":"noticeEvent"}]}'
)

# Class, unique id, zone, private area, level, (x, y, z, rotation), quests.
ROWS = (
    (
        1001076,
        "Gla300_Yoyobina",
        209,
        "",
        0,
        (-186.340, 194.500, 188.810, 0.000),
        (110081, 110082),
    ),
    (
        1000603,
        "Pgl300_Hurrey",
        175,
        "",
        0,
        (-178.460, 190.000, 102.620, 0.000),
        (110061, 110062),
    ),
    (
        1000370,
        "Gc_1000370",
        145,
        "",
        0,
        (2550.820, 175.281, 1304.720, -2.269),
        (110261,),
    ),
    (
        1000587,
        "Keelty",
        206,
        "",
        0,
        (261.380, 14.000, -1264.700, 0.000),
        (110160, 110161, 110162),
    ),
    (1000155, "Sisipu", 230, "", 0, (-620.820, 4.250, 354.550, 1.110), ()),
    (
        1090008,
        "Exc306_First_Door",
        230,
        "",
        0,
        (-779.1991, 6.308, 386.500, 0.000),
        (110102,),
    ),
    (1090008, "Exc306_Barrel", 230, "", 0, (603.580, 7.350, 627.710, 0.000), (110102,)),
    (
        1090008,
        "Exc306_Guild_Entry",
        230,
        "",
        0,
        (-753.290, 7.350, 368.390, 0.000),
        (110102,),
    ),
    (
        1000003,
        "Exc306_Waekbyrt",
        230,
        AREA,
        8,
        (-752.530, 7.352, 382.140, 0.000),
        (110102,),
    ),
    (
        1001652,
        "Exc306_Rostnsthal",
        230,
        AREA,
        8,
        (-784.810, 9.155, 386.610, 0.000),
        (110102,),
    ),
    (
        1090008,
        "Exc306_Lounge",
        230,
        AREA,
        8,
        (-772.360, 6.305, 387.800, 0.000),
        (110102,),
    ),
    (
        1090008,
        "Exc306_Deck",
        230,
        AREA,
        8,
        (-752.000, 7.352, 391.000, 0.000),
        (110102,),
    ),
    (
        1090008,
        "Exc306_Second_Door",
        230,
        AREA,
        8,
        (-779.1991, 6.308, 386.500, 0.000),
        (110102,),
    ),
    (
        1090008,
        "Exc306_Second_Door",
        230,
        "",
        0,
        (-779.1991, 6.308, 386.500, 0.000),
        (110102,),
    ),
    (
        1090008,
        "Cnj306_Fane_Entry",
        206,
        "",
        0,
        (-346.000, 6.250, -1705.000, 0.000),
        (110262,),
    ),
    (
        1000372,
        "Cnj306_Ingram",
        206,
        AREA,
        0,
        (-346.000, 6.250, -1705.000, 0.000),
        (110262,),
    ),
    (
        1090008,
        "Cnj306_Amberscale",
        150,
        "",
        0,
        (-543.790, 5.000, -511.350, 0.000),
        (110262,),
    ),
    (
        1090008,
        "Cnj306_Escort_Entry",
        152,
        "",
        0,
        (-1067.000, 20.258, -1765.000, 0.000),
        (110262,),
    ),
    (
        1000505,
        "Cnj306_Morys",
        150,
        AREA,
        0,
        (-583.000, 5.000, -440.000, 0.000),
        (110262,),
    ),
    (
        1090008,
        "Cnj306_Wolf_Entry",
        150,
        AREA,
        0,
        (-580.000, 5.000, -444.000, 0.000),
        (110262,),
    ),
)


def _spawn_id(cur, row) -> int | None:
    class_id, unique_id, zone_id, area, level = row[:5]
    cur.execute(
        "SELECT id FROM `actor_spawn_locations` WHERE actor_class_id = ? "
        "AND unique_id = ? AND zone_id = ? AND private_area_name = ? "
        "AND private_area_level = ?",
        (class_id, unique_id, zone_id, area, level),
    )
    found = cur.fetchone()
    return None if found is None else found[0]


def _gate_key_is_single(cur) -> bool:
    cur.execute(
        "SELECT COUNT(*) FROM information_schema.statistics "
        "WHERE table_schema = DATABASE() AND table_name = ? "
        "AND index_name = 'PRIMARY'",
        (GATES,),
    )
    return cur.fetchone()[0] == 1


def _gate_missing(cur, spawn_id: int, quest_id: int) -> bool:
    cur.execute(
        "SELECT 1 FROM `actor_spawn_quest_gates` "
        "WHERE spawn_location_id = ? AND quest_id = ?",
        (spawn_id, quest_id),
    )
    return cur.fetchone() is None


def _row_missing(cur, row) -> bool:
    spawn_id = _spawn_id(cur, row)
    return spawn_id is None or any(
        _gate_missing(cur, spawn_id, quest_id) for quest_id in row[6]
    )


def _talker_unregistered(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM `actor_class` WHERE id = ? AND event_conditions IS NULL",
        (TALKER_CLASS_ID,),
    )
    return cur.fetchone() is not None


def migration_name() -> str:
    return "add the class quest placements"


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
    return (
        _gate_key_is_single(cur)
        or _talker_unregistered(cur)
        or any(_row_missing(cur, row) for row in ROWS)
    )


def migrate(cur, db) -> None:
    # The key changes first: a placement with several quests needs several rows.
    if _gate_key_is_single(cur):
        cur.execute(
            "ALTER TABLE `actor_spawn_quest_gates` DROP PRIMARY KEY, "
            "ADD PRIMARY KEY (`spawn_location_id`, `quest_id`)"
        )
    if _talker_unregistered(cur):
        cur.execute(
            "UPDATE `actor_class` SET event_conditions = ? WHERE id = ?",
            (TALKER_CONDITIONS, TALKER_CLASS_ID),
        )
    for row in ROWS:
        class_id, unique_id, zone_id, area, level, position, quest_ids = row
        spawn_id = _spawn_id(cur, row)
        if spawn_id is None:
            cur.execute(
                "INSERT INTO `actor_spawn_locations` (actor_class_id, unique_id, "
                "zone_id, private_area_name, private_area_level, position_x, "
                "position_y, position_z, rotation, actor_state, animation_id) "
                "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, 0, 0)",
                (class_id, unique_id, zone_id, area, level, *position),
            )
            spawn_id = _spawn_id(cur, row)
        for quest_id in quest_ids:
            if _gate_missing(cur, spawn_id, quest_id):
                cur.execute(
                    "INSERT INTO `actor_spawn_quest_gates` "
                    "(spawn_location_id, quest_id) VALUES (?, ?)",
                    (spawn_id, quest_id),
                )
