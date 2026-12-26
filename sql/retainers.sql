DROP TABLE IF EXISTS `retainers`;
CREATE TABLE IF NOT EXISTS `retainers` (
  `id` int(10) unsigned NOT NULL AUTO_INCREMENT,
  `name` varchar(255) NOT NULL,
  `actor_class_id` int(10) unsigned NOT NULL,
  `cd_id_offset` smallint(5) unsigned NOT NULL DEFAULT 0,
  `place_name` smallint(5) unsigned NOT NULL,
  `conditions` tinyint(3) unsigned NOT NULL DEFAULT 0,
  `level` tinyint(3) NOT NULL,
  `bazaar_modeling` tinyint(1) unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
