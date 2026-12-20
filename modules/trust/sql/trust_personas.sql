-- Trust module personas: seven adventurers stored as ordinary characters on a disabled account.
-- The trust loadout reads each persona's chara row, appearance, class levels and parameters by account
-- username and character name and never writes them. The account cannot log in (status 0, no password
-- hash) and its characters are not listed by the lobby.
-- Rows are inserted once per server and refreshed from this file on every apply. No explicit character
-- ids are used. A server where a player already holds a persona name skips that persona.
-- An existing account named trust_personas is adopted only when it carries the markers below (status 0,
-- password hash '!'). Otherwise every statement here leaves its characters untouched.
-- Persona ids: 1 Aldric Ironhand, 2 Brakka Stonejaw, 3 Ysolde Thornmere, 4 R'zhanna Qoht,
-- 5 Fufuzoro Nazoro, 6 Gaspard Nightveil, 7 Liesl Brannagh.

INSERT INTO `accounts` (`username`, `password_hash`, `status`)
SELECT 'trust_personas', '!', 0 FROM DUAL
WHERE NOT EXISTS (SELECT 1 FROM `accounts` WHERE `username` = 'trust_personas');

-- One chara row per persona on every server.
INSERT INTO `chara` (`account_id`, `server_id`, `state`, `slot`, `name`, `tribe`, `guardian`, `birth_day`, `birth_month`, `initial_town`, `homepoint`, `current_zone_id`, `position_x`, `position_y`, `position_z`, `rotation`)
SELECT a.`id`, s.`id`, 2, p.`slot`, p.`name`, p.`tribe`, p.`guardian`, p.`birth_day`, p.`birth_month`, p.`initial_town`, p.`homepoint`, p.`current_zone_id`, p.`position_x`, p.`position_y`, p.`position_z`, p.`rotation`
FROM `accounts` a
JOIN `servers` s
JOIN (
    SELECT 0 AS `slot`, 'Aldric Ironhand' AS `name`, 1 AS `tribe`, 5 AS `guardian`, 9 AS `birth_day`, 2 AS `birth_month`, 1 AS `initial_town`, 1280001 AS `homepoint`, 133 AS `current_zone_id`, -428 AS `position_x`, 40.2 AS `position_y`, 186 AS `position_z`, 0 AS `rotation`
    UNION ALL SELECT 1, 'Brakka Stonejaw', 14, 9, 21, 6, 1, 1280001, 133, -428, 40.2, 186, 0
    UNION ALL SELECT 2, 'Ysolde Thornmere', 5, 7, 14, 4, 2, 1280061, 155, 56, 4, -1196, 0
    UNION ALL SELECT 3, 'R''zhanna Qoht', 12, 2, 3, 7, 2, 1280061, 155, 56, 4, -1196, 0
    UNION ALL SELECT 4, 'Fufuzoro Nazoro', 10, 11, 27, 12, 3, 1280031, 175, -75, 195, 80, 0
    UNION ALL SELECT 5, 'Gaspard Nightveil', 6, 8, 9, 10, 2, 1280061, 155, 56, 4, -1196, 0
    UNION ALL SELECT 6, 'Liesl Brannagh', 2, 4, 18, 5, 3, 1280031, 175, -75, 195, 80, 0
  ) p
WHERE a.`username` = 'trust_personas' AND a.`status` = 0 AND a.`password_hash` = '!'
  AND NOT EXISTS (SELECT 1 FROM `chara` x WHERE x.`server_id` = s.`id` AND x.`name` = p.`name`);

UPDATE `chara` c
JOIN `accounts` a ON a.`id` = c.`account_id` AND a.`username` = 'trust_personas' AND a.`status` = 0 AND a.`password_hash` = '!'
JOIN (
    SELECT 0 AS `slot`, 'Aldric Ironhand' AS `name`, 1 AS `tribe`, 5 AS `guardian`, 9 AS `birth_day`, 2 AS `birth_month`, 1 AS `initial_town`, 1280001 AS `homepoint`, 133 AS `current_zone_id`, -428 AS `position_x`, 40.2 AS `position_y`, 186 AS `position_z`, 0 AS `rotation`
    UNION ALL SELECT 1, 'Brakka Stonejaw', 14, 9, 21, 6, 1, 1280001, 133, -428, 40.2, 186, 0
    UNION ALL SELECT 2, 'Ysolde Thornmere', 5, 7, 14, 4, 2, 1280061, 155, 56, 4, -1196, 0
    UNION ALL SELECT 3, 'R''zhanna Qoht', 12, 2, 3, 7, 2, 1280061, 155, 56, 4, -1196, 0
    UNION ALL SELECT 4, 'Fufuzoro Nazoro', 10, 11, 27, 12, 3, 1280031, 175, -75, 195, 80, 0
    UNION ALL SELECT 5, 'Gaspard Nightveil', 6, 8, 9, 10, 2, 1280061, 155, 56, 4, -1196, 0
    UNION ALL SELECT 6, 'Liesl Brannagh', 2, 4, 18, 5, 3, 1280031, 175, -75, 195, 80, 0
  ) p ON p.`name` = c.`name`
