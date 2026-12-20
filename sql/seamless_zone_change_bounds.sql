-- Generated from data/zones/*/seamless_bounds.yaml by python -m tools.codegen. Do not edit.
-- Same-region boxes that flip the active zone in place. A box spans x and
-- world z; the height columns bound world y. NULL height columns mean the box
-- has no height band. A band needs both bounds, as in `zone_lines`.
DROP TABLE IF EXISTS `seamless_zone_change_bounds`;
CREATE TABLE IF NOT EXISTS `seamless_zone_change_bounds` (
  `id` int(10) unsigned NOT NULL AUTO_INCREMENT,
  `region_id` int(10) unsigned NOT NULL,
  `zone1_id` int(10) unsigned NOT NULL,
  `zone2_id` int(10) unsigned NOT NULL,
  `zone1_bounding_box_x1` float NOT NULL,
  `zone1_bounding_box_z1` float NOT NULL,
  `zone1_bounding_box_x2` float NOT NULL,
  `zone1_bounding_box_z2` float NOT NULL,
  `zone2_bounding_box_x1` float NOT NULL,
  `zone2_bounding_box_z1` float NOT NULL,
  `zone2_bounding_box_x2` float NOT NULL,
  `zone2_bounding_box_z2` float NOT NULL,
  `merge_bounding_box_x1` float NOT NULL,
  `merge_bounding_box_z1` float NOT NULL,
  `merge_bounding_box_x2` float NOT NULL,
  `merge_bounding_box_z2` float NOT NULL,
  `zone1_bounding_box_height_min` float DEFAULT NULL,
  `zone1_bounding_box_height_max` float DEFAULT NULL,
  `zone2_bounding_box_height_min` float DEFAULT NULL,
  `zone2_bounding_box_height_max` float DEFAULT NULL,
  `merge_bounding_box_height_min` float DEFAULT NULL,
  `merge_bounding_box_height_max` float DEFAULT NULL,
  PRIMARY KEY (`id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;

-- La Noscea, region 101. Boxes are a calibration.
INSERT INTO `seamless_zone_change_bounds` VALUES (1, 101, 133, 230, -457.000, 131.000, -436.000, 142.000, -460.000, 92.000, -439.000, 100.000, -454.000, 101.000, -439.000, 128.000, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (2, 101, 133, 230, -486.000, 228.000, -501.000, 218.000, -482.000, 255.000, -503.000, 242.000, -490.000, 238.000, -501.000, 229.000, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (3, 101, 133, 128, -163.700, 187.800, -179.900, 196.700, -91.850, 175.460, -76.970, 180.500, -142.500, 205.100, -128.600, 184.900, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (4, 101, 133, 230, -483.000, 200.000, -496.000, 181.000, -506.000, 206.000, -514.000, 177.000, -500.000, 198.000, -505.000, 185.000, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (5, 101, 128, 130, 877.000, -285.000, 885.000, -283.000, 922.000, -354.000, 932.000, -362.000, 901.000, -304.000, 887.000, -332.000, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (6, 101, 130, 135, 990.100, -1544.000, 988.400, -1556.400, 913.000, -1628.000, 928.000, -1630.000, 950.000, -1576.000, 962.000, -1635.000, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (7, 101, 128, 129, -469.700, -604.000, -477.000, -614.000, -546.100, -667.200, -554.500, -676.800, -522.000, -616.000, -495.000, -645.000, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (8, 101, 129, 135, -996.200, -1301.100, -984.200, -1308.300, -987.700, -1384.800, -988.000, -1398.400, -977.300, -1363.600, -977.500, -1327.200, NULL, NULL, NULL, NULL, NULL, NULL);
-- Coerthas, region 102. Boxes are a calibration.
INSERT INTO `seamless_zone_change_bounds` VALUES (9, 102, 143, 145, 693.200, 592.400, 675.800, 584.600, 780.800, 689.700, 798.300, 697.500, 728.500, 645.000, 745.500, 637.000, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (10, 102, 143, 148, -1118.600, -3.400, -1101.000, 3.400, -1249.500, 3.400, -1266.100, -3.400, -1187.200, -8.900, -1180.800, 8.900, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (11, 102, 143, 147, -230.200, 836.100, -210.600, 839.200, -302.000, 1018.200, -282.500, 1016.900, -298.000, 912.200, -306.400, 935.100, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (12, 102, 143, 144, 742.500, -322.700, 760.200, -320.100, 799.900, -551.100, 802.300, -570.300, 783.600, -400.500, 810.400, -409.700, NULL, NULL, NULL, NULL, NULL, NULL);
-- The Black Shroud, region 103. Boxes are a calibration.
INSERT INTO `seamless_zone_change_bounds` VALUES (13, 103, 150, 151, 922.500, -700.500, 933.500, -707.500, 1194.300, -946.500, 1189.400, -966.800, 1100.400, -831.000, 1075.000, -838.200, NULL, NULL, NULL, NULL, NULL, NULL);
-- The Lumberline north to Gridania, with the 150 box widened west from x
-- 435.500 to x 375.300 so a northbound player on the corridor the merge and
-- 154 boxes describe still crosses it. Marker 3037 of sheet 2Dmap_marker.csv
-- puts the Lumberline gate at Black Shroud world (382, 374).
INSERT INTO `seamless_zone_change_bounds` VALUES (14, 103, 150, 154, 452.500, 119.200, 375.300, 108.100, 380.500, 410.500, 388.500, 421.800, 375.300, 215.200, 387.500, 228.000, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (15, 103, 150, 153, -648.800, -836.500, -659.800, -819.500, -1058.900, -506.400, -1075.400, -522.600, -832.800, -657.900, -831.400, -685.700, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (16, 103, 150, 152, -840.500, -1350.500, -857.500, -1351.800, -901.900, -1603.500, -890.100, -1607.100, -918.300, -1478.000, -869.600, -1464.400, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (17, 103, 206, 150, -194.500, -1085.800, -189.500, -1090.100, -197.100, -1075.200, -186.950, -1073.000, -194.500, -1079.100, -189.500, -1081.860, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (18, 103, 155, 206, 115.000, -1219.000, 55.000, -1217.000, 102.500, -1239.500, 90.600, -1234.200, 98.900, -1223.900, 106.100, -1231.800, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (19, 103, 155, 150, 317.500, -1021.960, 322.500, -1025.900, 313.000, -1011.200, 326.900, -1009.000, 317.500, -1014.800, 322.500, -1018.050, NULL, NULL, NULL, NULL, NULL, NULL);
-- Thanalan, region 104. Boxes are a calibration.
INSERT INTO `seamless_zone_change_bounds` VALUES (20, 104, 175, 170, 62.700, 122.600, 77.800, 108.300, 94.000, 176.000, 104.000, 195.000, 94.500, 175.000, 105.000, 124.000, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (21, 104, 175, 170, -134.000, -1.300, -147.800, -13.800, -79.000, -30.000, -61.000, -39.000, -132.000, -40.000, -81.000, -27.000, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (22, 104, 175, 170, 24.700, 46.400, 28.600, 28.300, -15.000, -13.000, -26.600, -29.000, -7.000, -26.000, 26.000, 15.000, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (23, 104, 175, 209, -101.600, 118.500, -110.600, 125.700, -96.000, 138.800, -107.800, 136.600, -99.300, 125.000, -108.100, 135.600, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (24, 104, 175, 209, -243.000, 82.000, -208.000, 107.000, -264.000, 138.000, -230.000, 173.000, -254.000, 109.000, -220.000, 128.000, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (25, 104, 175, 209, 0.000, 173.000, 24.000, 179.000, -23.000, 204.000, 9.000, 232.000, -6.000, 185.000, 13.000, 201.000, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (26, 104, 175, 209, -20.000, 99.000, 5.000, 119.000, -57.000, 124.000, -31.000, 145.000, -41.000, 115.000, -15.000, 127.000, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (27, 104, 170, 172, -596.000, -405.500, -621.300, -403.600, -828.500, -336.600, -833.500, -297.200, -689.300, -419.500, -659.400, -402.900, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (28, 104, 170, 173, -229.000, -733.300, -222.200, -739.400, -473.900, -913.400, -472.500, -927.500, -390.400, -851.900, -377.600, -876.100, NULL, NULL, NULL, NULL, NULL, NULL);
-- The Royal Sunway east across Thanalan. The route text OCRed from the
-- dialogue box at 00:03:51 of youtube-watcher:output/videos/r80Zj4kmhUw.txt
-- reads "Royal Sunway east out of Thanalan to wher[e it] meets the Lumberline,
-- then follow the Lumberline north all the way to [Gridania]", which is the
-- only retail corroboration of the two roads rows 14 and 29 carry.
INSERT INTO `seamless_zone_change_bounds` VALUES (29, 104, 170, 171, 749.700, -585.000, 732.000, -568.700, 931.500, -624.500, 914.500, -599.900, 877.000, -595.500, 874.300, -629.900, NULL, NULL, NULL, NULL, NULL, NULL);
INSERT INTO `seamless_zone_change_bounds` VALUES (30, 104, 171, 174, 1433.900, 465.400, 1428.100, 475.500, 1446.500, 480.400, 1440.500, 485.700, 1441.800, 478.500, 1432.500, 479.500, NULL, NULL, NULL, NULL, NULL, NULL);
-- Dungeon and cave entrances. Boxes and bands are a calibration.
-- The bands keep terrain stacked above or below an entrance from firing the
-- flip.
INSERT INTO `seamless_zone_change_bounds` VALUES (31, 104, 172, 178, -720.000, -110.000, -692.300, -80.000, -692.300, -110.000, -660.000, -80.000, -705.000, -100.000, -675.000, -85.000, 102.000, 118.000, 102.000, 118.000, 102.000, 118.000);
INSERT INTO `seamless_zone_change_bounds` VALUES (32, 101, 128, 235, 250.000, 270.000, 282.200, 310.000, 282.200, 250.000, 315.000, 290.000, 260.000, 265.000, 305.000, 305.000, 11.000, 27.000, 11.000, 27.000, 11.000, 27.000);
INSERT INTO `seamless_zone_change_bounds` VALUES (33, 101, 129, 131, -1760.000, -1460.000, -1735.000, -1440.350, -1760.000, -1440.350, -1735.000, -1410.000, -1765.000, -1455.000, -1730.000, -1415.000, 11.000, 27.000, 11.000, 27.000, 11.000, 27.000);
INSERT INTO `seamless_zone_change_bounds` VALUES (34, 101, 130, 132, 1120.000, -755.000, 1150.000, -729.840, 1120.000, -729.840, 1150.000, -705.000, 1115.000, -750.000, 1155.000, -710.000, 11.000, 27.000, 11.000, 27.000, 11.000, 27.000);
INSERT INTO `seamless_zone_change_bounds` VALUES (35, 101, 135, 137, 60.000, -2786.640, 100.000, -2760.000, 60.000, -2815.000, 100.000, -2786.640, 55.000, -2810.000, 105.000, -2765.000, 40.000, 56.000, 40.000, 56.000, 40.000, 56.000);
INSERT INTO `seamless_zone_change_bounds` VALUES (36, 103, 152, 157, -715.000, -1959.610, -675.000, -1930.000, -715.000, -1985.000, -675.000, -1959.610, -720.000, -1980.000, -670.000, -1935.000, 0.000, 16.000, 0.000, 16.000, 0.000, 16.000);
INSERT INTO `seamless_zone_change_bounds` VALUES (37, 103, 150, 158, 279.010, -290.000, 315.000, -240.000, 245.000, -290.000, 279.010, -240.000, 250.000, -285.000, 310.000, -245.000, -12.000, 13.000, -12.000, 13.000, -12.000, 13.000);
INSERT INTO `seamless_zone_change_bounds` VALUES (38, 104, 173, 176, 75.000, -1074.780, 120.000, -1035.000, 75.000, -1120.000, 120.000, -1074.780, 70.000, -1115.000, 125.000, -1040.000, 160.000, 176.000, 160.000, 176.000, 160.000, 176.000);
INSERT INTO `seamless_zone_change_bounds` VALUES (39, 103, 152, 157, -1028.000, -2395.000, -1016.000, -2384.000, -1046.000, -2386.000, -1033.000, -2375.000, -1046.000, -2395.000, -1016.000, -2375.000, -12.000, 0.000, -12.000, 0.000, -12.000, 0.000);
