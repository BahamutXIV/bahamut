DROP TABLE IF EXISTS `chara_commands`;
CREATE TABLE IF NOT EXISTS `chara_commands` (
  `character_id` int(10) unsigned NOT NULL,
  `command_id` int(10) unsigned NOT NULL,
  PRIMARY KEY (`character_id`, `command_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
