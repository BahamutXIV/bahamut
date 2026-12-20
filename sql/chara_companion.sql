DROP TABLE IF EXISTS `chara_companion`;
CREATE TABLE IF NOT EXISTS `chara_companion` (
  `character_id` int(11) unsigned NOT NULL,
  `skin` tinyint(3) unsigned NOT NULL DEFAULT 1,
  `personality` tinyint(3) unsigned NOT NULL DEFAULT 1,
  `coordinate` smallint(6) NOT NULL DEFAULT 1,
  `nickname` varchar(32) NOT NULL DEFAULT '???',
  PRIMARY KEY (`character_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
