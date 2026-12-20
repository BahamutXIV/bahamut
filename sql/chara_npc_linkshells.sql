DROP TABLE IF EXISTS `chara_npc_linkshells`;
CREATE TABLE IF NOT EXISTS `chara_npc_linkshells` (
  `character_id` int(11) unsigned NOT NULL,
  `npc_linkshell_id` smallint(5) unsigned NOT NULL,
  `is_calling` tinyint(1) unsigned NOT NULL DEFAULT 0,
  `is_extra` tinyint(1) unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`character_id`, `npc_linkshell_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
