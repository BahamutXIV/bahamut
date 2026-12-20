-- Trust module recruiters: one populace actor class per persona, its look, and 21 placements.
-- The look is the persona's body and face plus the default class kit at level 8, packed as
-- PackItemGraphic does (weapon<<20 | equipment<<10 | variant, with the color mixed into the variant
-- when there is no weapon id). The item_graphics rows it packs are listed below.
-- Actor class ids 1099201 to 1099207 and spawn ids 90001 to 90021 are the module's own range. The class
-- path is the shared populace template, and the module overrides its talk event for these classes.
--
-- 1099201 Aldric Ironhand: default class 3 at level 8; item_graphics rows (weapon, equipment, variant, color, off-hand weapon, off-hand equipment, off-hand variant):
--   slot  9 item 8040001 (0, 1, 5, 0, 0, 0, 0) packs to 1184
--   slot 11 item 8060001 (0, 1, 1, 0, 0, 0, 0) packs to 1056
--   slot  0 item 4030110 (76, 2, 0, 0, 0, 0, 0) packs to 79693824
--   slot  1 item 4100709 (31, 8, 0, 0, 0, 0, 0) packs to 32514048
--   slot  8 item 8011515 (0, 13, 1, 0, 0, 0, 0) packs to 13344
--   slot 10 item 8030819 (0, 13, 0, 1, 0, 0, 0) packs to 13313
--   slot 12 item 8050609 (0, 9, 0, 0, 0, 0, 0) packs to 9216
--   slot 13 item 8070807 (0, 13, 0, 0, 0, 0, 0) packs to 13312
--   slot 14 item 8081118 (0, 13, 0, 2, 0, 0, 0) packs to 13314
--   slot 15 item 8090401 (0, 7, 0, 0, 0, 0, 0) packs to 7168
-- 1099202 Brakka Stonejaw: default class 4 at level 8; item_graphics rows (weapon, equipment, variant, color, off-hand weapon, off-hand equipment, off-hand variant):
--   slot  9 item 8040014 (0, 1, 5, 0, 0, 0, 0) packs to 1184
--   slot 11 item 8060014 (0, 1, 1, 0, 0, 0, 0) packs to 1056
--   slot  0 item 4040004 (141, 1, 0, 0, 0, 0, 0) packs to 147850240
--   slot  8 item 8011515 (0, 13, 1, 0, 0, 0, 0) packs to 13344
--   slot 10 item 8030819 (0, 13, 0, 1, 0, 0, 0) packs to 13313
--   slot 12 item 8050609 (0, 9, 0, 0, 0, 0, 0) packs to 9216
--   slot 13 item 8070807 (0, 13, 0, 0, 0, 0, 0) packs to 13312
--   slot 14 item 8081118 (0, 13, 0, 2, 0, 0, 0) packs to 13314
--   slot 15 item 8090401 (0, 7, 0, 0, 0, 0, 0) packs to 7168
-- 1099203 Ysolde Thornmere: default class 23 at level 8; item_graphics rows (weapon, equipment, variant, color, off-hand weapon, off-hand equipment, off-hand variant):
--   slot  9 item 8040006 (0, 1, 5, 3, 0, 0, 0) packs to 1187
--   slot 11 item 8060006 (0, 1, 0, 0, 0, 0, 0) packs to 1024
--   slot  0 item 5030003 (316, 1, 0, 0, 0, 0, 0) packs to 331351040
--   slot  8 item 8010601 (0, 5, 0, 0, 0, 0, 0) packs to 5120
--   slot 10 item 8030501 (0, 5, 0, 0, 0, 0, 0) packs to 5120
--   slot 12 item 8050301 (0, 5, 0, 0, 0, 0, 0) packs to 5120
--   slot 13 item 8070301 (0, 5, 0, 0, 0, 0, 0) packs to 5120
--   slot 14 item 8080301 (0, 5, 0, 0, 0, 0, 0) packs to 5120
--   slot 15 item 8091401 (0, 35, 0, 0, 0, 0, 0) packs to 35840
-- 1099204 R'zhanna Qoht: default class 7 at level 8; item_graphics rows (weapon, equipment, variant, color, off-hand weapon, off-hand equipment, off-hand variant):
--   slot  9 item 8040012 (0, 1, 6, 0, 0, 0, 0) packs to 1216
--   slot 11 item 8060012 (0, 1, 2, 0, 0, 0, 0) packs to 1088
--   slot  0 item 4070006 (201, 1, 0, 0, 226, 1, 10) packs to 210764800
--   slot  8 item 8011515 (0, 13, 1, 0, 0, 0, 0) packs to 13344
--   slot 10 item 8030819 (0, 13, 0, 1, 0, 0, 0) packs to 13313
--   slot 12 item 8050609 (0, 9, 0, 0, 0, 0, 0) packs to 9216
--   slot 13 item 8070807 (0, 13, 0, 0, 0, 0, 0) packs to 13312
--   slot 14 item 8081118 (0, 13, 0, 2, 0, 0, 0) packs to 13314
--   slot 15 item 8090401 (0, 7, 0, 0, 0, 0, 0) packs to 7168
-- 1099205 Fufuzoro Nazoro: default class 22 at level 8; item_graphics rows (weapon, equipment, variant, color, off-hand weapon, off-hand equipment, off-hand variant):
--   slot  9 item 8040009 (0, 1, 5, 1, 0, 0, 0) packs to 1185
--   slot 11 item 8060009 (0, 1, 1, 0, 0, 0, 0) packs to 1056
--   slot  0 item 5020106 (296, 1, 0, 0, 0, 0, 0) packs to 310379520
--   slot  8 item 8010601 (0, 5, 0, 0, 0, 0, 0) packs to 5120
--   slot 10 item 8030501 (0, 5, 0, 0, 0, 0, 0) packs to 5120
--   slot 12 item 8050301 (0, 5, 0, 0, 0, 0, 0) packs to 5120
--   slot 13 item 8070301 (0, 5, 0, 0, 0, 0, 0) packs to 5120
--   slot 14 item 8080301 (0, 5, 0, 0, 0, 0, 0) packs to 5120
--   slot 15 item 8091401 (0, 35, 0, 0, 0, 0, 0) packs to 35840
-- 1099206 Gaspard Nightveil: default class 8 at level 8; item_graphics rows (weapon, equipment, variant, color, off-hand weapon, off-hand equipment, off-hand variant):
--   slot  9 item 8040005 (0, 1, 0, 0, 0, 0, 0) packs to 1024
--   slot 11 item 8060005 (0, 1, 1, 0, 0, 0, 0) packs to 1056
--   slot  0 item 4080005 (161, 1, 0, 0, 0, 0, 0) packs to 168821760
--   slot  8 item 8011515 (0, 13, 1, 0, 0, 0, 0) packs to 13344
--   slot 10 item 8030819 (0, 13, 0, 1, 0, 0, 0) packs to 13313
--   slot 12 item 8050609 (0, 9, 0, 0, 0, 0, 0) packs to 9216
--   slot 13 item 8070807 (0, 13, 0, 0, 0, 0, 0) packs to 13312
--   slot 14 item 8081118 (0, 13, 0, 2, 0, 0, 0) packs to 13314
--   slot 15 item 8090401 (0, 7, 0, 0, 0, 0, 0) packs to 7168
-- 1099207 Liesl Brannagh: default class 2 at level 8; item_graphics rows (weapon, equipment, variant, color, off-hand weapon, off-hand equipment, off-hand variant):
--   slot  9 item 8040002 (0, 1, 5, 2, 0, 0, 0) packs to 1186
--   slot 11 item 8060002 (0, 1, 2, 0, 0, 0, 0) packs to 1088
--   slot  0 item 4020005 (58, 1, 0, 0, 59, 1, 0) packs to 60818432
--   slot  8 item 8011515 (0, 13, 1, 0, 0, 0, 0) packs to 13344
--   slot 10 item 8030819 (0, 13, 0, 1, 0, 0, 0) packs to 13313
--   slot 12 item 8050609 (0, 9, 0, 0, 0, 0, 0) packs to 9216
--   slot 13 item 8070807 (0, 13, 0, 0, 0, 0, 0) packs to 13312
--   slot 14 item 8081118 (0, 13, 0, 2, 0, 0, 0) packs to 13314
--   slot 15 item 8090401 (0, 7, 0, 0, 0, 0, 0) packs to 7168

