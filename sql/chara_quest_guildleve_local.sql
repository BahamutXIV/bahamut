DROP TABLE IF EXISTS `chara_quest_guildleve_local`;
CREATE TABLE IF NOT EXISTS `chara_quest_guildleve_local` (
  `id` int(10) unsigned NOT NULL AUTO_INCREMENT,
  `character_id` int(10) unsigned NOT NULL,
  `slot` smallint(5) unsigned NOT NULL,
  `quest_id` int(10) unsigned NOT NULL,
  `quest_data` longtext,
  `abandoned` tinyint(1) unsigned DEFAULT 0,
  `completed` tinyint(1) DEFAULT 0,
  `variant` tinyint unsigned DEFAULT NULL,
  `attempt_generation` bigint unsigned DEFAULT NULL,
  `attempt_state` tinyint unsigned DEFAULT NULL,
  `attempts_remaining` int unsigned DEFAULT NULL,
  PRIMARY KEY (`id`),
  UNIQUE KEY `idx_guildleve_local_slot` (`character_id`,`slot`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