SET c.`state` = 2, c.`slot` = p.`slot`, c.`tribe` = p.`tribe`, c.`guardian` = p.`guardian`, c.`birth_day` = p.`birth_day`, c.`birth_month` = p.`birth_month`, c.`initial_town` = p.`initial_town`, c.`homepoint` = p.`homepoint`, c.`current_zone_id` = p.`current_zone_id`, c.`position_x` = p.`position_x`, c.`position_y` = p.`position_y`, c.`position_z` = p.`position_z`, c.`rotation` = p.`rotation`;

-- Body and face only; equipment is applied by the loadout.
INSERT INTO `chara_appearance` (`character_id`, `base_id`, `size`, `voice`, `skin_color`, `hair_style`, `hair_color`, `hair_highlight_color`, `hair_variation`, `eye_color`, `face_type`, `face_eyebrows`, `face_eye_shape`, `face_iris_size`, `face_nose`, `face_mouth`, `face_features`, `ears`, `characteristics`, `characteristics_color`, `main_hand`, `off_hand`, `head`, `body`, `hands`, `legs`, `feet`, `waist`, `neck`, `left_index`, `right_index`, `left_finger`, `right_finger`, `left_ear`, `right_ear`)
SELECT c.`id`, p.`base_id`, p.`size`, p.`voice`, p.`skin_color`, p.`hair_style`, p.`hair_color`, p.`hair_highlight_color`, p.`hair_variation`, p.`eye_color`, p.`face_type`, p.`face_eyebrows`, p.`face_eye_shape`, p.`face_iris_size`, p.`face_nose`, p.`face_mouth`, p.`face_features`, p.`ears`, p.`characteristics`, p.`characteristics_color`, p.`main_hand`, p.`off_hand`, p.`head`, p.`body`, p.`hands`, p.`legs`, p.`feet`, p.`waist`, p.`neck`, p.`left_index`, p.`right_index`, p.`left_finger`, p.`right_finger`, p.`left_ear`, p.`right_ear`
FROM `chara` c
JOIN `accounts` a ON a.`id` = c.`account_id` AND a.`username` = 'trust_personas' AND a.`status` = 0 AND a.`password_hash` = '!'
JOIN (
    SELECT 'Aldric Ironhand' AS `name`, 4294967295 AS `base_id`, 3 AS `size`, 1 AS `voice`, 10 AS `skin_color`, 5 AS `hair_style`, 7 AS `hair_color`, 0 AS `hair_highlight_color`, 0 AS `hair_variation`, 6 AS `eye_color`, 8 AS `face_type`, 0 AS `face_eyebrows`, 3 AS `face_eye_shape`, 0 AS `face_iris_size`, 1 AS `face_nose`, 1 AS `face_mouth`, 2 AS `face_features`, 1 AS `ears`, 0 AS `characteristics`, 0 AS `characteristics_color`, 0 AS `main_hand`, 0 AS `off_hand`, 0 AS `head`, 0 AS `body`, 0 AS `hands`, 0 AS `legs`, 0 AS `feet`, 0 AS `waist`, 0 AS `neck`, 0 AS `left_index`, 0 AS `right_index`, 0 AS `left_finger`, 0 AS `right_finger`, 0 AS `left_ear`, 0 AS `right_ear`
    UNION ALL SELECT 'Brakka Stonejaw', 4294967295, 3, 17, 7, 9, 25, 0, 0, 12, 1, 5, 4, 1, 4, 1, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    UNION ALL SELECT 'Ysolde Thornmere', 4294967295, 2, 11, 12, 6, 12, 0, 0, 10, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    UNION ALL SELECT 'R''zhanna Qoht', 4294967295, 2, 15, 5, 7, 8, 0, 0, 8, 4, 1, 3, 1, 4, 3, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    UNION ALL SELECT 'Fufuzoro Nazoro', 4294967295, 2, 6, 63, 3, 75, 0, 0, 63, 4, 3, 4, 1, 1, 1, 2, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    UNION ALL SELECT 'Gaspard Nightveil', 4294967295, 2, 10, 58, 4, 81, 0, 0, 52, 4, 0, 4, 0, 2, 3, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
    UNION ALL SELECT 'Liesl Brannagh', 4294967295, 2, 3, 1, 5, 27, 0, 0, 12, 3, 4, 0, 0, 4, 1, 3, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
  ) p ON p.`name` = c.`name`
