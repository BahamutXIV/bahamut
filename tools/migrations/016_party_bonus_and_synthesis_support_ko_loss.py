"""Keep the party bonuses through a KO and drop Synthesis Support on one."""

TABLE = "status_effects"

# (status id, earlier seeded flags, new flags). A row holding other flags is left alone.
STATUS_FLAGS = (
    (223193, 9, 8),
    (223194, 9, 8),
    (230001, 0, 1),
)


def migration_name() -> str:
    return "match client party bonus and synthesis support KO loss"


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
