DROP TABLE IF EXISTS `linkshells`;
CREATE TABLE IF NOT EXISTS `linkshells` (
  `id` bigint(20) unsigned NOT NULL AUTO_INCREMENT,
  `policy_key` varchar(64) DEFAULT NULL,
  `name` varchar(255) NOT NULL,
  `crest_icon` smallint(5) unsigned NOT NULL,
  `master` int(10) unsigned NOT NULL DEFAULT 0,
  `rank` tinyint(3) unsigned NOT NULL,
  PRIMARY KEY (`id`),
  UNIQUE KEY `linkshells_policy_key` (`policy_key`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
