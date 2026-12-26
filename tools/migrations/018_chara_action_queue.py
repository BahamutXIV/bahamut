"""Add `chara.action_queue_enabled`, on for existing characters."""

TABLE = "chara"
COLUMN = "action_queue_enabled"


def migration_name() -> str:
    return "add chara action queue setting"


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
    if needs_to_run(cur):
        cur.execute(
            f"ALTER TABLE `{TABLE}` ADD COLUMN `{COLUMN}` tinyint(1) unsigned "
            "NOT NULL DEFAULT 1 AFTER `main_hand_hidden`"
        )
