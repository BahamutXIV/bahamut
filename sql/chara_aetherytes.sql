DROP TABLE IF EXISTS `chara_aetherytes`;
CREATE TABLE IF NOT EXISTS `chara_aetherytes` (
  `character_id` int(10) unsigned NOT NULL,
  `aetheryte_id` int(10) unsigned NOT NULL,
  PRIMARY KEY (`character_id`, `aetheryte_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
