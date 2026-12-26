"""Add `chara.head_hidden` and `chara.main_hand_hidden`."""

TABLE = "chara"
# Column, then the column it follows in sql/chara.sql.
COLUMNS = (("head_hidden", "gm_badge"), ("main_hand_hidden", "head_hidden"))


def _missing(cur) -> list[tuple[str, str]]:
    missing = []
    for column, after in COLUMNS:
        cur.execute(
            "SELECT 1 FROM information_schema.columns WHERE table_schema = DATABASE() "
            "AND table_name = ? AND column_name = ?",
            (TABLE, column),
        )
        if cur.fetchone() is None:
            missing.append((column, after))
    return missing


def migration_name() -> str:
    return "add chara gear visibility"


def check_preconditions(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.tables "
        "WHERE table_schema = DATABASE() AND table_name = ?",
        (TABLE,),
    )
    return cur.fetchone() is not None


def needs_to_run(cur) -> bool:
    return bool(_missing(cur))


def migrate(cur, db) -> None:
    for column, after in _missing(cur):
        cur.execute(
            f"ALTER TABLE `{TABLE}` ADD COLUMN `{column}` tinyint(1) unsigned "
            f"NOT NULL DEFAULT 0 AFTER `{after}`"
        )