INSERT INTO `actor_class` (`id`, `class_path`, `display_name_id`, `property_flags`, `event_conditions`) VALUES
  (1099201, '/Chara/Npc/Populace/PopulaceStandard', 4294967295, 19, '{"talkEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"talkDefault"}],"noticeEventConditions":[{"unknown1":0,"unknown2":1,"conditionName":"noticeEvent"}]}'),
  (1099202, '/Chara/Npc/Populace/PopulaceStandard', 4294967295, 19, '{"talkEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"talkDefault"}],"noticeEventConditions":[{"unknown1":0,"unknown2":1,"conditionName":"noticeEvent"}]}'),
  (1099203, '/Chara/Npc/Populace/PopulaceStandard', 4294967295, 19, '{"talkEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"talkDefault"}],"noticeEventConditions":[{"unknown1":0,"unknown2":1,"conditionName":"noticeEvent"}]}'),
  (1099204, '/Chara/Npc/Populace/PopulaceStandard', 4294967295, 19, '{"talkEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"talkDefault"}],"noticeEventConditions":[{"unknown1":0,"unknown2":1,"conditionName":"noticeEvent"}]}'),
  (1099205, '/Chara/Npc/Populace/PopulaceStandard', 4294967295, 19, '{"talkEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"talkDefault"}],"noticeEventConditions":[{"unknown1":0,"unknown2":1,"conditionName":"noticeEvent"}]}'),
  (1099206, '/Chara/Npc/Populace/PopulaceStandard', 4294967295, 19, '{"talkEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"talkDefault"}],"noticeEventConditions":[{"unknown1":0,"unknown2":1,"conditionName":"noticeEvent"}]}'),
  (1099207, '/Chara/Npc/Populace/PopulaceStandard', 4294967295, 19, '{"talkEventConditions":[{"unknown1":4,"unknown2":0,"conditionName":"talkDefault"}],"noticeEventConditions":[{"unknown1":0,"unknown2":1,"conditionName":"noticeEvent"}]}')
