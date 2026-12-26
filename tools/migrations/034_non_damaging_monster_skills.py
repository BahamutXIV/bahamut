"""Stop potency damage on monster skills that deal none."""

TABLE = "actions"
PREVIOUS_TYPE = 2
STATUS_TYPE = 4

# No damage class in xivl-client-data:derived/command_battle_params.csv and no
# damage in xivl-captures:studies/elemen-bestiary/derived/mob-skill-list.csv.
SKILL_IDS = (
    23011,
    23023,
    23034,
    23062,
    23081,
    23094,
    23097,
    23119,
    23140,
    23143,
    23156,
    23157,
    23160,
    23161,
    23162,
    23163,
    23164,
    23165,
    23189,
    23190,
    23196,
    23229,
    23236,
    23259,
    23264,
    23269,
    23306,
    23380,
    23396,
    23560,
)


def migration_name() -> str:
    return "stop damage on non-damaging monster skills"


def check_preconditions(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.tables "
        "WHERE table_schema = DATABASE() AND table_name = ?",
        (TABLE,),
    )
    return cur.fetchone() is not None


def needs_to_run(cur) -> bool:
    for skill_id in SKILL_IDS:
        cur.execute(
            f"SELECT 1 FROM {TABLE} WHERE id = ? AND action_type = ? LIMIT 1",
            (skill_id, PREVIOUS_TYPE),
        )
        if cur.fetchone() is not None:
            return True
    return False


def migrate(cur, db) -> None:
    for skill_id in SKILL_IDS:
        cur.execute(
            f"UPDATE {TABLE} SET action_type = ? WHERE id = ? AND action_type = ?",
            (STATUS_TYPE, skill_id, PREVIOUS_TYPE),
        )
