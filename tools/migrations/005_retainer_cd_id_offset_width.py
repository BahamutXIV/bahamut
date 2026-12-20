"""Widen `retainers.cd_id_offset` to the client's integer16 work field."""

TABLE = "retainers"
COLUMN = "cd_id_offset"


def migration_name() -> str:
    return "widen retainer cd id offset"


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
        "AND table_name = ? AND column_name = ? AND data_type = 'tinyint'",
        (TABLE, COLUMN),
    )
    return cur.fetchone() is not None


def migrate(cur, db) -> None:
    cur.execute(
        f"ALTER TABLE `{TABLE}` MODIFY COLUMN `{COLUMN}` "
        "smallint(5) unsigned NOT NULL DEFAULT 0"
    )
