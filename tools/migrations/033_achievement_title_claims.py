"""Add achievement title claims and keep every title already completed."""


def migration_name() -> str:
    return "add achievement title claims and keep completed titles"


def _has_column(cur, column: str) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.columns WHERE table_schema = DATABASE() "
        "AND table_name = 'chara_achievements' AND column_name = ?",
        (column,),
    )
    return cur.fetchone() is not None


def check_preconditions(cur) -> bool:
    return _has_column(cur, "reward_claimed_at")


def needs_to_run(cur) -> bool:
    return not _has_column(cur, "title_claimed_at")


def migrate(cur, db) -> None:
    if not _has_column(cur, "title_claimed_at_pending"):
        cur.execute(
            "ALTER TABLE chara_achievements "
            "ADD COLUMN `title_claimed_at_pending` int(10) unsigned DEFAULT NULL "
            "AFTER `reward_claimed_at`"
        )
    # Every completed row, since the value is read only for rows that hold a title.
    cur.execute(
        "UPDATE chara_achievements SET title_claimed_at_pending = UNIX_TIMESTAMP() "
        "WHERE completed_at IS NOT NULL AND title_claimed_at_pending IS NULL"
    )
    # The rename commits last and marks the migration done.
    cur.execute(
        "ALTER TABLE chara_achievements CHANGE `title_claimed_at_pending` "
        "`title_claimed_at` int(10) unsigned DEFAULT NULL"
    )
