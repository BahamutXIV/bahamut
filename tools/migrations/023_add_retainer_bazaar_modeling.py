"""Add `retainers.bazaar_modeling`."""

TABLE = "retainers"
COLUMN = "bazaar_modeling"


def migration_name() -> str:
    return "add retainer bazaar modeling"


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
        f"ALTER TABLE `{TABLE}` ADD COLUMN `{COLUMN}` "
        "tinyint(1) unsigned NOT NULL DEFAULT 0 AFTER `level`"
    )
