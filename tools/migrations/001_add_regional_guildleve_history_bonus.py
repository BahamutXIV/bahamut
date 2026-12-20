"""Add `chara_quest_guildleve_regional.history_bonus`."""

TABLE = "chara_quest_guildleve_regional"
COLUMN = "history_bonus"


def migration_name() -> str:
    return "add regional guildleve history bonus"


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
        f"ALTER TABLE `{TABLE}` ADD COLUMN `{COLUMN}` tinyint unsigned NOT NULL "
        "DEFAULT 0 COMMENT 'percent a history bonus leve adds to its reward' "
        "AFTER `reward_exp`"
    )
