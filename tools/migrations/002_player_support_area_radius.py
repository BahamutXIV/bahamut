"""Set the support spells and songs to the client sheet area radius."""

# (id, earlier seeded radius, sheet radius): player Curaga, Protect, Swiftsong,
# the three bard songs and Battle Voice, then mob Protect and Curaga. A row
# holding another value is left alone.
SEEDED_RADII = (
    (27226, 20, 8),
    (27227, 20, 8),
    (27237, 20, 8),
    (27238, 20, 8),
    (27239, 20, 8),
    (27348, 15, 8),
    (27351, 20, 8),
    (29015, 20, 5),
    (29016, 20, 5),
    (29017, 20, 5),
    (29046, 15, 8),
    (29047, 15, 8),
)


def migration_name() -> str:
    return "set support area radius"


def check_preconditions(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.tables "
        "WHERE table_schema = DATABASE() AND table_name = ?",
        ("actions",),
    )
    return cur.fetchone() is not None


def needs_to_run(cur) -> bool:
    for action_id, seeded, _ in SEEDED_RADII:
        cur.execute(
            "SELECT 1 FROM `actions` WHERE `id` = ? AND `aoe_range` = ?",
            (action_id, seeded),
        )
        if cur.fetchone() is not None:
            return True
    return False


def migrate(cur, db) -> None:
    for action_id, seeded, radius in SEEDED_RADII:
        cur.execute(
            "UPDATE `actions` SET `aoe_range` = ? WHERE `id` = ? AND `aoe_range` = ?",
            (radius, action_id, seeded),
        )
