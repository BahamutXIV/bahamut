-- Generated from data/zones/*/zone_lines.yaml by python -m tools.codegen. Do not edit.
-- Hard loading-screen crossings between two zones in different regions. A row
-- fires for a player in `source_zone_id` inside the source box, and lands them
-- in `destination_zone_id`.
-- Both this table and `seamless_zone_change_bounds` name the second horizontal
-- axis `z` and are fed `position.z`.
-- NULL height columns mean the row has no height band.
DROP TABLE IF EXISTS `zone_lines`;
CREATE TABLE IF NOT EXISTS `zone_lines` (
  `id` int(10) unsigned NOT NULL AUTO_INCREMENT,
  `source_zone_id` int(10) unsigned NOT NULL,
  `source_bounding_box_x1` float NOT NULL,
  `source_bounding_box_z1` float NOT NULL,
  `source_bounding_box_x2` float NOT NULL,
  `source_bounding_box_z2` float NOT NULL,
  `source_height_min` float DEFAULT NULL,
  `source_height_max` float DEFAULT NULL,
  `destination_zone_id` int(10) unsigned NOT NULL,
  `spawn_type` tinyint(3) unsigned NOT NULL DEFAULT 15,
  `destination_x` float NOT NULL,
  `destination_y` float NOT NULL,
  `destination_z` float NOT NULL,
  `destination_rotation` float NOT NULL,
  `destination_lateral_spread` float NOT NULL DEFAULT 0,
  PRIMARY KEY (`id`),
  KEY `idx_zone_lines_source` (`source_zone_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;

-- The one Thanalan to Black Shroud border the client draws sits at Thanalan
-- world (2048, -1231) and Black Shroud world (764, 1845): markers 2025 and 3026
-- of sheet 2Dmap_marker.csv, extraction 2012.09.19.0001, recorded in
-- xivl-client-data:manifests/map_marker_resources.json. Box extents, height
-- bands, landings, rotations and spreads are bahamut placement, each box
-- extended outward past its marker. spawn_type 15 is the client's fade with no animation.
INSERT INTO `zone_lines` VALUES (1, 154, 755.000, 1795.000, 800.000, 1852.000, -25.000, 5.000, 171, 15, 1923.790, 280.162, -1155.275, -0.800, 4.000);
INSERT INTO `zone_lines` VALUES (2, 171, 2000.000, -1240.000, 2056.000, -1190.000, 265.000, 295.000, 154, 15, 766.608, -11.949, 1762.506, 2.930, 1.500);
-- The West Shroud to Mor Dhona border sits at Black Shroud world (-2792, -392)
-- and Mor Dhona world (914, -220): markers 3028 and 5006 of sheet
-- 2Dmap_marker.csv, extraction 2012.09.19.0001, through the same map offsets
-- as rows 1 and 2. Boxes, height bands, landings, rotations and spreads are
-- bahamut placement: each box extends outward past its marker as rows 1 and 2
-- do. Row 3 lands on a floor probed from the zone collision mesh. Row 4 lands
-- on an owner-recorded standing position, east of the row 3 source box
-- (x -2840 to -2784) so the landing cannot fire row 3 again.
INSERT INTO `zone_lines` VALUES (3, 153, -2840.000, -420.000, -2784.000, -364.000, -45.000, 15.000, 190, 15, 870.000, 32.600, -220.000, -1.571, 1.500);
INSERT INTO `zone_lines` VALUES (4, 190, 906.000, -248.000, 962.000, -192.000, 20.000, 55.000, 153, 15, -2743.016, -36.478, -388.268, 2.203, 1.500);
-- Each Grand Company office leaves to its city through a loading-screen line.
-- Source boxes, height bands, rotations and spreads are bahamut placement, not
-- client collision data, and stay CALIBRATION-pending a live walk. Every box
-- sits 2 yalms past the office entry landing (160, 0, -155) so an arrival does
-- not fire it, and each landing is the city destination the market ward exit
-- uses. Source and destination zones sit in different regions.
INSERT INTO `zone_lines` VALUES (5, 233, 154.000, -153.000, 166.000, -143.000, -2.000, 3.000, 175, 15, -210.000, 190.000, 25.000, 0.650, 2.000);
INSERT INTO `zone_lines` VALUES (6, 234, 154.000, -153.000, 166.000, -143.000, -2.000, 3.000, 206, 15, -180.000, 22.000, -1408.000, 1.500, 2.000);
INSERT INTO `zone_lines` VALUES (7, 232, 154.000, -153.000, 166.000, -143.000, -2.000, 3.000, 230, 15, -420.000, 41.000, 435.000, -3.140, 2.000);
-- The overland borders from the North Shroud to Coerthas, from Coerthas to Mor
-- Dhona and from Mor Dhona to Thanalan. Each source box starts at an
-- owner-recorded standing position where the crossing fires and extends outward
-- over the dead-end ground beyond it. The Black Shroud and Coerthas markers 3027
-- and 4020, the Coerthas marker 4021 and the Thanalan marker 2026 of sheet
-- 2Dmap_marker.csv, extraction 2012.09.19.0001, sit within 20 yalms of those
-- positions. The Coerthas side of the Shroud border is the Eastern Lowlands (145)
-- collision mesh, and the Thanalan side of the Mor Dhona border is the Northern
-- Thanalan (173) mesh. Boxes, height bands and landings are bahamut placement
-- fitted to the zone collision meshes, and every landing sits on navmesh floor
-- at least 31 yalms outside the reverse box.
INSERT INTO `zone_lines` VALUES (8, 152, -1690.000, -1940.000, -1629.000, -1906.000, 10.000, 48.000, 145, 15, 1856.000, 144.000, 1821.000, -3.000, 1.500);
INSERT INTO `zone_lines` VALUES (9, 145, 1806.000, 1853.000, 1900.000, 1890.000, 133.000, 169.000, 152, 15, -1590.000, 20.560, -1902.000, 0.509, 1.500);
INSERT INTO `zone_lines` VALUES (10, 147, 142.000, 2738.000, 198.000, 2794.000, 115.000, 155.000, 190, 15, 245.000, 43.540, -895.000, -1.491, 1.500);
INSERT INTO `zone_lines` VALUES (11, 190, 276.000, -974.000, 332.000, -918.000, 30.000, 65.000, 147, 15, 112.000, 126.900, 2721.000, -1.971, 1.500);
INSERT INTO `zone_lines` VALUES (12, 190, -505.000, 854.000, -410.000, 950.000, -5.000, 31.000, 173, 15, -22.000, 264.740, -2812.000, -1.012, 1.500);
INSERT INTO `zone_lines` VALUES (13, 173, 10.000, -2920.000, 100.000, -2832.000, 253.000, 282.000, 190, 15, -384.000, 8.150, 830.000, 2.410, 1.500);
