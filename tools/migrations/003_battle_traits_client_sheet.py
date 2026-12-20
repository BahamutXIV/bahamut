"""Match four trait rows to the client sheet and the block rate trait modifier."""

TABLE = "battle_traits"

# (trait id, column, previous value, sheet value)
CHANGES = (
    (27168, "bonus", 10, 8),
    (27290, "bonus", 10, 12),
    (27326, "level", 28, 32),
    (27368, "level", 18, 28),
    # Block (41) cuts damage, block rate (40) is what the trait raises.
    (27167, "modifier", 41, 40),
)


def migration_name() -> str:
    return "match battle trait rows to the client sheet"


def check_preconditions(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.tables "
        "WHERE table_schema = DATABASE() AND table_name = ?",
        (TABLE,),
    )
    return cur.fetchone() is not None


def needs_to_run(cur) -> bool:
    for trait_id, column, previous, _ in CHANGES:
        cur.execute(
            f"SELECT 1 FROM `{TABLE}` WHERE `id` = ? AND `{column}` = ?",
            (trait_id, previous),
        )
        if cur.fetchone() is not None:
            return True
    return False


def migrate(cur, db) -> None:
    for trait_id, column, previous, value in CHANGES:
        cur.execute(
            f"UPDATE `{TABLE}` SET `{column}` = ? WHERE `id` = ? AND `{column}` = ?",
            (value, trait_id, previous),
        )
