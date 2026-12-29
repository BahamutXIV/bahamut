"""Set the aetheryte and mining point push circles.

Each value is the matching sql/actor_class.sql set.
"""

TABLE = "actor_class"

# Classes 1280062, 1280065 and 1200056 are INFERRED from their class.
AETHERYTE_IDS = (1280061, 1280062, 1280063, 1280064, 1280065, 1280066)
AETHERYTE_CONDITIONS = (
    '{"talkEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"talkDefault"}],'
    '"noticeEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"pushCommand"},'
    '{"unknown1":0,"unknown2":1,"conditionName":"noticeEvent"}],'
    '"pushWithCircleEventConditions":['
    '{"radius":"10.0","outwards":"false","silent":"true","conditionName":"pushCommandIn"},'
    '{"radius":"10.0","outwards":"true","silent":"true","conditionName":"pushCommandOut"}]}'
)

MINING_IDS = (1200052, 1200053, 1200054, 1200055, 1200056, 1200057)
MINING_CONDITIONS = (
    '{"talkEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"talkDefault"}],'
    '"noticeEventConditions":[{"unknown1":6,"unknown2":0,"conditionName":"pushCommand"},'
    '{"unknown1":0,"unknown2":1,"conditionName":"noticeEvent"}],'
    '"pushWithCircleEventConditions":['
    '{"radius":"3.0","height":"30.0","outwards":"false","silent":"true",'
    '"conditionName":"pushCommandIn"},'
    '{"radius":"3.0","height":"30.0","outwards":"true","silent":"true",'
    '"conditionName":"pushCommandOut"}]}'
)

CHILD_IDS = (1280067,)
CHILD_CONDITIONS = (
    '{"talkEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"talkDefault"}],'
    '"noticeEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"pushCommand"},'
    '{"unknown1":0,"unknown2":1,"conditionName":"noticeEvent"}],'
    '"pushWithCircleEventConditions":['
    '{"radius":"3.0","height":"10.0","outwards":"false","silent":"true",'
    '"conditionName":"pushCommandIn"},'
    '{"radius":"3.0","height":"10.0","outwards":"true","silent":"true",'
    '"conditionName":"pushCommandOut"}]}'
)

ROWS = (
    (AETHERYTE_IDS, AETHERYTE_CONDITIONS),
    (MINING_IDS, MINING_CONDITIONS),
    (CHILD_IDS, CHILD_CONDITIONS),
)


def _stale(cur) -> list[tuple[int, str]]:
    stale = []
    for class_ids, conditions in ROWS:
        for class_id in class_ids:
            cur.execute(
                f"SELECT event_conditions FROM `{TABLE}` WHERE id = ?", (class_id,)
            )
            row = cur.fetchone()
            if row is not None and row[0] != conditions:
                stale.append((class_id, conditions))
    return stale


def migration_name() -> str:
    return "set aetheryte and mining point push circles"


def check_preconditions(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.tables "
        "WHERE table_schema = DATABASE() AND table_name = ?",
        (TABLE,),
    )
    return cur.fetchone() is not None


def needs_to_run(cur) -> bool:
    return bool(_stale(cur))


def migrate(cur, db) -> None:
    for class_id, conditions in _stale(cur):
        cur.execute(
            f"UPDATE `{TABLE}` SET event_conditions = ? WHERE id = ?",
            (conditions, class_id),
        )
