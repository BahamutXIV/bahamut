"""Add the Crafter's Grace status and move the catalyst ability off Gatherer's Grace."""

TABLE = "actions"
STATUS_TABLE = "status_effects"

ACTION_ID = 29742
# Fingerprints of the Gods: 223199 is the gatherer EXP status of the manuals.
PREVIOUS_STATUS = 223199
STATUS = 230113

# id, name, flags, overwrite, tick_ms, hidden, silent_on_gain, silent_on_loss,
# gain text, loss text
STATUS_ROWS = (
    (223198, "crafters_grace", 9, 2, 0, 0, 0, 0, 30328, 30331),
    (STATUS, "fingerprints_of_the_gods", 9, 2, 0, 1, 1, 1, 30328, 30331),
)


def migration_name() -> str:
    return "add company manual statuses"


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


def _status_missing(cur, status_id) -> bool:
    cur.execute(f"SELECT 1 FROM `{STATUS_TABLE}` WHERE `id` = ?", (status_id,))
    return cur.fetchone() is None


def needs_to_run(cur) -> bool:
    cur.execute(
        f"SELECT 1 FROM `{TABLE}` WHERE `id` = ? AND `status_id` = ?",
        (ACTION_ID, PREVIOUS_STATUS),
    )
    if cur.fetchone() is not None:
        return True
    return any(_status_missing(cur, row[0]) for row in STATUS_ROWS)


def migrate(cur, db) -> None:
    for row in STATUS_ROWS:
        if _status_missing(cur, row[0]):
            cur.execute(
                f"INSERT INTO `{STATUS_TABLE}` VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
                row,
            )
    cur.execute(
        f"UPDATE `{TABLE}` SET `status_id` = ? WHERE `id` = ? AND `status_id` = ?",
        (STATUS, ACTION_ID, PREVIOUS_STATUS),
    )
