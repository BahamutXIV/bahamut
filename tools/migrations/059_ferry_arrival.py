"""Stream the departing and approaching coasts on each Strait of Merlthor deck."""

STRAIT = 200
ARRIVAL = 5900013
DEPARTURE = 5900014
LIMSA = (5144, 201)
VESPER_BAY = (5145, 252)
PLACEMENTS = (
    ("Ferry_Route_Thantonoscea", ARRIVAL, 128, LIMSA),
    ("Ferry_Route_Nosceatothan", DEPARTURE, 128, VESPER_BAY),
    ("Ferry_Departure_Limsa", DEPARTURE, -128, LIMSA),
    ("Ferry_Arrival_Vesper_Bay", ARRIVAL, -128, VESPER_BAY),
)


def migration_name() -> str:
    return "pair the ferry coasts on both passenger decks"


def check_preconditions(cur) -> bool:
    for table in ("actor_class", "actor_spawn_locations", "spawn_actor_replays"):
        cur.execute(
            "SELECT 1 FROM information_schema.tables "
            "WHERE table_schema = DATABASE() AND table_name = ?",
            (table,),
        )
        if cur.fetchone() is None:
            return False
    cur.execute(
        "SELECT COUNT(*) FROM actor_class WHERE id IN (?, ?)", (ARRIVAL, DEPARTURE)
    )
    return cur.fetchone()[0] == 2


def _changes(cur):
    changes = []
    for name, class_id, z, coast in PLACEMENTS:
        cur.execute(
            "SELECT s.id, s.unique_id, s.actor_class_id, s.position_x, s.position_y, "
            "s.position_z, r.replay_kind, r.map_obj_layout, r.map_obj_instance, "
            "r.opening_active_target FROM actor_spawn_locations s "
            "LEFT JOIN spawn_actor_replays r ON r.spawn_location_id = s.id "
            "WHERE s.unique_id = ? AND s.zone_id = ? AND s.private_area_name = '' "
            "AND s.private_area_level = 0",
            (name, STRAIT),
        )
        rows = cur.fetchall()
        if len(rows) > 1:
            raise ValueError(f"duplicate ferry coast: {name}")

        spawn_id, current_z, replay = None, None, None
        if rows:
            row = rows[0]
            spawn_id, current_z = row[0], row[5]
            replay = tuple(row[6:]) if row[6] is not None else None
            # Only the original Limsa arrival ever needs to change decks.
            old_deck = name == "Ferry_Route_Thantonoscea" and current_z == -128
            if tuple(row[1:5]) != (name, class_id, 0, 10) or (
                current_z != z and not old_deck
            ):
                raise ValueError(f"custom ferry coast placement: {name}")
            if replay is not None and replay != (1, *coast, 0):
                raise ValueError(f"custom ferry coast replay: {name}")

        if current_z != z or replay is None:
            changes.append((name, class_id, z, coast, spawn_id, current_z, replay))
    return changes


def needs_to_run(cur) -> bool:
    return bool(_changes(cur))


def migrate(cur, db) -> None:
    for name, class_id, z, coast, spawn_id, current_z, replay in _changes(cur):
        if spawn_id is None:
            cur.execute(
                "INSERT INTO actor_spawn_locations "
                "(actor_class_id, unique_id, zone_id, private_area_name, "
                "private_area_level, position_x, position_y, position_z, rotation, "
                "actor_state, animation_id) VALUES (?, ?, ?, '', 0, 0, 10, ?, 0, 0, 0)",
                (class_id, name, STRAIT, z),
            )
            spawn_id = cur.lastrowid
        elif current_z != z:
            cur.execute(
                "UPDATE actor_spawn_locations SET position_z = ? WHERE id = ?",
                (z, spawn_id),
            )
        if replay is None:
            cur.execute(
                "INSERT INTO spawn_actor_replays (spawn_location_id, replay_kind, "
                "map_obj_layout, map_obj_instance, opening_active_target) "
                "VALUES (?, 1, ?, ?, 0)",
                (spawn_id, *coast),
            )
