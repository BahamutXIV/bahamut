DROP TABLE IF EXISTS `chara_status_effects`;
CREATE TABLE IF NOT EXISTS `chara_status_effects` (
  `character_id` int(10) unsigned NOT NULL,
  `status_id` mediumint(8) unsigned NOT NULL,
  `magnitude` bigint(20) unsigned NOT NULL,
  `duration` int(10) unsigned NOT NULL,
  `tick` int(10) unsigned NOT NULL,
  `tier` tinyint(3) unsigned NOT NULL,
  `extra` bigint(20) unsigned NOT NULL,
  PRIMARY KEY (`character_id`, `status_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
