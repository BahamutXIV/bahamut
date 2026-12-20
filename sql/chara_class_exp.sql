DROP TABLE IF EXISTS `chara_class_exp`;
CREATE TABLE IF NOT EXISTS `chara_class_exp` (
  `character_id` int(10) unsigned NOT NULL,
  `pug` int(10) unsigned DEFAULT 0,
  `gla` int(10) unsigned DEFAULT 0,
  `mrd` int(10) unsigned DEFAULT 0,
  `arc` int(10) unsigned DEFAULT 0,
  `lnc` int(10) unsigned DEFAULT 0,
  `thm` int(10) unsigned DEFAULT 0,
  `cnj` int(10) unsigned DEFAULT 0,
  `crp` int(10) unsigned DEFAULT 0,
  `bsm` int(10) unsigned DEFAULT 0,
  `arm` int(10) unsigned DEFAULT 0,
  `gsm` int(10) unsigned DEFAULT 0,
  `ltw` int(10) unsigned DEFAULT 0,
  `wvr` int(10) unsigned DEFAULT 0,
  `alc` int(10) unsigned DEFAULT 0,
  `cul` int(10) unsigned DEFAULT 0,
  `min` int(10) unsigned DEFAULT 0,
  `btn` int(10) unsigned DEFAULT 0,
  `fsh` int(10) unsigned DEFAULT 0,
  PRIMARY KEY (`character_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
