DROP TABLE IF EXISTS `chara_parametersave`;
CREATE TABLE IF NOT EXISTS `chara_parametersave` (
  `character_id` int(10) unsigned NOT NULL,
  `hp` smallint(6) NOT NULL,
  `mp` smallint(6) NOT NULL,
  `main_skill` tinyint(3) unsigned NOT NULL,
  PRIMARY KEY (`character_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
