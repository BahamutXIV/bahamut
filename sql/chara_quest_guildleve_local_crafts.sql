DROP TABLE IF EXISTS `chara_quest_guildleve_local_crafts`;
CREATE TABLE IF NOT EXISTS `chara_quest_guildleve_local_crafts` (
  `character_id` int unsigned NOT NULL,
  `guildleve_id` int unsigned NOT NULL,
  `variant` tinyint unsigned NOT NULL,
  `attempt_generation` bigint unsigned NOT NULL,
  `craft_sequence` int unsigned NOT NULL,
  `recipe_id` int unsigned NOT NULL,
  `token` varchar(20) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
  `outcome` tinyint unsigned NOT NULL,
  `output_quantity` int unsigned DEFAULT NULL,
  `final_quality` double DEFAULT NULL,
  PRIMARY KEY (`character_id`,`guildleve_id`,`variant`,`attempt_generation`,`craft_sequence`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
