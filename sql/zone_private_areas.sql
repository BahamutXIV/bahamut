-- Generated from data/zones/*/private_areas.yaml by python -m tools.codegen. Do not edit.
DROP TABLE IF EXISTS `zone_private_areas`;
CREATE TABLE IF NOT EXISTS `zone_private_areas` (
  `id` int(10) unsigned NOT NULL AUTO_INCREMENT,
  `parent_zone_id` int(10) unsigned NOT NULL,
  `class_path` varchar(64) NOT NULL,
  `private_area_name` varchar(32) NOT NULL,
  `private_area_type` int(10) unsigned NOT NULL,
  `day_music` smallint(6) unsigned NOT NULL DEFAULT 0,
  `night_music` smallint(6) unsigned NOT NULL DEFAULT 0,
  `battle_music` smallint(6) unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;

SET @ZONE_LOWER_LA_NOSCEA    = 128;
SET @ZONE_EASTERN_LA_NOSCEA  = 130;
SET @ZONE_LIMSA_LOMINSA      = 133;
SET @ZONE_SAILORS_WARD       = 140;
SET @ZONE_COERTHAS_EASTERN_LOWLANDS = 145;
SET @ZONE_CENTRAL_SHROUD     = 150;
SET @ZONE_EAST_SHROUD        = 151;
SET @ZONE_WEST_SHROUD        = 153;
SET @ZONE_SOUTH_SHROUD       = 154;
SET @ZONE_GRIDANIA           = 155;
SET @ZONE_PEASANTS_WARD      = 161;
SET @ZONE_CENTRAL_SHROUD_166 = 166;
SET @ZONE_CENTRAL_THANALAN   = 170;
SET @ZONE_EASTERN_THANALAN   = 171;
SET @ZONE_WESTERN_THANALAN   = 172;
SET @ZONE_SOUTHERN_THANALAN  = 174;
SET @ZONE_ULDAH              = 175;
SET @ZONE_MARKET_WARDS_180   = 180;
SET @ZONE_MERCHANTS_WARD     = 181;
SET @ZONE_ULDAH_184          = 184;
SET @ZONE_MOR_DHONA          = 190;
SET @ZONE_RHOTANO_SEA        = 192;
SET @ZONE_RHOTANO_SEA_193    = 193;
SET @ZONE_GRIDANIA_206       = 206;
SET @ZONE_ULDAH_209          = 209;
SET @ZONE_LIMSA_LOMINSA_230  = 230;
SET @ZONE_THE_BOWL_OF_EMBERS = 240;

INSERT INTO `zone_private_areas` VALUES (1, @ZONE_ULDAH_184, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 1, 66, 0, 0);
INSERT INTO `zone_private_areas` VALUES (2, @ZONE_LIMSA_LOMINSA_230, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 1, 59, 0, 0);
INSERT INTO `zone_private_areas` VALUES (4, @ZONE_LIMSA_LOMINSA, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 2, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (5, @ZONE_GRIDANIA, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 1, 51, 0, 0);
INSERT INTO `zone_private_areas` VALUES (6, @ZONE_GRIDANIA, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 2, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (8, @ZONE_ULDAH, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 3, 66, 0, 0);
INSERT INTO `zone_private_areas` VALUES (9, @ZONE_ULDAH, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 4, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (10, @ZONE_MARKET_WARDS_180, '/Area/PrivateArea/PrivateAreaMasterBranch', 'PrivateAreaMasterMarket', 102, 48, 48, 48);
INSERT INTO `zone_private_areas` VALUES (11, @ZONE_LOWER_LA_NOSCEA, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 2, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (12, @ZONE_LIMSA_LOMINSA_230, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 3, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (13, @ZONE_LIMSA_LOMINSA_230, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 4, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (14, @ZONE_LIMSA_LOMINSA_230, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 5, 37, 0, 0);
INSERT INTO `zone_private_areas` VALUES (15, @ZONE_LOWER_LA_NOSCEA, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentMan0l101', 1, 37, 0, 0);
INSERT INTO `zone_private_areas` VALUES (16, @ZONE_GRIDANIA_206, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 0, 51, 0, 0);
INSERT INTO `zone_private_areas` VALUES (17, @ZONE_GRIDANIA_206, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 3, 51, 0, 0);
INSERT INTO `zone_private_areas` VALUES (18, @ZONE_GRIDANIA_206, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 4, 51, 0, 0);
INSERT INTO `zone_private_areas` VALUES (19, @ZONE_CENTRAL_SHROUD, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 0, 52, 52, 13);
INSERT INTO `zone_private_areas` VALUES (20, @ZONE_CENTRAL_SHROUD, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 1, 52, 52, 13);
INSERT INTO `zone_private_areas` VALUES (21, @ZONE_CENTRAL_SHROUD, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentMan0g101', 1, 52, 52, 13);
INSERT INTO `zone_private_areas` VALUES (22, @ZONE_GRIDANIA_206, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 1, 51, 0, 0);
INSERT INTO `zone_private_areas` VALUES (23, @ZONE_GRIDANIA_206, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 2, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (24, @ZONE_ULDAH_209, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 5, 66, 0, 0);
INSERT INTO `zone_private_areas` VALUES (25, @ZONE_ULDAH_209, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentMan0u101', 1, 66, 66, 0);
INSERT INTO `zone_private_areas` VALUES (26, @ZONE_CENTRAL_THANALAN, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentMan0u102', 1, 68, 68, 25);
INSERT INTO `zone_private_areas` VALUES (27, @ZONE_CENTRAL_THANALAN, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 4, 68, 68, 25);
INSERT INTO `zone_private_areas` VALUES (28, @ZONE_ULDAH_209, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 6, 66, 0, 0);
INSERT INTO `zone_private_areas` VALUES (30, @ZONE_ULDAH_209, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 8, 66, 0, 0);
INSERT INTO `zone_private_areas` VALUES (31, @ZONE_CENTRAL_SHROUD_166, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContent30010', 1, 0, 0, 0);
INSERT INTO `zone_private_areas` VALUES (32, @ZONE_RHOTANO_SEA_193, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContent30002', 1, 0, 0, 0);
INSERT INTO `zone_private_areas` VALUES (33, @ZONE_ULDAH_184, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContent30079', 1, 0, 0, 0);
INSERT INTO `zone_private_areas` VALUES (34, @ZONE_GRIDANIA_206, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 6, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (35, @ZONE_GRIDANIA_206, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 7, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (36, @ZONE_GRIDANIA_206, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 8, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (37, @ZONE_CENTRAL_SHROUD, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 13, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (38, @ZONE_ULDAH, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 0, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (39, @ZONE_CENTRAL_THANALAN, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 0, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (40, @ZONE_MERCHANTS_WARD, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 6, 66, 0, 0);
INSERT INTO `zone_private_areas` VALUES (41, @ZONE_MERCHANTS_WARD, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 7, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (42, @ZONE_ULDAH_209, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 4, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (43, @ZONE_RHOTANO_SEA, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 0, 42, 0, 0);
INSERT INTO `zone_private_areas` VALUES (44, @ZONE_RHOTANO_SEA, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 1, 9, 0, 0);
INSERT INTO `zone_private_areas` VALUES (45, @ZONE_LIMSA_LOMINSA_230, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 8, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (46, @ZONE_LOWER_LA_NOSCEA, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 3, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (47, @ZONE_MERCHANTS_WARD, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 8, 61, 0, 0);
INSERT INTO `zone_private_areas` VALUES (48, @ZONE_MERCHANTS_WARD, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 9, 36, 0, 0);
INSERT INTO `zone_private_areas` VALUES (49, @ZONE_MERCHANTS_WARD, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 10, 36, 0, 0);
INSERT INTO `zone_private_areas` VALUES (50, @ZONE_ULDAH_209, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 7, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (51, @ZONE_CENTRAL_THANALAN, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 5, 9, 0, 0);
INSERT INTO `zone_private_areas` VALUES (52, @ZONE_GRIDANIA_206, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 9, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (53, @ZONE_GRIDANIA_206, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 10, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (54, @ZONE_GRIDANIA_206, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 11, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (55, @ZONE_GRIDANIA_206, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 12, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (56, @ZONE_WEST_SHROUD, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 1, 9, 0, 0);
INSERT INTO `zone_private_areas` VALUES (57, @ZONE_WEST_SHROUD, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 2, 0, 0, 0);
INSERT INTO `zone_private_areas` VALUES (58, @ZONE_MERCHANTS_WARD, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 11, 58, 0, 0);
INSERT INTO `zone_private_areas` VALUES (59, @ZONE_MERCHANTS_WARD, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContent30080', 1, 45, 45, 0);
INSERT INTO `zone_private_areas` VALUES (60, @ZONE_LIMSA_LOMINSA, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 3, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (61, @ZONE_LIMSA_LOMINSA_230, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 6, 40, 0, 0);
INSERT INTO `zone_private_areas` VALUES (62, @ZONE_LIMSA_LOMINSA_230, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 7, 42, 0, 0);
INSERT INTO `zone_private_areas` VALUES (63, @ZONE_ULDAH_209, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 9, 66, 0, 0);
INSERT INTO `zone_private_areas` VALUES (64, @ZONE_RHOTANO_SEA, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentMan2l001', 1, 42, 0, 0);
INSERT INTO `zone_private_areas` VALUES (65, @ZONE_WEST_SHROUD, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentMan2g001', 1, 9, 0, 0);
INSERT INTO `zone_private_areas` VALUES (66, @ZONE_CENTRAL_THANALAN, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentMan2u001', 1, 68, 68, 25);
INSERT INTO `zone_private_areas` VALUES (67, @ZONE_EAST_SHROUD, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentMan20601', 1, 52, 52, 13);
INSERT INTO `zone_private_areas` VALUES (68, @ZONE_PEASANTS_WARD, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 1, 51, 0, 0);
INSERT INTO `zone_private_areas` VALUES (69, @ZONE_PEASANTS_WARD, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 2, 51, 0, 0);
INSERT INTO `zone_private_areas` VALUES (70, @ZONE_EASTERN_THANALAN, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentMan30001', 1, 68, 68, 25);
INSERT INTO `zone_private_areas` VALUES (71, @ZONE_MERCHANTS_WARD, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 12, 58, 0, 0);
INSERT INTO `zone_private_areas` VALUES (72, @ZONE_MERCHANTS_WARD, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentMan30401', 1, 45, 45, 0);
INSERT INTO `zone_private_areas` VALUES (73, @ZONE_ULDAH_209, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 10, 66, 0, 0);
INSERT INTO `zone_private_areas` VALUES (74, @ZONE_ULDAH_209, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 11, 66, 0, 0);
INSERT INTO `zone_private_areas` VALUES (75, @ZONE_ULDAH_209, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentMan30801', 1, 66, 66, 0);
INSERT INTO `zone_private_areas` VALUES (76, @ZONE_SOUTHERN_THANALAN, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentMan30802', 1, 68, 68, 25);
-- Row 77 music 47 is the "Conflagration" Lord Errant cue (era wiki lead); the other content rows copy their zone rows.
INSERT INTO `zone_private_areas` VALUES (77, @ZONE_THE_BOWL_OF_EMBERS, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentMan30803', 1, 47, 47, 47);
INSERT INTO `zone_private_areas` VALUES (78, @ZONE_EAST_SHROUD, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentMan40201', 1, 52, 52, 13);
INSERT INTO `zone_private_areas` VALUES (79, @ZONE_MERCHANTS_WARD, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentMan40601', 1, 45, 45, 0);
INSERT INTO `zone_private_areas` VALUES (80, @ZONE_MOR_DHONA, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentMan40602', 1, 49, 49, 11);
INSERT INTO `zone_private_areas` VALUES (81, @ZONE_MOR_DHONA, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentMan40603', 1, 49, 49, 11);
INSERT INTO `zone_private_areas` VALUES (82, @ZONE_MOR_DHONA, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentMan40604', 1, 49, 49, 11);
INSERT INTO `zone_private_areas` VALUES (83, @ZONE_SOUTH_SHROUD, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentCom0g101', 1, 52, 52, 13);
INSERT INTO `zone_private_areas` VALUES (84, @ZONE_EASTERN_LA_NOSCEA, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentCom0l101', 1, 60, 60, 21);
INSERT INTO `zone_private_areas` VALUES (85, @ZONE_WESTERN_THANALAN, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentCom0u101', 1, 68, 68, 25);
INSERT INTO `zone_private_areas` VALUES (86, @ZONE_LIMSA_LOMINSA_230, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 9, 59, 0, 0);
INSERT INTO `zone_private_areas` VALUES (87, @ZONE_WESTERN_THANALAN, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 6, 68, 0, 0);
INSERT INTO `zone_private_areas` VALUES (88, @ZONE_ULDAH_209, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 12, 66, 0, 0);
INSERT INTO `zone_private_areas` VALUES (89, @ZONE_ULDAH_209, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 13, 66, 0, 0);
INSERT INTO `zone_private_areas` VALUES (90, @ZONE_GRIDANIA_206, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 13, 51, 0, 0);
INSERT INTO `zone_private_areas` VALUES (91, @ZONE_SOUTH_SHROUD, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 1, 52, 0, 0);
INSERT INTO `zone_private_areas` VALUES (92, @ZONE_COERTHAS_EASTERN_LOWLANDS, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 1, 55, 0, 0);
-- Calibration: the levels of the An Officer and a Wise Man clearing (93) and Bridge (94) instances, and their music, which copies the day music of zone 130 and of Limsa Lominsa 133.
INSERT INTO `zone_private_areas` VALUES (93, @ZONE_EASTERN_LA_NOSCEA, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 1, 53, 0, 0);
INSERT INTO `zone_private_areas` VALUES (94, @ZONE_SAILORS_WARD, '/Area/PrivateArea/PrivateAreaMasterPast', 'PrivateAreaMasterPast', 1, 59, 0, 0);
INSERT INTO `zone_private_areas` VALUES (95, @ZONE_WESTERN_THANALAN, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentWar0j101', 1, 68, 68, 25);
INSERT INTO `zone_private_areas` VALUES (96, @ZONE_WESTERN_THANALAN, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentBlm0j101', 1, 68, 68, 25);
INSERT INTO `zone_private_areas` VALUES (97, @ZONE_WESTERN_THANALAN, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentPld0j101', 1, 68, 68, 25);
INSERT INTO `zone_private_areas` VALUES (98, @ZONE_EAST_SHROUD, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentDrg0j101', 1, 52, 52, 13);
INSERT INTO `zone_private_areas` VALUES (99, @ZONE_SOUTH_SHROUD, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentBrd0j101', 1, 52, 52, 13);
INSERT INTO `zone_private_areas` VALUES (100, @ZONE_EASTERN_THANALAN, '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent', 'SimpleContentMnk0j101', 1, 68, 68, 25);
