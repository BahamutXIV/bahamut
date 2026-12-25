"""Register the transport scene notice on the attendant actor classes."""

TABLE = "actor_class"
ROWS = (
    ("ferryTravel", (1001291, 1500004, 1500109)),
    ("airshipTravel", (1500003, 1500055, 1500056, 1500207, 1500208, 1500209)),
)
CONDITIONS = (
    '{"talkEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"talkDefault"}],'
    '"noticeEventConditions":[{"unknown1":0,"unknown2":1,"conditionName":"noticeEvent"},'
    '{"unknown1":14,"unknown2":0,"conditionName":"%s"}]}'
)


def _missing(cur) -> list[tuple[str, int]]:
    missing = []
    for scene, class_ids in ROWS:
        for class_id in class_ids:
            cur.execute(
                f"SELECT event_conditions FROM `{TABLE}` WHERE id = ?", (class_id,)
            )
            row = cur.fetchone()
            if row is not None and f'"{scene}"' not in (row[0] or ""):
                missing.append((scene, class_id))
    return missing


def migration_name() -> str:
    return "register transport scene notices"


def check_preconditions(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.tables "
        "WHERE table_schema = DATABASE() AND table_name = ?",
        (TABLE,),
    )
    return cur.fetchone() is not None


def needs_to_run(cur) -> bool:
    return bool(_missing(cur))


def migrate(cur, db) -> None:
    for scene, class_id in _missing(cur):
        cur.execute(
            f"UPDATE `{TABLE}` SET event_conditions = ? WHERE id = ?",
            (CONDITIONS % scene, class_id),
        )
