DROP TABLE IF EXISTS `chara_quest_guildleve_history`;
CREATE TABLE IF NOT EXISTS `chara_quest_guildleve_history` (
  `id` int unsigned NOT NULL AUTO_INCREMENT,
  `character_id` int unsigned NOT NULL,
  `guildleve_id` int unsigned NOT NULL,
  `time_completed` timestamp NOT NULL DEFAULT '0000-00-00 00:00:00',
  `attempt_count` smallint unsigned DEFAULT NULL,
  `difficulty` tinyint unsigned NOT NULL DEFAULT 0,
  `outcome` tinyint unsigned NOT NULL DEFAULT 2 COMMENT '2 completed, 3 failed',
  `reward_gil` int unsigned NOT NULL DEFAULT 0,
  `reward_exp` int unsigned NOT NULL DEFAULT 0,
  `claimed` tinyint(1) unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`id`),
  UNIQUE KEY `uq_guildleve_history_attempt` (`character_id`,`guildleve_id`,`attempt_count`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
