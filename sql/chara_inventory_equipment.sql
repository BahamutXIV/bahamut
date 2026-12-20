DROP TABLE IF EXISTS `chara_inventory_equipment`;
CREATE TABLE IF NOT EXISTS `chara_inventory_equipment` (
  `character_id` int(10) unsigned NOT NULL,
  `class_id` smallint(5) unsigned NOT NULL,
  `equip_slot` smallint(5) unsigned NOT NULL,
  `item_instance_id` bigint(20) unsigned NOT NULL,
  PRIMARY KEY (`character_id`, `class_id`, `equip_slot`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
