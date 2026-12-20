DROP TABLE IF EXISTS `chara_quest_guildleve_evidence`;
CREATE TABLE IF NOT EXISTS `chara_quest_guildleve_evidence` (
  `character_id` int unsigned NOT NULL,
  `guildleve_id` smallint unsigned NOT NULL,
  `attempt_count` smallint unsigned NOT NULL,
  `stage_index` smallint unsigned NOT NULL,
  `acquired_at` timestamp NOT NULL DEFAULT CURRENT_TIMESTAMP,
  `item_id` int unsigned NOT NULL DEFAULT 0,
  `item_instance_id` bigint unsigned DEFAULT NULL,
  `quantity` int unsigned NOT NULL DEFAULT 0,
  `consumed_at` timestamp NULL DEFAULT NULL,
  PRIMARY KEY (`character_id`,`guildleve_id`,`attempt_count`,`stage_index`),
  UNIQUE KEY `idx_guildleve_evidence_item` (`character_id`,`guildleve_id`,`attempt_count`,`item_instance_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
