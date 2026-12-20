"""Set Protect and Curaga to 20 yalms and Fire, Flare, Swiftsong and archer Wide Volley to 5."""

# (id, earlier seeded radius, ruled radius): player Protect, Curaga, mob Protect
# and Curaga, then player Swiftsong, Fire, Flare and archer Wide Volley. A row
# holding another value is left alone.
SEEDED_RADII = (
    (27351, 8, 20),
    (27348, 8, 20),
    (29015, 5, 20),
    (29016, 5, 20),
    (29017, 5, 20),
    (29046, 8, 20),
    (29047, 8, 20),
    (27226, 8, 5),
    (27310, 8, 5),
    (27318, 8, 5),
    (27230, 8, 5),
)


def migration_name() -> str:
    return "set ruled area radii"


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
