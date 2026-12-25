-- Item rewards by listed achievement.
-- xivl-client-data:manifests/tables.json achievement.csv column 5, taken from the item row where
-- xivl-decomp:docs/script/achievement-reward-parents-and-list-steps.md redirects a listed row.
DROP TABLE IF EXISTS `achievement_reward_item`;
CREATE TABLE IF NOT EXISTS `achievement_reward_item` (
  `achievement_id` smallint(5) unsigned NOT NULL,
  `item_id` int(10) unsigned NOT NULL,
  PRIMARY KEY (`achievement_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;

INSERT INTO achievement_reward_item VALUES (107, 8013401);
INSERT INTO achievement_reward_item VALUES (238, 8013403);
INSERT INTO achievement_reward_item VALUES (606, 6010016);
INSERT INTO achievement_reward_item VALUES (612, 6020015);
INSERT INTO achievement_reward_item VALUES (618, 6030016);
INSERT INTO achievement_reward_item VALUES (624, 6040016);
INSERT INTO achievement_reward_item VALUES (630, 6050016);
INSERT INTO achievement_reward_item VALUES (636, 6060015);
INSERT INTO achievement_reward_item VALUES (642, 6070016);
INSERT INTO achievement_reward_item VALUES (648, 6080016);
INSERT INTO achievement_reward_item VALUES (719, 7010017);
INSERT INTO achievement_reward_item VALUES (756, 7020016);
INSERT INTO achievement_reward_item VALUES (793, 7030016);
INSERT INTO achievement_reward_item VALUES (909, 8013404);
INSERT INTO achievement_reward_item VALUES (1009, 8013402);
INSERT INTO achievement_reward_item VALUES (1106, 8013635);
INSERT INTO achievement_reward_item VALUES (1507, 4100801);
INSERT INTO achievement_reward_item VALUES (1511, 4100803);
INSERT INTO achievement_reward_item VALUES (1515, 4100802);
INSERT INTO achievement_reward_item VALUES (1531, 9030050);
INSERT INTO achievement_reward_item VALUES (1535, 9030052);
INSERT INTO achievement_reward_item VALUES (1539, 9030051);
INSERT INTO achievement_reward_item VALUES (1543, 9050055);
INSERT INTO achievement_reward_item VALUES (1547, 9050057);
INSERT INTO achievement_reward_item VALUES (1551, 9050056);
INSERT INTO achievement_reward_item VALUES (1560, 8013626);
