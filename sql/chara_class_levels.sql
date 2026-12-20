DROP TABLE IF EXISTS `chara_class_levels`;
CREATE TABLE IF NOT EXISTS `chara_class_levels` (
  `character_id` int(10) unsigned NOT NULL,
  `pug` smallint(6) DEFAULT 0,
  `gla` smallint(6) DEFAULT 0,
  `mrd` smallint(6) DEFAULT 0,
  `arc` smallint(6) DEFAULT 0,
  `lnc` smallint(6) DEFAULT 0,
  `thm` smallint(6) DEFAULT 0,
  `cnj` smallint(6) DEFAULT 0,
  `crp` smallint(6) DEFAULT 0,
  `bsm` smallint(6) DEFAULT 0,
  `arm` smallint(6) DEFAULT 0,
  `gsm` smallint(6) DEFAULT 0,
  `ltw` smallint(6) DEFAULT 0,
  `wvr` smallint(6) DEFAULT 0,
  `alc` smallint(6) DEFAULT 0,
  `cul` smallint(6) DEFAULT 0,
  `min` smallint(6) DEFAULT 0,
  `btn` smallint(6) DEFAULT 0,
  `fsh` smallint(6) DEFAULT 0,
  PRIMARY KEY (`character_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
