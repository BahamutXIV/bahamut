DROP TABLE IF EXISTS `chara_quest_completed`;
CREATE TABLE IF NOT EXISTS `chara_quest_completed` (
  `character_id` int(10) unsigned NOT NULL,
  `quest_id` int(10) unsigned NOT NULL,
  PRIMARY KEY (`character_id`, `quest_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
