DROP TABLE IF EXISTS `chara_achievements`;
CREATE TABLE IF NOT EXISTS `chara_achievements` (
  `id` int(10) unsigned NOT NULL AUTO_INCREMENT,
  `character_id` int(10) unsigned NOT NULL,
  `achievement_id` int(10) unsigned NOT NULL,
  `completed_at` int(10) unsigned DEFAULT NULL,
  `progress` int(10) unsigned DEFAULT 0,
  `progress_flags` int(10) unsigned DEFAULT 0,
  `reward_claimed_at` int(10) unsigned DEFAULT NULL,
  `title_claimed_at` int(10) unsigned DEFAULT NULL,
  PRIMARY KEY (`id`),
  UNIQUE KEY `character_achievement` (`character_id`, `achievement_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
