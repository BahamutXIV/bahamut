DROP TABLE IF EXISTS `chara_quest_scenario`;
CREATE TABLE IF NOT EXISTS `chara_quest_scenario` (
  `character_id` int(10) unsigned NOT NULL,
  `slot` smallint(5) unsigned NOT NULL,
  `quest_id` int(10) unsigned NOT NULL,
  `current_phase` int(10) unsigned NOT NULL DEFAULT 0,
  `quest_data` longtext,
  `quest_flags` int(10) unsigned NOT NULL DEFAULT 0,
  `current_counter_0` smallint(5) unsigned NOT NULL DEFAULT 0,
  `current_counter_1` smallint(5) unsigned NOT NULL DEFAULT 0,
  `current_counter_2` smallint(5) unsigned NOT NULL DEFAULT 0,
  `current_counter_3` smallint(5) unsigned NOT NULL DEFAULT 0,
  `npc_ls_from` smallint(5) unsigned NOT NULL DEFAULT 0,
  `npc_ls_msg_step` smallint(5) unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`character_id`, `slot`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
