DROP TABLE IF EXISTS `supportdesk_issues`;
CREATE TABLE IF NOT EXISTS `supportdesk_issues` (
  `slot` smallint(4) unsigned NOT NULL,
  `title` varchar(50) NOT NULL,
  PRIMARY KEY (`slot`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;

INSERT INTO `supportdesk_issues` VALUES (0, 'Report Harassment');
INSERT INTO `supportdesk_issues` VALUES (1, 'Report Cheating');
INSERT INTO `supportdesk_issues` VALUES (2, 'Report a Bug or Glitch');
INSERT INTO `supportdesk_issues` VALUES (3, 'Leave Suggestion');
