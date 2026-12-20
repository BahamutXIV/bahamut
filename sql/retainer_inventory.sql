DROP TABLE IF EXISTS `retainer_inventory`;
CREATE TABLE IF NOT EXISTS `retainer_inventory` (
  `retainer_id` int(10) unsigned NOT NULL,
  `item_instance_id` bigint(20) unsigned NOT NULL,
  `item_package` smallint(5) unsigned NOT NULL,
  `slot` smallint(5) unsigned NOT NULL,
  PRIMARY KEY (`item_instance_id`),
  UNIQUE KEY `uniq_retainer_inventory_slot` (`retainer_id`, `item_package`, `slot`),
  CONSTRAINT `fk_retainer_inventory_retainer` FOREIGN KEY (`retainer_id`) REFERENCES `retainers` (`id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
