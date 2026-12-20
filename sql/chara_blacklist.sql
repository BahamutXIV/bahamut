DROP TABLE IF EXISTS `chara_blacklist`;
CREATE TABLE IF NOT EXISTS `chara_blacklist` (
  `character_id` int(10) unsigned NOT NULL,
  `slot` int(10) unsigned NOT NULL,
  `name` varchar(255) NOT NULL,
  `target_character_id` int unsigned NULL,
  PRIMARY KEY (`character_id`, `slot`),
  UNIQUE KEY `uq_social_target` (`character_id`, `target_character_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
