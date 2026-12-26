"""Bind the three chocobo caravan leader classes to the caravan guide script.

The classes carry the leaders' display names. The class binding is an inference:
no retail record joins these classes to a class path.
"""

TABLE = "actor_class"
CLASS_PATH = "/Chara/Npc/Populace/PopulaceCaravanGuide"
CLASS_IDS = (1500290, 1500291, 1500292)
PROPERTY_FLAGS = 19
EVENT_CONDITIONS = (
    '{"talkEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"talkDefault"}],'
    '"noticeEventConditions":[{"unknown1":0,"unknown2":1,"conditionName":"noticeEvent"}]}'
)

# Only rows still in the unfilled shape are changed.
_UNFILLED = (
    f"id IN ({', '.join(str(class_id) for class_id in CLASS_IDS)}) AND class_path = ''"
)


def migration_name() -> str:
    return "bind caravan leader actor classes"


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
        f"UPDATE `{TABLE}` SET class_path = ?, property_flags = ?, event_conditions = ? "
        f"WHERE {_UNFILLED}",
        (CLASS_PATH, PROPERTY_FLAGS, EVENT_CONDITIONS),
    )
