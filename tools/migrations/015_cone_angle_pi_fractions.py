"""Convert cone angles to fractions of pi."""

TABLE = "actions"

# (action id, angle held, fraction of pi). A row holding another angle is left alone.
CHANGES = tuple(
    (action_id, seeded, value)
    for seeded, value, action_ids in (
        (0.7854, 0.25, (23022, 23023, 23478, 23479)),
        (
            1.5708,
            0.5,
            (
                23024,
                23028,
                23030,
                23038,
                23039,
                23063,
                23105,
                23231,
                23281,
                23285,
                23286,
                23343,
                23982,
                28957,
                28959,
                28960,
                28982,
                28984,
            ),
        ),
        (2.0944, 0.6666682, (23440, 23441, 23642, 23643)),
        # Romp takes the same 120 degree width.
        (1, 0.6666682, (23123,)),
    )
    for action_id in action_ids
)


def migration_name() -> str:
    return "hold cone angles as fractions of pi"


def check_preconditions(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.tables "
        "WHERE table_schema = DATABASE() AND table_name = ?",
        (TABLE,),
    )
    return cur.fetchone() is not None


def needs_to_run(cur) -> bool:
    for action_id, seeded, _ in CHANGES:
        cur.execute(
            f"SELECT 1 FROM `{TABLE}` WHERE `id` = ? "
            "AND ABS(`aoe_cone_angle` - ?) < 0.00001",
            (action_id, seeded),
        )
        if cur.fetchone() is not None:
            return True
    return False


def migrate(cur, db) -> None:
    for action_id, seeded, value in CHANGES:
        cur.execute(
            f"UPDATE `{TABLE}` SET `aoe_cone_angle` = ? "
            "WHERE `id` = ? AND ABS(`aoe_cone_angle` - ?) < 0.00001",
            (value, action_id, seeded),
        )
