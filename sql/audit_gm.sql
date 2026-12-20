DROP TABLE IF EXISTS `audit_gm`;
CREATE TABLE IF NOT EXISTS `audit_gm` (
  `date_time` datetime(3) NOT NULL,
  `gm_name` varchar(32) NOT NULL,
  `command` varchar(40) NOT NULL,
  `full_string` varchar(200) NOT NULL,
  PRIMARY KEY (`date_time`, `gm_name`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
