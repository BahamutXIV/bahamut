DROP TABLE IF EXISTS `mob_races`;
CREATE TABLE IF NOT EXISTS `mob_races` (
  `mob_race_id` int(11) unsigned NOT NULL AUTO_INCREMENT,
  `name` varchar(255) NOT NULL,
  `model_size` tinyint(3) unsigned NOT NULL DEFAULT 1,
  `speed` tinyint(3) unsigned NOT NULL DEFAULT 0,
  `detection` smallint(5) unsigned NOT NULL DEFAULT 0,
  `hp_rank` tinyint(3) unsigned NOT NULL DEFAULT 3,
  `mp_rank` tinyint(3) unsigned NOT NULL DEFAULT 3,
  `str_rank` tinyint(3) unsigned NOT NULL DEFAULT 3,
  `vit_rank` tinyint(3) unsigned NOT NULL DEFAULT 3,
  `dex_rank` tinyint(3) unsigned NOT NULL DEFAULT 3,
  `int_rank` tinyint(3) unsigned NOT NULL DEFAULT 3,
  `mnd_rank` tinyint(3) unsigned NOT NULL DEFAULT 3,
  `pie_rank` tinyint(3) unsigned NOT NULL DEFAULT 3,
  `att` smallint(4) unsigned NOT NULL DEFAULT 1,
  `acc` smallint(4) unsigned NOT NULL DEFAULT 1,
  `def` smallint(4) unsigned NOT NULL DEFAULT 1,
  `eva` smallint(4) unsigned NOT NULL DEFAULT 1,
  `slash` smallint NOT NULL DEFAULT 0,
  `pierce` smallint NOT NULL DEFAULT 0,
  `h2h` smallint NOT NULL DEFAULT 0,
  `blunt` smallint NOT NULL DEFAULT 0,
  `fire` smallint NOT NULL DEFAULT 0,
  `ice` smallint NOT NULL DEFAULT 0,
  `wind` smallint NOT NULL DEFAULT 0,
  `lightning` smallint NOT NULL DEFAULT 0,
  `earth` smallint NOT NULL DEFAULT 0,
  `water` smallint NOT NULL DEFAULT 0,
  `element` tinyint(4) unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`mob_race_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;

-- Fire through water are elemental damage-taken adjustments in
-- percent; element uses actionProperty IDs.
INSERT INTO `mob_races` VALUES (1001, 'Puk', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 20, -30, -10, 10, 10, 7);
INSERT INTO `mob_races` VALUES (1002, 'Raptor', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 20, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1003, 'Antelope', 1, 8, 1, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 0, -30, 20, 8);
INSERT INTO `mob_races` VALUES (1004, 'Hippogryph', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, -10, 10, -10, -30, 20, 0, 9);
INSERT INTO `mob_races` VALUES (1005, 'Opo-opo', 1, 8, 1, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, -30, 0, 20, -10, 10, 10, 5);
INSERT INTO `mob_races` VALUES (1006, 'Gnat', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, -10, 10, -10, -30, 20, 0, 9);
INSERT INTO `mob_races` VALUES (1007, 'Basilisk', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, -30, 0, 20, -10, 10, 10, 5);
INSERT INTO `mob_races` VALUES (1008, 'Buffalo', 1, 8, 4, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 0, -30, 20, 8);
INSERT INTO `mob_races` VALUES (1009, 'Sabotender', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, -10, 10, -10, -30, 20, 0, 9);
INSERT INTO `mob_races` VALUES (1010, 'Morbol', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1011, 'Crab', 1, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 20, 0, -30, 10);
INSERT INTO `mob_races` VALUES (1012, 'Vulture', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 20, -30, -10, 10, 10, 7);
INSERT INTO `mob_races` VALUES (1013, 'Salamander', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 20, 0, -30, 10);
INSERT INTO `mob_races` VALUES (1014, 'Wolf', 1, 8, 2, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, -10, 10, -10, -30, 20, 0, 9);
INSERT INTO `mob_races` VALUES (1015, 'Boar', 1, 8, 2, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, -30, 0, 20, -10, 10, 10, 5);
INSERT INTO `mob_races` VALUES (1016, 'Bomb', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, -30, 0, 20, -10, 10, 10, 5);
INSERT INTO `mob_races` VALUES (1017, 'Ahriman', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 0, -30, 20, 8);
INSERT INTO `mob_races` VALUES (1018, 'Zombie', 1, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1019, 'Wight', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 20, -30, 0, 10, -10, -10, 6);
INSERT INTO `mob_races` VALUES (1020, 'Cockatrice', 1, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 20, -30, -10, 10, 10, 7);
INSERT INTO `mob_races` VALUES (1021, 'Coblyn', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 0, -30, 20, 8);
INSERT INTO `mob_races` VALUES (1022, 'Drake', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, -30, 0, 20, -10, 10, 10, 5);
INSERT INTO `mob_races` VALUES (1023, 'Aldgoats', 1, 8, 1, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 0, -30, 20, 8);
INSERT INTO `mob_races` VALUES (1024, 'Juggernaut', 1, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1025, 'Ogre', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1026, 'Imp', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 20, -30, 0, 10, -10, -10, 6);
INSERT INTO `mob_races` VALUES (1027, 'Flytrap', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 20, -30, -10, 10, 10, 7);
INSERT INTO `mob_races` VALUES (1028, 'Treant', 1, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1029, 'Apkallu', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 20, 0, -30, 10);
INSERT INTO `mob_races` VALUES (1030, 'Antling', 1, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 0, -30, 20, 8);
INSERT INTO `mob_races` VALUES (1031, 'Gigantoad', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 20, 0, -30, 10);
INSERT INTO `mob_races` VALUES (1032, 'Couerl', 1, 8, 15, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, -10, 10, -10, -30, 20, 0, 9);
INSERT INTO `mob_races` VALUES (1033, 'Goobbue', 1, 8, 4, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1034, 'Flan', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 20, 0, -30, 10);
INSERT INTO `mob_races` VALUES (1035, 'Gargoyle', 1, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1036, 'Dodo', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1037, 'Diremite', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 0, -30, 20, 8);
INSERT INTO `mob_races` VALUES (1038, 'Wyvern', 1, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1039, 'Weevil', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1040, 'Rat', 1, 8, 2, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 0, -30, 20, 8);
INSERT INTO `mob_races` VALUES (1041, 'Bat', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 20, -30, -10, 10, 10, 7);
INSERT INTO `mob_races` VALUES (1042, 'Slug', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 20, 0, -30, 10);
INSERT INTO `mob_races` VALUES (1043, 'Ghost', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 20, -30, 0, 10, -10, -10, 6);
INSERT INTO `mob_races` VALUES (1044, 'Phurble', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1045, 'Angler', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1046, 'Fire Elemental', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, -30, 0, 20, -10, 10, 10, 5);
INSERT INTO `mob_races` VALUES (1047, 'Ice Elemental', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 20, -30, 0, 10, -10, -10, 6);
INSERT INTO `mob_races` VALUES (1048, 'Wind Elemental', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 20, -30, -10, 10, 10, 7);
INSERT INTO `mob_races` VALUES (1049, 'Earth Elemental', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 0, -30, 20, 8);
INSERT INTO `mob_races` VALUES (1050, 'Lightning Elemental', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, -10, 10, -10, -30, 20, 0, 9);
INSERT INTO `mob_races` VALUES (1051, 'Water Elemental', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 20, 0, -30, 10);
INSERT INTO `mob_races` VALUES (1052, 'Elemental', 1, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1053, 'Swarm', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 20, -30, -10, 10, 10, 7);
INSERT INTO `mob_races` VALUES (1054, 'Jellyfish', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 20, 0, -30, 10);
INSERT INTO `mob_races` VALUES (1055, 'Yarzon', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 20, -30, 0, 10, -10, -10, 6);
INSERT INTO `mob_races` VALUES (1056, 'Chigoe', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, -30, 0, 20, -10, 10, 10, 5);
INSERT INTO `mob_races` VALUES (1057, 'Hedgemole', 1, 8, 4, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 0, -30, 20, 8);
INSERT INTO `mob_races` VALUES (1058, 'Firefly', 1, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1059, 'Funguar', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 20, -30, 0, 10, -10, -10, 6);
INSERT INTO `mob_races` VALUES (1060, 'Sheep', 1, 8, 1, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1062, 'Spriggan', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, -10, 10, -10, -30, 20, 0, 9);
INSERT INTO `mob_races` VALUES (1063, 'Qiqirn', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 0, -30, 20, 8);
INSERT INTO `mob_races` VALUES (1064, 'Ixal', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 20, -30, -10, 10, 10, 7);
INSERT INTO `mob_races` VALUES (1065, 'Amaljaa', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, -30, 0, 20, -10, 10, 10, 5);
INSERT INTO `mob_races` VALUES (1066, 'Kobold', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 0, -30, 20, 8);
INSERT INTO `mob_races` VALUES (1067, 'Sylph', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, -10, 10, -10, -30, 20, 0, 9);
INSERT INTO `mob_races` VALUES (1068, 'Dragon', 1, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1069, 'Ascian', 1, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1070, 'Imperial', 1, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1071, 'Bandit', 1, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1072, 'Pirate', 1, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1073, 'Ifrit', 1, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, -30, 0, 20, -10, 10, 10, 5);
INSERT INTO `mob_races` VALUES (1074, 'Titan', 1, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 0, -30, 20, 8);
INSERT INTO `mob_races` VALUES (1076, 'Crab', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 10, -10, 10, 20, 0, -30, 10);
INSERT INTO `mob_races` VALUES (1089, 'Golem', 1, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1095, 'Garuda', 1, 0, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 20, -30, -10, 10, 10, 7);
INSERT INTO `mob_races` VALUES (1100, 'Will-O-Wisp', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, -30, 0, 20, -10, 10, 10, 5);
INSERT INTO `mob_races` VALUES (1101, 'Person', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
INSERT INTO `mob_races` VALUES (1103, 'Goblin', 1, 8, 0, 3, 3, 3, 3, 3, 3, 3, 3, 1, 1, 1, 1, 0, 0, 0, 0, -30, 0, 20, -10, 10, 10, 5);
