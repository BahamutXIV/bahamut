"""Let Esuna remove Magic Evasion Down and keep dispels off it."""

TABLE = "status_effects"

# (status id, earlier seeded flags, new flags). A row holding other flags is left alone.
STATUS_FLAGS = ((223243, 9, 21),)


def migration_name() -> str:
    return "make magic evasion down an esuna enfeeble"


def check_preconditions(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.tables "
        "WHERE table_schema = DATABASE() AND table_name = ?",
        (TABLE,),
    )
    return cur.fetchone() is not None


def needs_to_run(cur) -> bool:
    for status_id, seeded, _ in STATUS_FLAGS:
        cur.execute(
            f"SELECT 1 FROM `{TABLE}` WHERE `id` = ? AND `flags` = ?",
            (status_id, seeded),
        )
        if cur.fetchone() is not None:
            return True
    return False


def migrate(cur, db) -> None:
    for status_id, seeded, flags in STATUS_FLAGS:
        cur.execute(
            f"UPDATE `{TABLE}` SET `flags` = ? WHERE `id` = ? AND `flags` = ?",
            (flags, status_id, seeded),
        )
