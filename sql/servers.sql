DROP TABLE IF EXISTS `servers`;
CREATE TABLE IF NOT EXISTS `servers` (
  `id` int(11) unsigned NOT NULL AUTO_INCREMENT,
  `name` varchar(32) NOT NULL,
  `address` varchar(255) NOT NULL,
  `port` smallint(6) unsigned NOT NULL,
  `list_position` smallint(6) NOT NULL,
  `character_count` int(10) unsigned NOT NULL DEFAULT 0,
  `max_characters` int(10) unsigned NOT NULL DEFAULT 5000,
  `is_active` tinyint(1) NOT NULL,
  PRIMARY KEY (`id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;

INSERT INTO `servers` (`name`, `address`, `port`, `list_position`, `is_active`) VALUES
  ('Bahamut', '127.0.0.1', 54992, 1, 1);
