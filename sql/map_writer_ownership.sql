DROP TABLE IF EXISTS `map_writer_ownership`;
CREATE TABLE IF NOT EXISTS `map_writer_ownership` (
  `endpoint` varchar(32) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
  `owner_token` char(32) CHARACTER SET ascii COLLATE ascii_bin NOT NULL,
  PRIMARY KEY (`endpoint`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