ON DUPLICATE KEY UPDATE `class_path` = VALUES(`class_path`), `display_name_id` = VALUES(`display_name_id`), `property_flags` = VALUES(`property_flags`), `event_conditions` = VALUES(`event_conditions`);

INSERT INTO `actor_class_graphic` (`id`, `base`, `size`, `hair_style`, `hair_highlight_color`, `hair_variation`, `face_type`, `characteristics`, `characteristics_color`, `face_eyebrows`, `face_iris_size`, `face_eye_shape`, `face_nose`, `face_features`, `face_mouth`, `ears`, `hair_color`, `skin_color`, `eye_color`, `voice`, `sp_main_hand`, `sp_off_hand`, `throwing`, `pack`, `pouch`, `left_index`, `right_index`, `left_finger`, `right_finger`, `main_hand`, `off_hand`, `head`, `body`, `legs`, `hands`, `feet`, `waist`, `neck`, `left_ear`, `right_ear`) VALUES
  (1099201, 1, 3, 5, 0, 0, 8, 0, 0, 0, 0, 3, 1, 2, 1, 1, 7, 10, 6, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 79693824, 32514048, 13344, 13313, 9216, 13312, 13314, 7168, 0, 0, 0),
  (1099202, 7, 3, 9, 0, 0, 1, 0, 0, 5, 1, 4, 4, 3, 1, 0, 25, 7, 12, 17, 0, 0, 0, 0, 0, 0, 0, 0, 0, 147850240, 0, 13344, 13313, 9216, 13312, 13314, 7168, 0, 0, 0),
  (1099203, 4, 2, 6, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 12, 12, 10, 11, 0, 0, 0, 0, 0, 0, 0, 0, 0, 331351040, 0, 5120, 5120, 5120, 5120, 5120, 35840, 0, 0, 0),
  (1099204, 8, 2, 7, 0, 0, 4, 0, 0, 1, 1, 3, 4, 2, 3, 0, 8, 5, 8, 15, 0, 0, 0, 0, 0, 0, 0, 0, 0, 210764800, 236979210, 13344, 13313, 9216, 13312, 13314, 7168, 0, 0, 0),
  (1099205, 5, 2, 3, 0, 0, 4, 0, 0, 3, 1, 4, 1, 2, 1, 3, 75, 63, 63, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 310379520, 0, 5120, 5120, 5120, 5120, 5120, 35840, 0, 0, 0),
  (1099206, 3, 2, 4, 0, 0, 4, 0, 0, 0, 0, 4, 2, 1, 3, 0, 81, 58, 52, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 168821760, 0, 13344, 13313, 9216, 13312, 13314, 7168, 0, 0, 0),
  (1099207, 2, 2, 5, 0, 0, 3, 0, 0, 4, 0, 0, 4, 3, 1, 3, 27, 1, 12, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 60818432, 61867008, 13344, 13313, 9216, 13312, 13314, 7168, 0, 0, 0)
