DROP TABLE IF EXISTS `chara_quest_guildleve_local_appraisals`;
CREATE TABLE IF NOT EXISTS `chara_quest_guildleve_local_appraisals` (
  `character_id` int unsigned NOT NULL,
  `commission_id` int unsigned NOT NULL,
  `guildleve_id` int unsigned NOT NULL,
  `variant` tinyint unsigned NOT NULL,
  `attempt_generation` bigint unsigned NOT NULL,
  `craft_sequence` int unsigned NOT NULL,
  `appraisal_increment` int unsigned NOT NULL,
  `reward_item_id` int unsigned NOT NULL,
  `reward_quantity` int unsigned NOT NULL,
  `extra_reward_selected` tinyint unsigned DEFAULT NULL,
  PRIMARY KEY (`character_id`,`commission_id`,`attempt_generation`,`craft_sequence`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
