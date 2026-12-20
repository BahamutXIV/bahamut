DROP TABLE IF EXISTS `chara_chocobo`;
CREATE TABLE IF NOT EXISTS `chara_chocobo` (
  `character_id` int(10) unsigned NOT NULL,
  `has_chocobo` tinyint(1) unsigned DEFAULT 0,
  `has_goobbue` tinyint(1) unsigned DEFAULT 0,
  `chocobo_appearance` tinyint(3) unsigned DEFAULT NULL,
  `chocobo_name` varchar(255) DEFAULT '',
  `rental_expire_time` int(10) unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`character_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
