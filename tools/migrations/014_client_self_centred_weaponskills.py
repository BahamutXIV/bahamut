"""Aim the caster-centred area weaponskills at the caster, as the client does."""

TABLE = "actions"

# Aura Pulse, War Drum, Steel Cyclone, Whirlwind, Leg Sweep and Ring of Talons.
# A row holding another main target is left alone.
ACTION_IDS = (27113, 27157, 27192, 27197, 27270, 27277)
SEEDED = 768
SELF = 31


def migration_name() -> str:
    return "aim self-centred weaponskills at the caster"


def check_preconditions(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.tables "
        "WHERE table_schema = DATABASE() AND table_name = ?",
        (TABLE,),
    )
    return cur.fetchone() is not None


def needs_to_run(cur) -> bool:
    for action_id in ACTION_IDS:
        cur.execute(
            f"SELECT 1 FROM `{TABLE}` WHERE `id` = ? AND `main_target` = ?",
            (action_id, SEEDED),
        )
        if cur.fetchone() is not None:
            return True
    return False


def migrate(cur, db) -> None:
    for action_id in ACTION_IDS:
        cur.execute(
            f"UPDATE `{TABLE}` SET `main_target` = ? "
            "WHERE `id` = ? AND `main_target` = ?",
            (SELF, action_id, SEEDED),
        )
