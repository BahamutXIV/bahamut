"""Make the dungeon and stronghold doors six-value map-object doors."""

TABLES = ("actor_spawn_locations", "spawn_actor_replays")

DOOR_CLASS_ID = 5900004
REPLAY_KIND = 1

# Zone, client layout, unique id prefix and the instances that end it.
GROUPS = (
    (131, 111, "Mistbeard_Cove_Door_", (3616, 3617, *range(3619, 3628))),
    (
        137,
        116,
        "Ughamaro_Door_",
        (490, 492, 493, *range(495, 501), 1114, 1116, 1124, 1132, 1280),
    ),
    (143, 201, "Natalan_Gate_", tuple(range(4001, 4010))),
    (157, 311, "Muntuy_Cellars_Door_", tuple(range(3156, 3174))),
    # 15834 passes one way only whatever its state, so it keeps its old row.
    (174, 405, "Zaharak_Door_", (5841, 5842, 5843, *range(15835, 15841))),
    (176, 412, "Nanawa_Mines_Door_", (2717, 2718, 2719, *range(2722, 2732))),
    (176, 412, "Nanawa_Mines_Door_Entrance_", (2720,)),
    (178, 414, "Copperbell_Mines_Door_", (2645, 2652, 2658, 2661)),
)

# The floor of each U'Ghamaro door, by instance.
UGHAMARO_Y = {
    490: -11.943,
    492: -11.943,
    493: -19.943,
    495: -11.943,
    496: -11.760,
    497: -11.943,
    498: -11.734,
    499: -11.943,
    500: -11.943,
    1114: -12.088,
    1116: -11.679,
    1124: -12.288,
    1132: -12.041,
    1280: -11.857,
}


def _door_updates(cur) -> list[tuple[int, float | None, tuple | None, tuple]]:
    """Return spawn id, stale height, current replay row and wanted row."""
    updates = []
    for zone_id, layout, prefix, instances in GROUPS:
        for instance in instances:
            cur.execute(
                "SELECT id, actor_class_id, position_y FROM `actor_spawn_locations` "
                "WHERE unique_id = ? AND zone_id = ? AND private_area_name = '' "
                "AND private_area_level = 0",
                (f"{prefix}{instance}", zone_id),
            )
            spawn = cur.fetchone()
            if spawn is None:
                continue
            spawn_id, class_id, position_y = spawn
            cur.execute(
                "SELECT replay_kind, map_obj_layout, map_obj_instance, "
                "opening_active_target FROM `spawn_actor_replays` "
                "WHERE spawn_location_id = ?",
                (spawn_id,),
            )
            row = cur.fetchone()
            replay = None if row is None else tuple(row)
            wanted = (REPLAY_KIND, layout, instance, 0)
            height = UGHAMARO_Y.get(instance) if zone_id == 137 else None
            if height is not None and abs(float(position_y) - height) < 0.01:
                height = None
            if class_id != DOOR_CLASS_ID or height is not None or replay != wanted:
                updates.append((spawn_id, height, replay, wanted))
    return updates


def migration_name() -> str:
    return "make the approach doors six-value map-object doors"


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
    return bool(_door_updates(cur))


def migrate(cur, db) -> None:
    for spawn_id, height, replay, wanted in _door_updates(cur):
        cur.execute(
            "UPDATE `actor_spawn_locations` SET actor_class_id = ? WHERE id = ?",
            (DOOR_CLASS_ID, spawn_id),
        )
        if height is not None:
            cur.execute(
                "UPDATE `actor_spawn_locations` SET position_y = ? WHERE id = ?",
                (height, spawn_id),
            )
        if replay is None:
            cur.execute(
                "INSERT INTO `spawn_actor_replays` (spawn_location_id, replay_kind, "
                "map_obj_layout, map_obj_instance, opening_active_target) "
                "VALUES (?, ?, ?, ?, ?)",
                (spawn_id, *wanted),
            )
        elif replay != wanted:
            cur.execute(
                "UPDATE `spawn_actor_replays` SET replay_kind = ?, "
                "map_obj_layout = ?, map_obj_instance = ?, "
                "opening_active_target = ? WHERE spawn_location_id = ?",
                (*wanted, spawn_id),
            )
