DROP TABLE IF EXISTS `item_instance_modifiers`;
CREATE TABLE IF NOT EXISTS `item_instance_modifiers` (
  `item_instance_id` bigint(20) unsigned NOT NULL,
  `durability` mediumint(8) unsigned NOT NULL DEFAULT 0,
  `main_quality` tinyint(3) unsigned NOT NULL DEFAULT 0,
  `sub_quality1` tinyint(3) unsigned NOT NULL DEFAULT 0,
  `sub_quality2` tinyint(3) unsigned NOT NULL DEFAULT 0,
  `sub_quality3` tinyint(3) unsigned NOT NULL DEFAULT 0,
  `param1` mediumint(8) unsigned NOT NULL DEFAULT 0,
  `param2` mediumint(8) unsigned NOT NULL DEFAULT 0,
  `param3` mediumint(8) unsigned NOT NULL DEFAULT 0,
  `spiritbind` smallint(5) unsigned NOT NULL DEFAULT 0,
  `materia1` smallint(5) unsigned NOT NULL DEFAULT 0,
  `materia2` smallint(5) unsigned NOT NULL DEFAULT 0,
  `materia3` smallint(5) unsigned NOT NULL DEFAULT 0,
  `materia4` smallint(5) unsigned NOT NULL DEFAULT 0,
  `materia5` smallint(5) unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`item_instance_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
