"""Give the guildleve enemy and ally actor classes a class path and property flags.

The values are calibration. No retail evidence records them.
"""

TABLE = "actor_class"
CLASS_PATH = "/Chara/Npc/Monster/Fighter/FighterEnemyPugilistStandard"
PROPERTY_FLAGS = 23
CLASS_IDS = (
    2280107,
    2280108,
    2280109,
    2280110,
    2280111,
    2280117,
    2280121,
    2280122,
    2280125,
    2280131,
    2280132,
    2280133,
    2280146,
    2280194,
    2280195,
    2280203,
    2280207,
    2280211,
    2289044,
    2290096,
    2290097,
)

# Only rows still in the unfilled shape are changed.
_UNFILLED = (
    f"id IN ({', '.join(str(class_id) for class_id in CLASS_IDS)}) "
    "AND class_path = '' AND property_flags = 0"
)


def migration_name() -> str:
    return "give guildleve enemy actor classes property flags"


def check_preconditions(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.tables "
        "WHERE table_schema = DATABASE() AND table_name = ?",
        (TABLE,),
    )
    return cur.fetchone() is not None


def needs_to_run(cur) -> bool:
    cur.execute(f"SELECT 1 FROM `{TABLE}` WHERE {_UNFILLED} LIMIT 1")
    return cur.fetchone() is not None


def migrate(cur, db) -> None:
    cur.execute(
        f"UPDATE `{TABLE}` SET class_path = ?, property_flags = ? WHERE {_UNFILLED}",
        (CLASS_PATH, PROPERTY_FLAGS),
    )
