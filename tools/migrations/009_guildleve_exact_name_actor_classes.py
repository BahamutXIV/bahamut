"""Give the exact-name guildleve enemy classes a class path and property flags.

Each class carries the catalog name of a leve aim. The class paths and flags are
CALIBRATION. No retail evidence records them: the paths follow the sibling
classes of the same family (the leve dodo, the cyclops, the humanoid fighters)
and the flags are the guildleve enemy value of migration 008.
"""

TABLE = "actor_class"
PROPERTY_FLAGS = 23
CYCLOPS = "/Chara/Npc/Monster/Cyclops/CyclopsNormalRaidR0D4"
CLASS_PATHS = {
    2210701: CYCLOPS,
    2210702: CYCLOPS,
    2280101: "/Chara/Npc/Monster/Fighter/FighterEnemyGladiatorStandard",
    2280105: "/Chara/Npc/Monster/Fighter/FighterEnemyArcherStandard",
    2280147: "/Chara/Npc/Monster/Fighter/FighterEnemyPugilistStandard",
    9111237: "/Chara/Npc/Monster/Dodo/DodoStandard",
}

# Only rows still in the unfilled shape are changed.
_UNFILLED = (
    f"id IN ({', '.join(str(class_id) for class_id in CLASS_PATHS)}) "
    "AND class_path = ''"
)


def migration_name() -> str:
    return "give exact-name guildleve enemy classes a path and flags"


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
    for class_id, class_path in CLASS_PATHS.items():
        cur.execute(
            f"UPDATE `{TABLE}` SET class_path = ?, property_flags = ? "
            "WHERE id = ? AND class_path = ''",
            (class_path, PROPERTY_FLAGS, class_id),
        )
