DROP TABLE IF EXISTS `chara_vars`;
CREATE TABLE IF NOT EXISTS `chara_vars` (
  `character_id` int(10) unsigned NOT NULL,
  `name` varchar(64) NOT NULL,
  `value` int(11) NOT NULL DEFAULT 0,
  `expiry` int(10) unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`character_id`, `name`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
