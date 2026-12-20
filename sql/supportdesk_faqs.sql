DROP TABLE IF EXISTS `supportdesk_faqs`;
CREATE TABLE IF NOT EXISTS `supportdesk_faqs` (
  `slot` tinyint(4) NOT NULL,
  `language_code` tinyint(4) NOT NULL,
  `title` varchar(128) NOT NULL,
  `body` text NOT NULL,
  PRIMARY KEY (`slot`, `language_code`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;

INSERT INTO `supportdesk_faqs` VALUES (0, 1, 'Welcome', 'Welcome to this FINAL FANTASY XIV 1.23b development server. It is a work in progress, so some features may be incomplete or unstable.');
