"""Set Shell and the mob Wide Volley to the client sheet area radius."""

# (id, earlier seeded radius, sheet radius): Shell, Shell II, Shell III, then
# mob Wide Volley and Wide Volley II. A row holding another value is left alone.
SEEDED_RADII = (
    (27518, 8, 5),
    (27519, 8, 5),
    (29019, 20, 5),
    (29020, 20, 5),
    (29021, 20, 5),
)


def migration_name() -> str:
    return "set Shell and Wide Volley area radius"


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
