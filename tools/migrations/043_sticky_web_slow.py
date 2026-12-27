"""Give Sticky Web the Slow it inflicts."""

TABLE = "actions"
SKILL_ID = 23294
# Slow from xivl-captures:studies/elemen-bestiary/derived/mob-skill-list.csv.
# The duration and the chance are CALIBRATION.
STATUS_ID = 223003
STATUS_DURATION = 30
STATUS_CHANCE = 0.5


def migration_name() -> str:
    return "give sticky web its slow"


def check_preconditions(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.tables "
        "WHERE table_schema = DATABASE() AND table_name = ?",
        (TABLE,),
    )
    return cur.fetchone() is not None


def needs_to_run(cur) -> bool:
    cur.execute(f"SELECT 1 FROM {TABLE} WHERE id = ? AND status_id = 0", (SKILL_ID,))
    return cur.fetchone() is not None


def migrate(cur, db) -> None:
    cur.execute(
        f"UPDATE {TABLE} SET status_id = ?, status_duration = ?, status_chance = ? "
        "WHERE id = ? AND status_id = 0",
        (STATUS_ID, STATUS_DURATION, STATUS_CHANCE, SKILL_ID),
    )