ON DUPLICATE KEY UPDATE `base` = VALUES(`base`), `size` = VALUES(`size`), `hair_style` = VALUES(`hair_style`), `hair_highlight_color` = VALUES(`hair_highlight_color`), `hair_variation` = VALUES(`hair_variation`), `face_type` = VALUES(`face_type`), `characteristics` = VALUES(`characteristics`), `characteristics_color` = VALUES(`characteristics_color`), `face_eyebrows` = VALUES(`face_eyebrows`), `face_iris_size` = VALUES(`face_iris_size`), `face_eye_shape` = VALUES(`face_eye_shape`), `face_nose` = VALUES(`face_nose`), `face_features` = VALUES(`face_features`), `face_mouth` = VALUES(`face_mouth`), `ears` = VALUES(`ears`), `hair_color` = VALUES(`hair_color`), `skin_color` = VALUES(`skin_color`), `eye_color` = VALUES(`eye_color`), `voice` = VALUES(`voice`), `sp_main_hand` = VALUES(`sp_main_hand`), `sp_off_hand` = VALUES(`sp_off_hand`), `throwing` = VALUES(`throwing`), `pack` = VALUES(`pack`), `pouch` = VALUES(`pouch`), `left_index` = VALUES(`left_index`), `right_index` = VALUES(`right_index`), `left_finger` = VALUES(`left_finger`), `right_finger` = VALUES(`right_finger`), `main_hand` = VALUES(`main_hand`), `off_hand` = VALUES(`off_hand`), `head` = VALUES(`head`), `body` = VALUES(`body`), `legs` = VALUES(`legs`), `hands` = VALUES(`hands`), `feet` = VALUES(`feet`), `waist` = VALUES(`waist`), `neck` = VALUES(`neck`), `left_ear` = VALUES(`left_ear`), `right_ear` = VALUES(`right_ear`);

