DROP TABLE IF EXISTS `chara_guildleve_offer`;
CREATE TABLE IF NOT EXISTS `chara_guildleve_offer` (
  `character_id` int unsigned NOT NULL,
  `publisher_id` int unsigned NOT NULL,
  `category` tinyint unsigned NOT NULL,
  `pack_id` smallint unsigned NOT NULL DEFAULT 0,
  `slot` smallint unsigned NOT NULL,
  `guildleve_id` int unsigned NOT NULL,
  `generation` bigint unsigned NOT NULL,
  PRIMARY KEY (`character_id`,`publisher_id`,`category`,`pack_id`,`slot`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
