"""Make three camp repair merchants talkable.

The values are those of the other camp repairers.
"""

TABLE = "actor_class"
CLASS_IDS = (1500240, 1500253, 1500263)
CLASS_PATH = "/Chara/Npc/Populace/PopulaceItemRepairer"
PROPERTY_FLAGS = 19
EVENT_CONDITIONS = (
    '{"talkEventConditions":[{"unknown1":4,"unknown2":0,'
    '"conditionName":"talkDefault"}],'
    '"noticeEventConditions":[{"unknown1":0,"unknown2":1,'
    '"conditionName":"noticeEvent"}]}'
)

# Only rows still in the unfilled shape are changed.
_UNFILLED = f"id IN ({', '.join(map(str, CLASS_IDS))}) AND class_path = ''"


def migration_name() -> str:
    return "make three camp repair merchants talkable"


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
        f"UPDATE `{TABLE}` SET class_path = ?, property_flags = ?, "
        f"event_conditions = ? WHERE {_UNFILLED}",
        (CLASS_PATH, PROPERTY_FLAGS, EVENT_CONDITIONS),
    )
