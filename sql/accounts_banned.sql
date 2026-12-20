DROP TABLE IF EXISTS `accounts_banned`;
CREATE TABLE IF NOT EXISTS `accounts_banned` (
  `account_id` int(11) unsigned NOT NULL,
  `banned_at` datetime NOT NULL,
  `unbanned_at` datetime NOT NULL,
  `comment` varchar(512) DEFAULT NULL,
  PRIMARY KEY (`account_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
