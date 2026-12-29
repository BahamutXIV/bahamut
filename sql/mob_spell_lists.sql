DROP TABLE IF EXISTS `mob_spell_lists`;
CREATE TABLE IF NOT EXISTS `mob_spell_lists` (
  `spell_list_id` int(10) unsigned NOT NULL DEFAULT 0,
  `spell_id` int(10) unsigned NOT NULL DEFAULT 0,
  PRIMARY KEY (`spell_list_id`, `spell_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;

-- Spell list 1
INSERT INTO `mob_spell_lists` VALUES (1, 27308); -- blizzard
INSERT INTO `mob_spell_lists` VALUES (1, 27309); -- blizzara
INSERT INTO `mob_spell_lists` VALUES (1, 27313); -- thunder
INSERT INTO `mob_spell_lists` VALUES (1, 27314); -- thundara
INSERT INTO `mob_spell_lists` VALUES (1, 27346); -- cure
INSERT INTO `mob_spell_lists` VALUES (1, 27350); -- stoneskin
INSERT INTO `mob_spell_lists` VALUES (1, 27355); -- stone
INSERT INTO `mob_spell_lists` VALUES (1, 27356); -- stonera

-- Spell list 2
INSERT INTO `mob_spell_lists` VALUES (2, 27310); -- fire
INSERT INTO `mob_spell_lists` VALUES (2, 27313); -- thunder

-- Spell list 3: Kobold Acolyte
INSERT INTO `mob_spell_lists` VALUES (3, 27355); -- stone
INSERT INTO `mob_spell_lists` VALUES (3, 27356); -- stonera

-- Spell list 4
INSERT INTO `mob_spell_lists` VALUES (4, 27346); -- cure
INSERT INTO `mob_spell_lists` VALUES (4, 27350); -- stoneskin
INSERT INTO `mob_spell_lists` VALUES (4, 27353); -- aero

-- Spell list 5: Spriggan, the pair its default stone (body 1024) carries
INSERT INTO `mob_spell_lists` VALUES (5, 27353); -- aero
INSERT INTO `mob_spell_lists` VALUES (5, 27355); -- stone

-- Spell list 6: Plain Pudding, the aspect spells a pudding may carry
INSERT INTO `mob_spell_lists` VALUES (6, 27308); -- blizzard
INSERT INTO `mob_spell_lists` VALUES (6, 27310); -- fire
INSERT INTO `mob_spell_lists` VALUES (6, 27313); -- thunder
INSERT INTO `mob_spell_lists` VALUES (6, 27353); -- aero
INSERT INTO `mob_spell_lists` VALUES (6, 27355); -- stone

-- Spell lists 6001-6037: notorious monsters. The 23xxx rows are mob skills
-- and never cast from a list. Of the 28xxx spells, only those with a leaf do.
-- Spell list 6001
INSERT INTO `mob_spell_lists` VALUES (6001, 23511); -- blizzard_ii
INSERT INTO `mob_spell_lists` VALUES (6001, 23512); -- frost_ii
INSERT INTO `mob_spell_lists` VALUES (6001, 23530); -- paralyze
INSERT INTO `mob_spell_lists` VALUES (6001, 28638); -- paralyze
INSERT INTO `mob_spell_lists` VALUES (6001, 28938); -- blizzard_ii
INSERT INTO `mob_spell_lists` VALUES (6001, 28967); -- frost_ii

-- Spell list 6004
INSERT INTO `mob_spell_lists` VALUES (6004, 23508); -- fire_ii
INSERT INTO `mob_spell_lists` VALUES (6004, 23509); -- burn_ii
INSERT INTO `mob_spell_lists` VALUES (6004, 28933); -- fire_ii
INSERT INTO `mob_spell_lists` VALUES (6004, 28963); -- burn_ii

-- Spell list 6009
INSERT INTO `mob_spell_lists` VALUES (6009, 23526); -- blind
INSERT INTO `mob_spell_lists` VALUES (6009, 28593); -- scourge_ii
INSERT INTO `mob_spell_lists` VALUES (6009, 28622); -- shadowsear
INSERT INTO `mob_spell_lists` VALUES (6009, 28640); -- blind

-- Spell list 6026
INSERT INTO `mob_spell_lists` VALUES (6026, 23520); -- thunder_ii
INSERT INTO `mob_spell_lists` VALUES (6026, 23521); -- shock_ii
INSERT INTO `mob_spell_lists` VALUES (6026, 28953); -- thunder_ii
INSERT INTO `mob_spell_lists` VALUES (6026, 28979); -- shock_ii

-- Spell list 6035
INSERT INTO `mob_spell_lists` VALUES (6035, 23511); -- blizzard_ii
INSERT INTO `mob_spell_lists` VALUES (6035, 23512); -- frost_ii
INSERT INTO `mob_spell_lists` VALUES (6035, 23520); -- thunder_ii
INSERT INTO `mob_spell_lists` VALUES (6035, 23521); -- shock_ii
INSERT INTO `mob_spell_lists` VALUES (6035, 23528); -- silence
INSERT INTO `mob_spell_lists` VALUES (6035, 23529); -- gravity
INSERT INTO `mob_spell_lists` VALUES (6035, 23530); -- paralyze
INSERT INTO `mob_spell_lists` VALUES (6035, 23531); -- slow
INSERT INTO `mob_spell_lists` VALUES (6035, 28630); -- slow
INSERT INTO `mob_spell_lists` VALUES (6035, 28632); -- gravity
INSERT INTO `mob_spell_lists` VALUES (6035, 28634); -- bind
INSERT INTO `mob_spell_lists` VALUES (6035, 28636); -- silence
INSERT INTO `mob_spell_lists` VALUES (6035, 28638); -- paralyze
INSERT INTO `mob_spell_lists` VALUES (6035, 28938); -- blizzard_ii
INSERT INTO `mob_spell_lists` VALUES (6035, 28953); -- thunder_ii
INSERT INTO `mob_spell_lists` VALUES (6035, 28967); -- frost_ii
INSERT INTO `mob_spell_lists` VALUES (6035, 28979); -- shock_ii

-- Spell list 6037
INSERT INTO `mob_spell_lists` VALUES (6037, 28645); -- absorb_atk
INSERT INTO `mob_spell_lists` VALUES (6037, 28651); -- absorb_acc
INSERT INTO `mob_spell_lists` VALUES (6037, 28654); -- absorb_eva
INSERT INTO `mob_spell_lists` VALUES (6037, 28663); -- siphon_tp

-- Spell lists 7022, 7023: Path companion behaviors, bound as 7000 + class job by the engine
INSERT INTO `mob_spell_lists` VALUES (7022, 27313); -- thunder
INSERT INTO `mob_spell_lists` VALUES (7022, 27308); -- blizzard
INSERT INTO `mob_spell_lists` VALUES (7022, 27310); -- fire
INSERT INTO `mob_spell_lists` VALUES (7023, 27355); -- stone
INSERT INTO `mob_spell_lists` VALUES (7023, 27353); -- aero
INSERT INTO `mob_spell_lists` VALUES (7023, 27356); -- stonera

-- Spell list 7311
INSERT INTO `mob_spell_lists` VALUES (7311, 27308); -- blizzard
INSERT INTO `mob_spell_lists` VALUES (7311, 27310); -- fire
INSERT INTO `mob_spell_lists` VALUES (7311, 27313); -- thunder

-- Spell list 96: blm0j1_guano_gnat. The spells are read from video, the Thunder II id is CALIBRATION.
INSERT INTO `mob_spell_lists` VALUES (96, 28953); -- thunder_ii
INSERT INTO `mob_spell_lists` VALUES (96, 28978); -- shock
INSERT INTO `mob_spell_lists` VALUES (96, 29027); -- shock_spikes

-- Spell list 97: mnk0j1_runagate_imp, CALIBRATION.
INSERT INTO `mob_spell_lists` VALUES (97, 28967); -- frost_ii
