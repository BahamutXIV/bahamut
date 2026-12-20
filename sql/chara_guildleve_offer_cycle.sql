DROP TABLE IF EXISTS `chara_guildleve_offer_cycle`;
CREATE TABLE IF NOT EXISTS `chara_guildleve_offer_cycle` (
  `character_id` int unsigned NOT NULL,
  `publisher_id` int unsigned NOT NULL,
  `category` tinyint unsigned NOT NULL COMMENT '0 battlecraft, 1 fieldcraft, 2 local, 3 faction, 4 grand_company',
  `last_boundary_utc` bigint NOT NULL,
  `last_generation` bigint unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`character_id`,`publisher_id`,`category`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
