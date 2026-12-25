"""Match monster spell cast times and monster skill cast times and TP costs to client data."""

TABLE = "actions"

# (action id, column, previous value, new value) from
# xivl-client-data:derived/command_battle_params.csv. A row holding another value
# is left alone.
SPELL_CAST_TIMES = (
    (28593, 0, 3000),
    (28622, 0, 4000),
    (28630, 0, 1500),
    (28632, 0, 1500),
    (28634, 3000, 2000),
    (28636, 0, 1000),
    (28638, 0, 2000),
    (28640, 0, 1000),
    (28938, 0, 3000),
    (28953, 0, 3000),
    (28967, 0, 3000),
    (28979, 0, 3000),
)
SKILL_TP_COSTS = (
    (23028, 1000, 0),
    (23144, 0, 1000),
    (23311, 0, 1000),
    (23312, 0, 1000),
    (23315, 0, 1000),
    (23526, 1000, 0),
    (23528, 1000, 0),
    (23530, 1000, 0),
)
# Ability rows no live behaviour was found to use.
ABILITY_CAST_TIMES = (
    (23012, 3000, 2000),
    (23017, 3000, 1000),
    (23018, 3000, 1000),
    (23019, 3000, 1000),
    (23046, 3000, 2000),
    (23133, 3000, 0),
    (23142, 3000, 2000),
    (23152, 3000, 2000),
    (23223, 3000, 0),
)
# Mob skills seeded at 3000 ms whose sheet cast time is 0.
INSTANT_SKILLS = (
    23001,
    23027,
    23028,
    23034,
    23055,
    23056,
    23064,
    23119,
    23151,
    23187,
    23250,
    23254,
    23262,
    23314,
    23450,
)

CHANGES = (
    tuple(
        (action_id, "cast_time", previous, value)
        for action_id, previous, value in SPELL_CAST_TIMES + ABILITY_CAST_TIMES
    )
    + tuple(
        (action_id, "tp_cost", previous, value)
        for action_id, previous, value in SKILL_TP_COSTS
    )
    + tuple((action_id, "cast_time", 3000, 0) for action_id in INSTANT_SKILLS)
)


def migration_name() -> str:
    return "match monster command cast times and TP costs"


def check_preconditions(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.tables "
        "WHERE table_schema = DATABASE() AND table_name = ?",
        (TABLE,),
    )
    return cur.fetchone() is not None


def needs_to_run(cur) -> bool:
    for action_id, column, previous, _ in CHANGES:
        cur.execute(
            f"SELECT 1 FROM `{TABLE}` WHERE `id` = ? AND `{column}` = ?",
            (action_id, previous),
        )
        if cur.fetchone() is not None:
            return True
    return False


def migrate(cur, db) -> None:
    for action_id, column, previous, value in CHANGES:
        cur.execute(
            f"UPDATE `{TABLE}` SET `{column}` = ? WHERE `id` = ? AND `{column}` = ?",
            (value, action_id, previous),
        )
