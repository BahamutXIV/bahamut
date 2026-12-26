"""Leave the Rain of Death stun to its combo."""

TABLE = "actions"
ACTION_ID = 27232
SEEDED_CHANCE = 0.75


def migration_name() -> str:
    return "grant the rain of death stun only on its combo"


def check_preconditions(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.tables "
        "WHERE table_schema = DATABASE() AND table_name = ?",
        (TABLE,),
    )
    return cur.fetchone() is not None


def needs_to_run(cur) -> bool:
    cur.execute(
        f"SELECT 1 FROM `{TABLE}` WHERE `id` = ? "
        "AND ABS(`status_chance` - ?) < 0.00001",
        (ACTION_ID, SEEDED_CHANCE),
    )
    return cur.fetchone() is not None


def migrate(cur, db) -> None:
    cur.execute(
        f"UPDATE `{TABLE}` SET `status_chance` = 0 "
        "WHERE `id` = ? AND ABS(`status_chance` - ?) < 0.00001",
        (ACTION_ID, SEEDED_CHANCE),
    )
