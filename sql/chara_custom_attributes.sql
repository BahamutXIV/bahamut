DROP TABLE IF EXISTS `chara_custom_attributes`;
CREATE TABLE IF NOT EXISTS `chara_custom_attributes` (
  `character_id` int(10) unsigned NOT NULL,
  `class_id` smallint(5) unsigned NOT NULL,
  `strength_spent` int(10) unsigned NOT NULL DEFAULT 0,
  `vitality_spent` int(10) unsigned NOT NULL DEFAULT 0,
  `dexterity_spent` int(10) unsigned NOT NULL DEFAULT 0,
  `intelligence_spent` int(10) unsigned NOT NULL DEFAULT 0,
  `mind_spent` int(10) unsigned NOT NULL DEFAULT 0,
  `piety_spent` int(10) unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`character_id`, `class_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