ON DUPLICATE KEY UPDATE `base_id` = VALUES(`base_id`), `size` = VALUES(`size`), `voice` = VALUES(`voice`), `skin_color` = VALUES(`skin_color`), `hair_style` = VALUES(`hair_style`), `hair_color` = VALUES(`hair_color`), `hair_highlight_color` = VALUES(`hair_highlight_color`), `hair_variation` = VALUES(`hair_variation`), `eye_color` = VALUES(`eye_color`), `face_type` = VALUES(`face_type`), `face_eyebrows` = VALUES(`face_eyebrows`), `face_eye_shape` = VALUES(`face_eye_shape`), `face_iris_size` = VALUES(`face_iris_size`), `face_nose` = VALUES(`face_nose`), `face_mouth` = VALUES(`face_mouth`), `face_features` = VALUES(`face_features`), `ears` = VALUES(`ears`), `characteristics` = VALUES(`characteristics`), `characteristics_color` = VALUES(`characteristics_color`), `main_hand` = VALUES(`main_hand`), `off_hand` = VALUES(`off_hand`), `head` = VALUES(`head`), `body` = VALUES(`body`), `hands` = VALUES(`hands`), `legs` = VALUES(`legs`), `feet` = VALUES(`feet`), `waist` = VALUES(`waist`), `neck` = VALUES(`neck`), `left_index` = VALUES(`left_index`), `right_index` = VALUES(`right_index`), `left_finger` = VALUES(`left_finger`), `right_finger` = VALUES(`right_finger`), `left_ear` = VALUES(`left_ear`), `right_ear` = VALUES(`right_ear`);

-- Level 1 in the default class.
INSERT INTO `chara_class_levels` (`character_id`, `pug`, `gla`, `mrd`, `arc`, `lnc`, `thm`, `cnj`)
SELECT c.`id`, p.`pug`, p.`gla`, p.`mrd`, p.`arc`, p.`lnc`, p.`thm`, p.`cnj`
FROM `chara` c
JOIN `accounts` a ON a.`id` = c.`account_id` AND a.`username` = 'trust_personas' AND a.`status` = 0 AND a.`password_hash` = '!'
JOIN (
    SELECT 'Aldric Ironhand' AS `name`, 0 AS `pug`, 1 AS `gla`, 0 AS `mrd`, 0 AS `arc`, 0 AS `lnc`, 0 AS `thm`, 0 AS `cnj`
    UNION ALL SELECT 'Brakka Stonejaw', 0, 0, 1, 0, 0, 0, 0
    UNION ALL SELECT 'Ysolde Thornmere', 0, 0, 0, 0, 0, 0, 1
    UNION ALL SELECT 'R''zhanna Qoht', 0, 0, 0, 1, 0, 0, 0
    UNION ALL SELECT 'Fufuzoro Nazoro', 0, 0, 0, 0, 0, 1, 0
    UNION ALL SELECT 'Gaspard Nightveil', 0, 0, 0, 0, 1, 0, 0
    UNION ALL SELECT 'Liesl Brannagh', 1, 0, 0, 0, 0, 0, 0
  ) p ON p.`name` = c.`name`
ON DUPLICATE KEY UPDATE `pug` = VALUES(`pug`), `gla` = VALUES(`gla`), `mrd` = VALUES(`mrd`), `arc` = VALUES(`arc`), `lnc` = VALUES(`lnc`), `thm` = VALUES(`thm`), `cnj` = VALUES(`cnj`);

INSERT INTO `chara_class_exp` (`character_id`)
SELECT c.`id`
FROM `chara` c
JOIN `accounts` a ON a.`id` = c.`account_id` AND a.`username` = 'trust_personas' AND a.`status` = 0 AND a.`password_hash` = '!'
JOIN (
    SELECT 'Aldric Ironhand' AS `name`
    UNION ALL SELECT 'Brakka Stonejaw'
    UNION ALL SELECT 'Ysolde Thornmere'
    UNION ALL SELECT 'R''zhanna Qoht'
    UNION ALL SELECT 'Fufuzoro Nazoro'
    UNION ALL SELECT 'Gaspard Nightveil'
    UNION ALL SELECT 'Liesl Brannagh'
  ) p ON p.`name` = c.`name`
ON DUPLICATE KEY UPDATE `character_id` = VALUES(`character_id`);

INSERT INTO `chara_parametersave` (`character_id`, `hp`, `mp`, `main_skill`)
SELECT c.`id`, p.`hp`, p.`mp`, p.`main_skill`
FROM `chara` c
JOIN `accounts` a ON a.`id` = c.`account_id` AND a.`username` = 'trust_personas' AND a.`status` = 0 AND a.`password_hash` = '!'
JOIN (
    SELECT 'Aldric Ironhand' AS `name`, 100 AS `hp`, 100 AS `mp`, 3 AS `main_skill`
    UNION ALL SELECT 'Brakka Stonejaw', 100, 100, 4
    UNION ALL SELECT 'Ysolde Thornmere', 100, 100, 23
    UNION ALL SELECT 'R''zhanna Qoht', 100, 100, 7
    UNION ALL SELECT 'Fufuzoro Nazoro', 100, 100, 22
    UNION ALL SELECT 'Gaspard Nightveil', 100, 100, 8
    UNION ALL SELECT 'Liesl Brannagh', 100, 100, 2
  ) p ON p.`name` = c.`name`
ON DUPLICATE KEY UPDATE `hp` = VALUES(`hp`), `mp` = VALUES(`mp`), `main_skill` = VALUES(`main_skill`);