INSERT INTO `actor_spawn_locations` (`id`, `actor_class_id`, `unique_id`, `zone_id`, `private_area_name`, `private_area_level`, `position_x`, `position_y`, `position_z`, `rotation`, `actor_state`, `animation_id`, `custom_display_name`) VALUES
  (90001, 1099201, 'trust_aldric_limsa', 133, '', 0, -430.6, 40.2, 189, -1.57, 0, 1026, 'Aldric Ironhand'),
  (90002, 1099202, 'trust_brakka_limsa', 133, '', 0, -430.6, 40.2, 190.5, -1.57, 0, 1026, 'Brakka Stonejaw'),
  (90003, 1099203, 'trust_ysolde_limsa', 133, '', 0, -430.3, 40.2, 192, -1.57, 0, 1026, 'Ysolde Thornmere'),
  (90004, 1099204, 'trust_rzhanna_limsa', 133, '', 0, -430, 40.2, 193.5, -1.57, 0, 1026, 'R''zhanna Qoht'),
  (90005, 1099205, 'trust_fufuzoro_limsa', 133, '', 0, -430.2, 40.15, 195, -1.57, 0, 1026, 'Fufuzoro Nazoro'),
  (90006, 1099206, 'trust_gaspard_limsa', 133, '', 0, -430.8, 40.05, 196.5, -1.57, 0, 1026, 'Gaspard Nightveil'),
  (90007, 1099207, 'trust_liesl_limsa', 133, '', 0, -431.4, 40, 198, -1.57, 0, 1026, 'Liesl Brannagh'),
  (90008, 1099201, 'trust_aldric_gridania', 155, '', 0, 57.4, 4, -1198.6, 1.85, 0, 1026, 'Aldric Ironhand'),
  (90009, 1099202, 'trust_brakka_gridania', 155, '', 0, 56.9, 4, -1199.6, 1.65, 0, 1026, 'Brakka Stonejaw'),
  (90010, 1099203, 'trust_ysolde_gridania', 155, '', 0, 57.4, 4, -1200.6, 1.5, 0, 1026, 'Ysolde Thornmere'),
  (90011, 1099204, 'trust_rzhanna_gridania', 155, '', 0, 58.7, 4, -1201.6, 1.3, 0, 1026, 'R''zhanna Qoht'),
  (90012, 1099205, 'trust_fufuzoro_gridania', 155, '', 0, 57.4, 4, -1207.7, 1.8, 0, 1026, 'Fufuzoro Nazoro'),
  (90013, 1099206, 'trust_gaspard_gridania', 155, '', 0, 56.9, 4, -1208.7, 1.57, 0, 1026, 'Gaspard Nightveil'),
  (90014, 1099207, 'trust_liesl_gridania', 155, '', 0, 57.6, 4, -1209.7, 1.35, 0, 1026, 'Liesl Brannagh'),
  (90015, 1099201, 'trust_aldric_uldah', 175, '', 0, -86.3, 195, 69, 2.36, 0, 1026, 'Aldric Ironhand'),
  (90016, 1099202, 'trust_brakka_uldah', 175, '', 0, -85.3, 195, 70, 2.36, 0, 1026, 'Brakka Stonejaw'),
  (90017, 1099203, 'trust_ysolde_uldah', 175, '', 0, -85, 195, 71, 2.36, 0, 1026, 'Ysolde Thornmere'),
  (90018, 1099204, 'trust_rzhanna_uldah', 175, '', 0, -84, 195, 72, 2.36, 0, 1026, 'R''zhanna Qoht'),
  (90019, 1099205, 'trust_fufuzoro_uldah', 175, '', 0, -83.2, 195, 72.9, 2.36, 0, 1026, 'Fufuzoro Nazoro'),
  (90020, 1099206, 'trust_gaspard_uldah', 175, '', 0, -80.2, 195, 75.4, 2.36, 0, 1026, 'Gaspard Nightveil'),
  (90021, 1099207, 'trust_liesl_uldah', 175, '', 0, -78.8, 195, 76.5, 2.36, 0, 1026, 'Liesl Brannagh')
ON DUPLICATE KEY UPDATE `actor_class_id` = VALUES(`actor_class_id`), `unique_id` = VALUES(`unique_id`), `zone_id` = VALUES(`zone_id`), `private_area_name` = VALUES(`private_area_name`), `private_area_level` = VALUES(`private_area_level`), `position_x` = VALUES(`position_x`), `position_y` = VALUES(`position_y`), `position_z` = VALUES(`position_z`), `rotation` = VALUES(`rotation`), `actor_state` = VALUES(`actor_state`), `animation_id` = VALUES(`animation_id`), `custom_display_name` = VALUES(`custom_display_name`);
