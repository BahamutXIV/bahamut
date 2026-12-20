DROP TABLE IF EXISTS `chara_inventory`;
CREATE TABLE IF NOT EXISTS `chara_inventory` (
  `character_id` int(10) unsigned NOT NULL,
  `item_instance_id` bigint(20) unsigned NOT NULL,
  `item_package` smallint(5) unsigned NOT NULL,
  `slot` smallint(5) unsigned NOT NULL,
  PRIMARY KEY (`character_id`, `item_instance_id`),
  UNIQUE KEY `uniq_chara_inventory_slot` (`character_id`, `item_package`, `slot`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
