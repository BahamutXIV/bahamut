DROP TABLE IF EXISTS `chara_faction_credits`;
CREATE TABLE IF NOT EXISTS `chara_faction_credits` (
  `character_id` int unsigned NOT NULL,
  `faction_id` tinyint unsigned NOT NULL COMMENT '1 Broken Blade, 2 Azeyma Shields, 3 Horn and Hand',
  `credits` smallint unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`character_id`,`faction_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
