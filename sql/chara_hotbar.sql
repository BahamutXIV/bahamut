DROP TABLE IF EXISTS `chara_hotbar`;
CREATE TABLE IF NOT EXISTS `chara_hotbar` (
  `character_id` int(10) unsigned NOT NULL,
  `class_id` smallint(5) unsigned NOT NULL,
  `hotbar_slot` smallint(5) unsigned NOT NULL,
  `command_id` int(10) unsigned NOT NULL,
  `recast_time` int(10) unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`character_id`, `class_id`, `hotbar_slot`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
