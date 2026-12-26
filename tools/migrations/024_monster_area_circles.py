"""Make monster area commands target-centred circles."""

TABLE = "actions"

# The radius reading of the client effect range column is an inference. A row
# that already has an area shape or radius is left alone.
SPELL_IDS = (
    28593,
    28622,
    28630,
    28632,
    28634,
    28636,
    28638,
    28640,
    28938,
    28953,
    28967,
    28979,
)
SKILL_IDS = (23087, 23088, 23117, 23118, 23185, 23245, 23276, 23314)

# (action id, radius in yalms).
AREAS = tuple((action_id, 5) for action_id in SPELL_IDS) + tuple(
    (action_id, 8) for action_id in SKILL_IDS
)


def migration_name() -> str:
    return "make monster area commands target-centred circles"


def check_preconditions(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.tables "
        "WHERE table_schema = DATABASE() AND table_name = ?",
        (TABLE,),
    )
    return cur.fetchone() is not None


def needs_to_run(cur) -> bool:
    for action_id, _ in AREAS:
        cur.execute(
            f"SELECT 1 FROM `{TABLE}` WHERE `id` = ? AND `aoe_type` = 0 "
            "AND `aoe_range` = 0",
            (action_id,),
        )
        if cur.fetchone() is not None:
            return True
    return False


def migrate(cur, db) -> None:
    for action_id, radius in AREAS:
        cur.execute(
            f"UPDATE `{TABLE}` SET `aoe_type` = 1, `aoe_range` = ?, `aoe_target` = 0 "
            "WHERE `id` = ? AND `aoe_type` = 0 AND `aoe_range` = 0",
            (radius, action_id),
        )
