DROP TABLE IF EXISTS `world_admission_credentials`;
CREATE TABLE IF NOT EXISTS `world_admission_credentials` (
  `session_key_hash` binary(32) NOT NULL,
  `account_id` int(11) unsigned NOT NULL,
  `character_id` int(11) unsigned NOT NULL,
  `server_id` int(11) unsigned NOT NULL,
  `channel` tinyint(3) unsigned NOT NULL,
  `issued_at` datetime(6) NOT NULL,
  `expires_at` datetime(6) NOT NULL,
  PRIMARY KEY (`session_key_hash`, `channel`),
  UNIQUE KEY `world_admission_credentials_character_channel` (`character_id`, `server_id`, `channel`),
  KEY `world_admission_credentials_expiry` (`expires_at`),
  CONSTRAINT `fk_world_admission_credentials_account` FOREIGN KEY (`account_id`) REFERENCES `accounts` (`id`) ON DELETE CASCADE,
  CONSTRAINT `fk_world_admission_credentials_character` FOREIGN KEY (`character_id`) REFERENCES `chara` (`id`) ON DELETE CASCADE,
  CONSTRAINT `fk_world_admission_credentials_server` FOREIGN KEY (`server_id`) REFERENCES `servers` (`id`) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
