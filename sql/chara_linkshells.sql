DROP TABLE IF EXISTS `chara_linkshells`;
CREATE TABLE IF NOT EXISTS `chara_linkshells` (
  `character_id` int(10) unsigned NOT NULL,
  `linkshell_id` bigint(20) unsigned NOT NULL,
  `rank` tinyint(3) unsigned NOT NULL DEFAULT 4,
  PRIMARY KEY (`character_id`, `linkshell_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
