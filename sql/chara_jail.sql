-- Saved origin of a jailed character, restored on pardon. Rows are player data.
CREATE TABLE IF NOT EXISTS `chara_jail` (
  `character_id` int(11) unsigned NOT NULL,
  `zone_id` int(11) unsigned NOT NULL,
  `position_x` float NOT NULL DEFAULT 0,
  `position_y` float NOT NULL DEFAULT 0,
  `position_z` float NOT NULL DEFAULT 0,
  `rotation` float NOT NULL DEFAULT 0,
  `spawn_type` smallint(5) unsigned NOT NULL DEFAULT 2,
  `private_area` varchar(32) DEFAULT NULL,
  `private_area_type` int(10) unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`character_id`),
  CONSTRAINT `fk_chara_jail_character` FOREIGN KEY (`character_id`) REFERENCES `chara` (`id`) ON DELETE CASCADE
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
