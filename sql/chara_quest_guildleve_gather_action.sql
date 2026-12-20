DROP TABLE IF EXISTS `chara_quest_guildleve_gather_action`;
CREATE TABLE IF NOT EXISTS `chara_quest_guildleve_gather_action` (
  `character_id` int unsigned NOT NULL,
  `guildleve_id` smallint unsigned NOT NULL,
  `attempt_count` smallint unsigned NOT NULL,
  `dol_session_id` bigint unsigned NOT NULL,
  `step_sequence` bigint unsigned NOT NULL,
  `source_actor_id` int unsigned NOT NULL,
  `gathering_point_id` int unsigned NOT NULL,
  `aim_slot` tinyint unsigned NOT NULL,
  `action_mode` tinyint unsigned NOT NULL,
  `item_id` int unsigned NOT NULL,
  `quantity` int unsigned NOT NULL,
  `quality` tinyint unsigned NOT NULL,
  `item_instance_id` bigint unsigned DEFAULT NULL,
  `acquired_at` timestamp NOT NULL DEFAULT CURRENT_TIMESTAMP,
  `consumed_at` timestamp NULL DEFAULT NULL,
  PRIMARY KEY (`character_id`,`guildleve_id`,`attempt_count`,`dol_session_id`,`step_sequence`),
  UNIQUE KEY `idx_guildleve_gather_item` (`character_id`,`guildleve_id`,`attempt_count`,`item_instance_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
