"""Set the client area radius of two weaponskills and make two mob skills Berserk."""

TABLE = "actions"
STATUS_TABLE = "status_effects"

# (action id, column, previous value, new value)
CHANGES = (
    # Steel Cyclone and Whirlwind follow the client range.
    (27192, "aoe_range", 8, 10),
    (27197, "aoe_range", 8, 10),
    # Rage of the Deep and Alpine Fury grant the caster status 223160.
    *(
        (action_id, column, previous, value)
        for action_id in (23061, 23092)
        for column, previous, value in (
            ("action_type", 2, 4),
            ("status_id", 0, 223160),
            ("status_duration", 0, 30),
            ("status_chance", 0, 1),
        )
    ),
)

# id, name, flags, overwrite, tick_ms, hidden, silent_on_gain, silent_on_loss,
# gain text, loss text
BERSERK = (223160, "berserk", 9, 2, 0, 0, 0, 0, 30328, 30331)


def migration_name() -> str:
    return "set two weaponskill radii and add mob Berserk"


def check_preconditions(cur) -> bool:
    for table in (TABLE, STATUS_TABLE):
        cur.execute(
            "SELECT 1 FROM information_schema.tables "
            "WHERE table_schema = DATABASE() AND table_name = ?",
            (table,),
        )
        if cur.fetchone() is None:
            return False
    return True


def _status_missing(cur) -> bool:
    cur.execute(f"SELECT 1 FROM `{STATUS_TABLE}` WHERE `id` = ?", (BERSERK[0],))
    return cur.fetchone() is None


def needs_to_run(cur) -> bool:
    for action_id, column, previous, _ in CHANGES:
        cur.execute(
            f"SELECT 1 FROM `{TABLE}` WHERE `id` = ? AND `{column}` = ?",
            (action_id, previous),
        )
        if cur.fetchone() is not None:
            return True
    return _status_missing(cur)


def migrate(cur, db) -> None:
    for action_id, column, previous, value in CHANGES:
        cur.execute(
            f"UPDATE `{TABLE}` SET `{column}` = ? WHERE `id` = ? AND `{column}` = ?",
            (value, action_id, previous),
        )
    if _status_missing(cur):
        cur.execute(
            f"INSERT INTO `{STATUS_TABLE}` VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
            BERSERK,
        )
