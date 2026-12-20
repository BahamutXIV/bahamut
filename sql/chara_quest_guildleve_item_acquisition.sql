DROP TABLE IF EXISTS `chara_quest_guildleve_item_acquisition`;
CREATE TABLE IF NOT EXISTS `chara_quest_guildleve_item_acquisition` (
  `character_id` int unsigned NOT NULL,
  `guildleve_id` smallint unsigned NOT NULL,
  `attempt_count` smallint unsigned NOT NULL,
  `battle_npc_id` int unsigned NOT NULL,
  `aim_slot` tinyint unsigned NOT NULL,
  `item_id` int unsigned NOT NULL,
  `item_instance_id` bigint unsigned DEFAULT NULL,
  `quantity` int unsigned DEFAULT NULL,
  `acquired_at` timestamp NOT NULL DEFAULT CURRENT_TIMESTAMP,
  `consumed_at` timestamp NULL DEFAULT NULL,
  PRIMARY KEY (`character_id`,`guildleve_id`,`attempt_count`,`battle_npc_id`),
  KEY `idx_guildleve_item_aim` (`character_id`,`guildleve_id`,`attempt_count`,`aim_slot`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
