DROP TABLE IF EXISTS `supportdesk_tickets`;
CREATE TABLE IF NOT EXISTS `supportdesk_tickets` (
  `id` int(20) unsigned NOT NULL AUTO_INCREMENT,
  `name` varchar(32) NOT NULL,
  `title` varchar(128) NOT NULL,
  `body` text NOT NULL,
  `language_code` smallint(4) unsigned NOT NULL,
  `is_open` tinyint(1) unsigned NOT NULL DEFAULT 1,
  PRIMARY KEY (`id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
