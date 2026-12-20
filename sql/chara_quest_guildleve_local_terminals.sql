DROP TABLE IF EXISTS `chara_quest_guildleve_local_terminals`;
CREATE TABLE IF NOT EXISTS `chara_quest_guildleve_local_terminals` (
  `commission_id` int unsigned NOT NULL,
  `character_id` int unsigned NOT NULL,
  `slot` smallint unsigned NOT NULL,
  `quest_id` int unsigned NOT NULL,
  `quest_data` longtext DEFAULT NULL,
  `abandoned` tinyint unsigned NOT NULL,
  `completed` tinyint NOT NULL,
  `variant` tinyint unsigned NOT NULL,
  `first_attempt_generation` bigint unsigned NOT NULL,
  `attempt_generation` bigint unsigned NOT NULL,
  `attempt_state` tinyint unsigned NOT NULL,
  `attempts_remaining` int unsigned NOT NULL,
  `terminal_outcome` tinyint unsigned NOT NULL,
  `reward_item_id` int unsigned NOT NULL,
  `reward_quantity` bigint unsigned NOT NULL,
  PRIMARY KEY (`commission_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
