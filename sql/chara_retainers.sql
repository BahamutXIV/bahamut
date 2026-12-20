DROP TABLE IF EXISTS `chara_retainers`;
CREATE TABLE IF NOT EXISTS `chara_retainers` (
  `character_id` int(10) unsigned NOT NULL,
  `retainer_id` int(10) unsigned NOT NULL,
  `rename_required` tinyint(1) unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`character_id`, `retainer_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
