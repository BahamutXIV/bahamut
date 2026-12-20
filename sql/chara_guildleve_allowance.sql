DROP TABLE IF EXISTS `chara_guildleve_allowance`;
CREATE TABLE IF NOT EXISTS `chara_guildleve_allowance` (
  `character_id` int unsigned NOT NULL,
  `allowance` smallint unsigned NOT NULL DEFAULT 8,
  `last_boundary_utc` bigint NOT NULL DEFAULT 0,
  PRIMARY KEY (`character_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
