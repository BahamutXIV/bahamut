"""Add achievement reward claims and unlock existing characters' categories."""

CATEGORY_IDS = (100, 200, 400, 500, 600, 700, 900, 1000, 1200, 1300, 1400, 1500)

# Listed achievement and its item reward, as sql/achievement_reward_item.sql.
REWARD_ITEMS = (
    (107, 8013401),
    (238, 8013403),
    (606, 6010016),
    (612, 6020015),
    (618, 6030016),
    (624, 6040016),
    (630, 6050016),
    (636, 6060015),
    (642, 6070016),
    (648, 6080016),
    (719, 7010017),
    (756, 7020016),
    (793, 7030016),
    (909, 8013404),
    (1009, 8013402),
    (1106, 8013635),
    (1507, 4100801),
    (1511, 4100803),
    (1515, 4100802),
    (1531, 9030050),
    (1535, 9030052),
    (1539, 9030051),
    (1543, 9050055),
    (1547, 9050057),
    (1551, 9050056),
    (1560, 8013626),
)


def migration_name() -> str:
    return "add achievement reward claims and unlock existing categories"


def check_preconditions(cur) -> bool:
    cur.execute(
        "SELECT COUNT(*) FROM information_schema.tables WHERE table_schema = DATABASE() "
        "AND table_name IN ('chara', 'chara_achievements')"
    )
    return cur.fetchone()[0] == 2


def needs_to_run(cur) -> bool:
    # Keyed on the column so a later run never unlocks new characters.
    cur.execute(
        "SELECT 1 FROM information_schema.columns WHERE table_schema = DATABASE() "
        "AND table_name = 'chara_achievements' AND column_name = 'reward_claimed_at'"
    )
    return cur.fetchone() is None


def migrate(cur, db) -> None:
    for category_id in CATEGORY_IDS:
        cur.execute(
            "INSERT INTO chara_achievements (character_id, achievement_id, completed_at) "
            "SELECT id, ?, UNIX_TIMESTAMP() FROM chara ON DUPLICATE KEY UPDATE "
            "completed_at = COALESCE(chara_achievements.completed_at, VALUES(completed_at))",
            (category_id,),
        )
    cur.execute(
        "CREATE TABLE IF NOT EXISTS `achievement_reward_item` ("
        "`achievement_id` smallint(5) unsigned NOT NULL, "
        "`item_id` int(10) unsigned NOT NULL, "
        "PRIMARY KEY (`achievement_id`)"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci"
    )
    for row in REWARD_ITEMS:
        cur.execute("REPLACE INTO achievement_reward_item VALUES (?, ?)", row)
    # The column commits last and marks the migration done.
    cur.execute(
        "ALTER TABLE chara_achievements "
        "ADD COLUMN `reward_claimed_at` int(10) unsigned DEFAULT NULL AFTER `progress_flags`"
    )
