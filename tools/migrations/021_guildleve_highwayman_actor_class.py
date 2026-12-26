"""Give the amateur highwayman leve class a class path and property flags.

The path follows the sibling humanoid fighters and the flags are the guildleve
enemy value of migration 008. Both are CALIBRATION.
"""

TABLE = "actor_class"
CLASS_ID = 2280103
CLASS_PATH = "/Chara/Npc/Monster/Fighter/FighterEnemyGladiatorStandard"
PROPERTY_FLAGS = 23


def migration_name() -> str:
    return "give the amateur highwayman leve class a path and flags"


def check_preconditions(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.tables "
        "WHERE table_schema = DATABASE() AND table_name = ?",
        (TABLE,),
    )
    return cur.fetchone() is not None


def needs_to_run(cur) -> bool:
    cur.execute(
        f"SELECT 1 FROM `{TABLE}` WHERE id = ? AND class_path = '' LIMIT 1",
        (CLASS_ID,),
    )
    return cur.fetchone() is not None


def migrate(cur, db) -> None:
    cur.execute(
        f"UPDATE `{TABLE}` SET class_path = ?, property_flags = ? "
        "WHERE id = ? AND class_path = ''",
        (CLASS_PATH, PROPERTY_FLAGS, CLASS_ID),
    )
