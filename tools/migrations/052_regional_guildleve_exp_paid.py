"""Add `chara_quest_guildleve_regional.exp_paid`."""

TABLE = "chara_quest_guildleve_regional"
COLUMN = "exp_paid"


def migration_name() -> str:
    return "add regional guildleve paid EXP flag"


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
    # No backfill: an existing completed row has not been paid its EXP.
    cur.execute(
        f"ALTER TABLE `{TABLE}` ADD COLUMN `{COLUMN}` tinyint(1) unsigned NOT NULL "
        "DEFAULT 0 COMMENT 'class EXP was paid at completion' "
        "AFTER `clear_seconds`"
    )
