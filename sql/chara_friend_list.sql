DROP TABLE IF EXISTS `chara_friend_list`;
CREATE TABLE IF NOT EXISTS `chara_friend_list` (
  `id` int(10) unsigned zerofill NOT NULL AUTO_INCREMENT,
  `character_id` int(10) unsigned NOT NULL,
  `slot` int(10) unsigned NOT NULL,
  `name` varchar(255) NOT NULL,
  `target_character_id` int unsigned NULL,
  PRIMARY KEY (`id`),
  UNIQUE KEY `uq_social_slot` (`character_id`, `slot`),
  UNIQUE KEY `uq_social_target` (`character_id`, `target_character_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
