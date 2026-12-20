DROP TABLE IF EXISTS `chara_sessions`;
CREATE TABLE IF NOT EXISTS `chara_sessions` (
  `character_id` int(11) unsigned NOT NULL,
  `session_key` binary(16) NOT NULL,
  PRIMARY KEY (`character_id`),
  CONSTRAINT `fk_chara_sessions_character` FOREIGN KEY (`character_id`) REFERENCES `chara` (`id`) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
