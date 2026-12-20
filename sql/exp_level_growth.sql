-- Source: xivl-captures:studies/elemen-level-exp/derived/level-growth.csv
DROP TABLE IF EXISTS `exp_level_growth`;
CREATE TABLE IF NOT EXISTS `exp_level_growth` (
  `level` tinyint(3) unsigned NOT NULL,
  `exp_to_next_level` int(10) unsigned NOT NULL,
  `physical_bonus_point` tinyint(3) unsigned DEFAULT NULL,
  `physical_bonus_max_per_attribute` tinyint(3) unsigned DEFAULT NULL,
  PRIMARY KEY (`level`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;

INSERT INTO `exp_level_growth` VALUES (1, 570, NULL, NULL);
INSERT INTO `exp_level_growth` VALUES (2, 700, NULL, NULL);
INSERT INTO `exp_level_growth` VALUES (3, 880, NULL, NULL);
INSERT INTO `exp_level_growth` VALUES (4, 1100, NULL, NULL);
INSERT INTO `exp_level_growth` VALUES (5, 1500, NULL, NULL);
INSERT INTO `exp_level_growth` VALUES (6, 1800, NULL, NULL);
INSERT INTO `exp_level_growth` VALUES (7, 2300, NULL, NULL);
INSERT INTO `exp_level_growth` VALUES (8, 3200, NULL, NULL);
INSERT INTO `exp_level_growth` VALUES (9, 4300, NULL, NULL);
INSERT INTO `exp_level_growth` VALUES (10, 5000, 5, 3);
INSERT INTO `exp_level_growth` VALUES (11, 5900, 6, 3);
INSERT INTO `exp_level_growth` VALUES (12, 6800, 7, 4);
INSERT INTO `exp_level_growth` VALUES (13, 7700, 8, 4);
INSERT INTO `exp_level_growth` VALUES (14, 8700, 9, 5);
INSERT INTO `exp_level_growth` VALUES (15, 9700, 10, 5);
INSERT INTO `exp_level_growth` VALUES (16, 11000, 11, 6);
INSERT INTO `exp_level_growth` VALUES (17, 12000, 12, 6);
INSERT INTO `exp_level_growth` VALUES (18, 13000, 13, 7);
INSERT INTO `exp_level_growth` VALUES (19, 15000, 14, 7);
INSERT INTO `exp_level_growth` VALUES (20, 16000, 15, 8);
INSERT INTO `exp_level_growth` VALUES (21, 20000, 16, 8);
INSERT INTO `exp_level_growth` VALUES (22, 22000, 17, 9);
INSERT INTO `exp_level_growth` VALUES (23, 23000, 18, 9);
INSERT INTO `exp_level_growth` VALUES (24, 25000, 19, 10);
INSERT INTO `exp_level_growth` VALUES (25, 27000, 20, 10);
INSERT INTO `exp_level_growth` VALUES (26, 29000, 21, 11);
INSERT INTO `exp_level_growth` VALUES (27, 31000, 22, 11);
INSERT INTO `exp_level_growth` VALUES (28, 33000, 23, 12);
INSERT INTO `exp_level_growth` VALUES (29, 35000, 24, 12);
INSERT INTO `exp_level_growth` VALUES (30, 38000, 25, 13);
INSERT INTO `exp_level_growth` VALUES (31, 45000, 26, 13);
INSERT INTO `exp_level_growth` VALUES (32, 47000, 27, 14);
INSERT INTO `exp_level_growth` VALUES (33, 50000, 28, 14);
INSERT INTO `exp_level_growth` VALUES (34, 53000, 29, 15);
INSERT INTO `exp_level_growth` VALUES (35, 56000, 30, 15);
INSERT INTO `exp_level_growth` VALUES (36, 59000, 31, 16);
INSERT INTO `exp_level_growth` VALUES (37, 62000, 32, 16);
INSERT INTO `exp_level_growth` VALUES (38, 65000, 33, 17);
INSERT INTO `exp_level_growth` VALUES (39, 68000, 34, 17);
INSERT INTO `exp_level_growth` VALUES (40, 71000, 35, 18);
INSERT INTO `exp_level_growth` VALUES (41, 74000, 36, 18);
INSERT INTO `exp_level_growth` VALUES (42, 78000, 37, 19);
INSERT INTO `exp_level_growth` VALUES (43, 81000, 38, 19);
INSERT INTO `exp_level_growth` VALUES (44, 85000, 39, 20);
INSERT INTO `exp_level_growth` VALUES (45, 89000, 40, 20);
INSERT INTO `exp_level_growth` VALUES (46, 92000, 41, 21);
INSERT INTO `exp_level_growth` VALUES (47, 96000, 42, 21);
INSERT INTO `exp_level_growth` VALUES (48, 100000, 43, 22);
INSERT INTO `exp_level_growth` VALUES (49, 100000, 44, 22);
INSERT INTO `exp_level_growth` VALUES (50, 110000, 45, 23);
