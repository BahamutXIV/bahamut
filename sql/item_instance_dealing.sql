DROP TABLE IF EXISTS `item_instance_dealing`;
CREATE TABLE IF NOT EXISTS `item_instance_dealing` (
  `item_instance_id` bigint(20) unsigned NOT NULL,
  `dealing_value` tinyint(3) unsigned NOT NULL DEFAULT 0,
  `dealing_mode` tinyint(3) unsigned NOT NULL DEFAULT 0,
  `dealing_attached1` int(10) unsigned NOT NULL DEFAULT 0,
  `dealing_attached2` int(10) unsigned NOT NULL DEFAULT 0,
  `dealing_attached3` int(10) unsigned NOT NULL DEFAULT 0,
  `dealing_tag` tinyint(3) unsigned NOT NULL DEFAULT 0,
  `bazaar_mode` tinyint(3) unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`item_instance_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
