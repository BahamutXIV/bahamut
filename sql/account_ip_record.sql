DROP TABLE IF EXISTS `account_ip_record`;
CREATE TABLE IF NOT EXISTS `account_ip_record` (
  `login_time` datetime NOT NULL,
  `account_id` int(11) unsigned NOT NULL,
  `client_ip` varchar(45) NOT NULL,
  `outcome` enum('success','fail','lockout') NOT NULL,
  PRIMARY KEY (`login_time`, `account_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
