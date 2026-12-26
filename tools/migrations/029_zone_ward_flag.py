"""Add `zones.is_ward` and mark the ward zones."""

TABLE = "zones"
COLUMN = "is_ward"
WARD_ZONE_IDS = (134, 140, 160, 161, 180, 181)


def migration_name() -> str:
    return "add zones ward flag"


def check_preconditions(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.tables "
        "WHERE table_schema = DATABASE() AND table_name = ?",
        (TABLE,),
    )
    return cur.fetchone() is not None


def needs_to_run(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.columns WHERE table_schema = DATABASE() "
        "AND table_name = ? AND column_name = ?",
        (TABLE, COLUMN),
    )
    return cur.fetchone() is None


def migrate(cur, db) -> None:
    cur.execute(
        f"ALTER TABLE `{TABLE}` ADD COLUMN `{COLUMN}` tinyint(1) unsigned "
        "NOT NULL DEFAULT 0 AFTER `is_inn`"
    )
    cur.execute(
        f"UPDATE `{TABLE}` SET `{COLUMN}` = 1 WHERE id IN (?, ?, ?, ?, ?, ?)",
        WARD_ZONE_IDS,
    )
