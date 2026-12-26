"""Make the field merchant Papawazu talkable.

The flags and conditions are the values of the sibling field merchants.
"""

TABLE = "actor_class"
CLASS_ID = 1600114
PROPERTY_FLAGS = 19
EVENT_CONDITIONS = (
    '{"talkEventConditions":[{"unknown1":4,"unknown2":0,'
    '"conditionName":"talkDefault"}],'
    '"noticeEventConditions":[{"unknown1":0,"unknown2":1,'
    '"conditionName":"noticeEvent"}]}'
)

# Only the row still in the unfilled shape is changed.
_UNFILLED = f"id = {CLASS_ID} AND property_flags = 0 AND event_conditions IS NULL"


def migration_name() -> str:
    return "make the Halfstone field merchant talkable"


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
        f"UPDATE `{TABLE}` SET property_flags = ?, event_conditions = ? "
        f"WHERE {_UNFILLED}",
        (PROPERTY_FLAGS, EVENT_CONDITIONS),
    )
