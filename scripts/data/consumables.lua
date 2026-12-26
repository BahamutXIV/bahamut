-----------------------------------
-- Consumable Catalog
-- GENERATED from data/consumable_effects.yaml by
-- tools/codegen/build_consumable_lua_table.py. Do not edit.
-----------------------------------

bahamut = bahamut or {}

--- seconds the Medicated marker lasts.
bahamut.medicatedMarkerSeconds = 60

--- family: 'food' or 'medicine'. use: a medicine's native use family.
--- durations and recasts are seconds.
bahamut.consumableCatalog =
{
    [3010001] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK', percent = 11, cap = 22 },
        { kind = 'mod', modifier = 'PIETY', percent = 5, cap = 4 },
    } },
    [3010002] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK', percent = 9, cap = 30 },
        { kind = 'mod', modifier = 'STRENGTH', percent = 4, cap = 5 },
    } },
    [3010003] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'HP', percent = 15, cap = 30 },
    } },
    [3010004] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'HP', percent = 13, cap = 45 },
        { kind = 'mod', modifier = 'VITALITY', flat = 2 },
    } },
    [3010005] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'CRAFTSMANSHIP', percent = 18, cap = 8 },
        { kind = 'mod', modifier = 'PERCEPTION', percent = 18, cap = 8 },
    } },
    [3010006] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK', percent = 13, cap = 15 },
        { kind = 'mod', modifier = 'STRENGTH', percent = 7, cap = 3 },
    } },
    [3010007] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK', percent = 11, cap = 24 },
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 5, cap = 4 },
    } },
    [3010008] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK', percent = 7, cap = 51 },
        { kind = 'mod', modifier = 'PIETY', percent = 3, cap = 7 },
    } },
    [3010009] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK', percent = 11, cap = 22 },
        { kind = 'mod', modifier = 'DEXTERITY', percent = 5, cap = 4 },
    } },
    [3010010] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK', percent = 9, cap = 32 },
        { kind = 'mod', modifier = 'CRITICAL_HIT_ATTACK_POWER', flat = 10 },
    } },
    [3010011] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK', percent = 8, cap = 41 },
        { kind = 'mod', modifier = 'STRENGTH', percent = 3, cap = 6 },
    } },
    [3010012] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'HP', percent = 6, cap = 180 },
    } },
    [3010013] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK', percent = 9, cap = 33 },
    } },
    [3010014] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK', percent = 11, cap = 24 },
        { kind = 'mod', modifier = 'STRENGTH', percent = 5, cap = 4 },
    } },
    [3010015] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'CRAFTSMANSHIP', percent = 16, cap = 10 },
        { kind = 'mod', modifier = 'PERCEPTION', percent = 16, cap = 10 },
    } },
    [3010016] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'HP', percent = 10, cap = 70 },
    } },
    [3010017] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK', percent = 7, cap = 51 },
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 3, cap = 7 },
    } },
    [3010018] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'CRAFTSMANSHIP', percent = 14, cap = 12 },
        { kind = 'mod', modifier = 'PERCEPTION', percent = 14, cap = 12 },
    } },
    [3010019] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'CRAFTSMANSHIP', percent = 12, cap = 15 },
        { kind = 'mod', modifier = 'PERCEPTION', percent = 11, cap = 15 },
    } },
    [3010020] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'HP', percent = 5, cap = 220 },
    } },
    [3010021] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'HP', percent = 7, cap = 130 },
    } },
    [3010022] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'HP', percent = 8, cap = 90 },
    } },
    [3010023] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'HP', percent = 5, cap = 230 },
        { kind = 'mod', modifier = 'VITALITY', flat = 10 },
    } },
    [3010101] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ACCURACY', percent = 13, cap = 7 },
        { kind = 'mod', modifier = 'CONTROL', percent = 10, cap = 3 },
        { kind = 'mod', modifier = 'VITALITY', percent = 7, cap = 3 },
    } },
    [3010102] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ACCURACY', percent = 13, cap = 7 },
        { kind = 'mod', modifier = 'CONTROL', percent = 10, cap = 3 },
        { kind = 'mod', modifier = 'MIND', percent = 7, cap = 3 },
    } },
    [3010103] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ACCURACY', percent = 13, cap = 7 },
        { kind = 'mod', modifier = 'CONTROL', percent = 10, cap = 3 },
        { kind = 'mod', modifier = 'PIETY', percent = 7, cap = 3 },
    } },
    [3010104] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ACCURACY', percent = 11, cap = 11 },
        { kind = 'mod', modifier = 'CONTROL', percent = 10, cap = 5 },
        { kind = 'mod', modifier = 'DEXTERITY', percent = 5, cap = 4 },
    } },
    [3010105] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ACCURACY', percent = 13, cap = 7 },
        { kind = 'mod', modifier = 'CONTROL', percent = 10, cap = 3 },
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 7, cap = 3 },
    } },
    [3010106] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ACCURACY', percent = 11, cap = 11 },
        { kind = 'mod', modifier = 'CONTROL', percent = 10, cap = 5 },
        { kind = 'mod', modifier = 'PIETY', percent = 5, cap = 4 },
    } },
    [3010107] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ACCURACY', percent = 8, cap = 24 },
        { kind = 'mod', modifier = 'CONTROL', percent = 9, cap = 9 },
        { kind = 'mod', modifier = 'STRENGTH', percent = 3, cap = 6 },
    } },
    [3010108] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ACCURACY', percent = 11, cap = 12 },
        { kind = 'mod', modifier = 'CONTROL', percent = 10, cap = 5 },
        { kind = 'mod', modifier = 'STRENGTH', percent = 5, cap = 4 },
    } },
    [3010109] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ACCURACY', percent = 7, cap = 34 },
        { kind = 'mod', modifier = 'CONTROL', percent = 8, cap = 11 },
        { kind = 'mod', modifier = 'DEXTERITY', percent = 3, cap = 7 },
    } },
    [3010110] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ACCURACY', percent = 7, cap = 34 },
        { kind = 'mod', modifier = 'CONTROL', percent = 8, cap = 11 },
        { kind = 'mod', modifier = 'PIETY', percent = 3, cap = 7 },
    } },
    [3010111] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ACCURACY', percent = 7, cap = 34 },
        { kind = 'mod', modifier = 'CONTROL', percent = 8, cap = 11 },
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 3, cap = 7 },
    } },
    [3010112] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ACCURACY', percent = 13, cap = 8 },
        { kind = 'mod', modifier = 'CONTROL', percent = 10, cap = 3 },
        { kind = 'mod', modifier = 'STRENGTH', percent = 7, cap = 3 },
    } },
    [3010113] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ACCURACY', percent = 9, cap = 15 },
        { kind = 'mod', modifier = 'CONTROL', percent = 9, cap = 7 },
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 4, cap = 5 },
    } },
    [3010114] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ACCURACY', percent = 13, cap = 7 },
        { kind = 'mod', modifier = 'CONTROL', percent = 10, cap = 3 },
        { kind = 'mod', modifier = 'DEXTERITY', percent = 7, cap = 3 },
    } },
    [3010115] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ACCURACY', percent = 9, cap = 17 },
        { kind = 'mod', modifier = 'CONTROL', percent = 9, cap = 7 },
        { kind = 'mod', modifier = 'CRITICAL_HIT_RATING', flat = 10 },
    } },
    [3010118] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ACCURACY', percent = 8, cap = 23 },
        { kind = 'mod', modifier = 'CONTROL', percent = 9, cap = 9 },
        { kind = 'mod', modifier = 'HP', flat = 10 },
    } },
    [3010201] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'DEFENSE', percent = 13, cap = 15 },
        { kind = 'mod', modifier = 'VITALITY', percent = 7, cap = 3 },
    } },
    [3010202] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MAGIC_EVASION', percent = 12, cap = 10 },
        { kind = 'mod', modifier = 'OUTPUT', percent = 20, cap = 5 },
        { kind = 'mod', modifier = 'PIETY', percent = 7, cap = 3 },
    } },
    [3010203] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'DEFENSE', percent = 11, cap = 22 },
        { kind = 'mod', modifier = 'DEXTERITY', percent = 5, cap = 4 },
    } },
    [3010204] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'DEFENSE', percent = 7, cap = 51 },
        { kind = 'mod', modifier = 'VITALITY', percent = 3, cap = 7 },
    } },
    [3010205] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'DEFENSE', percent = 8, cap = 41 },
        { kind = 'mod', modifier = 'VITALITY', percent = 3, cap = 6 },
    } },
    [3010206] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'DEFENSE', percent = 9, cap = 30 },
        { kind = 'mod', modifier = 'VITALITY', percent = 4, cap = 5 },
    } },
    [3010207] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'DEFENSE', percent = 9, cap = 32 },
        { kind = 'mod', modifier = 'DEXTERITY', percent = 4, cap = 5 },
    } },
    [3010208] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'DEFENSE', percent = 8, cap = 41 },
        { kind = 'mod', modifier = 'DEXTERITY', percent = 3, cap = 6 },
    } },
    [3010209] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'DEFENSE', percent = 11, cap = 22 },
        { kind = 'mod', modifier = 'VITALITY', percent = 5, cap = 4 },
    } },
    [3010210] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MAGIC_EVASION', percent = 10, cap = 15 },
        { kind = 'mod', modifier = 'OUTPUT', percent = 18, cap = 7 },
        { kind = 'mod', modifier = 'PIETY', percent = 5, cap = 4 },
    } },
    [3010211] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'DEFENSE', percent = 7, cap = 53 },
        { kind = 'mod', modifier = 'DEXTERITY', percent = 3, cap = 7 },
    } },
    [3010301] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'EVASION', percent = 8, cap = 20 },
        { kind = 'mod', modifier = 'GATHERING', percent = 16, cap = 10 },
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 4, cap = 5 },
    } },
    [3010302] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'EVASION', percent = 12, cap = 10 },
        { kind = 'mod', modifier = 'GATHERING', percent = 20, cap = 5 },
        { kind = 'mod', modifier = 'VITALITY', percent = 7, cap = 3 },
    } },
    [3010303] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'EVASION', percent = 6, cap = 31 },
        { kind = 'mod', modifier = 'GATHERING', percent = 12, cap = 15 },
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 3, cap = 7 },
    } },
    [3010304] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 7, cap = 24 },
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 3, cap = 6 },
    } },
    [3010305] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'EVASION', percent = 10, cap = 17 },
        { kind = 'mod', modifier = 'GATHERING', percent = 18, cap = 7 },
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 5, cap = 4 },
    } },
    [3010306] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'EVASION', percent = 7, cap = 25 },
        { kind = 'mod', modifier = 'GATHERING', percent = 14, cap = 13 },
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 3, cap = 6 },
    } },
    [3010307] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MAGIC_EVASION', percent = 6, cap = 31 },
        { kind = 'mod', modifier = 'OUTPUT', percent = 12, cap = 15 },
        { kind = 'mod', modifier = 'MIND', percent = 3, cap = 7 },
    } },
    [3010308] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'EVASION', percent = 6, cap = 33 },
        { kind = 'mod', modifier = 'GATHERING', percent = 12, cap = 16 },
        { kind = 'mod', modifier = 'VITALITY', percent = 3, cap = 7 },
    } },
    [3010309] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'EVASION', percent = 10, cap = 15 },
        { kind = 'mod', modifier = 'GATHERING', percent = 18, cap = 7 },
        { kind = 'mod', modifier = 'VITALITY', percent = 5, cap = 4 },
    } },
    [3010310] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'EVASION', percent = 8, cap = 22 },
        { kind = 'mod', modifier = 'GATHERING', percent = 16, cap = 11 },
        { kind = 'mod', modifier = 'VITALITY', percent = 4, cap = 5 },
    } },
    [3010311] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'EVASION', percent = 7, cap = 28 },
        { kind = 'mod', modifier = 'GATHERING', percent = 14, cap = 12 },
        { kind = 'mod', modifier = 'VITALITY', percent = 3, cap = 6 },
    } },
    [3010312] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MAGIC_ACCURACY', percent = 9, cap = 16 },
        { kind = 'mod', modifier = 'MIND', percent = 4, cap = 5 },
    } },
    [3010313] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MAGIC_ACCURACY', percent = 7, cap = 32 },
        { kind = 'mod', modifier = 'MIND', percent = 3, cap = 7 },
    } },
    [3010314] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MAGIC_ACCURACY', percent = 8, cap = 23 },
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 3, cap = 6 },
    } },
    [3010315] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MAGIC_ACCURACY', percent = 11, cap = 11 },
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 5, cap = 4 },
    } },
    [3010316] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MAGIC_ACCURACY', percent = 13, cap = 7 },
        { kind = 'mod', modifier = 'MIND', percent = 7, cap = 3 },
    } },
    [3010317] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MAGIC_ACCURACY', percent = 7, cap = 34 },
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 3, cap = 7 },
    } },
    [3010401] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 10, cap = 10 },
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 5, cap = 4 },
    } },
    [3010402] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 8, cap = 17 },
        { kind = 'mod', modifier = 'MIND', percent = 4, cap = 5 },
    } },
    [3010403] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 8, cap = 15 },
        { kind = 'mod', modifier = 'MAGIC_CRITICAL_HIT_POTENCY', flat = 5 },
    } },
    [3010404] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 12, cap = 6 },
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 7, cap = 3 },
    } },
    [3010405] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 8, cap = 17 },
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 4, cap = 5 },
    } },
    [3010406] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 6, cap = 33 },
        { kind = 'mod', modifier = 'MIND', percent = 3, cap = 7 },
    } },
    [3010407] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 6, cap = 34 },
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 3, cap = 7 },
    } },
    [3010408] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 12, cap = 7 },
    } },
    [3010409] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 7, cap = 24 },
    } },
    [3010410] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 10, cap = 10 },
    } },
    [3010411] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 12, cap = 7 },
    } },
    [3010412] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 10, cap = 9 },
        { kind = 'mod', modifier = 'MIND', percent = 5, cap = 4 },
    } },
    [3010413] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 10, cap = 9 },
        { kind = 'mod', modifier = 'MAGIC_CRITICAL_HIT_POTENCY', flat = 5 },
    } },
    [3010414] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 10, cap = 10 },
    } },
    [3010415] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 10, cap = 10 },
    } },
    [3010416] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 10, cap = 10 },
    } },
    [3010417] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 12, cap = 7 },
    } },
    [3010418] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 10, cap = 10 },
    } },
    [3010419] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'DEFENSE', percent = 13, cap = 20 },
    } },
    [3010420] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'DEFENSE', percent = 13, cap = 20 },
    } },
    [3010421] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'DEFENSE', percent = 13, cap = 20 },
    } },
    [3010501] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MAGIC_EVASION', percent = 8, cap = 20 },
        { kind = 'mod', modifier = 'OUTPUT', percent = 16, cap = 10 },
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 4, cap = 5 },
    } },
    [3010502] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MAGIC_EVASION', percent = 8, cap = 20 },
        { kind = 'mod', modifier = 'OUTPUT', percent = 16, cap = 10 },
        { kind = 'mod', modifier = 'PIETY', percent = 4, cap = 5 },
    } },
    [3010503] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MAGIC_EVASION', percent = 6, cap = 32 },
        { kind = 'mod', modifier = 'OUTPUT', percent = 12, cap = 15 },
        { kind = 'mod', modifier = 'HP', flat = 15 },
    } },
    [3010504] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MAGIC_EVASION', percent = 7, cap = 25 },
        { kind = 'mod', modifier = 'OUTPUT', percent = 14, cap = 12 },
        { kind = 'mod', modifier = 'PIETY', percent = 3, cap = 6 },
    } },
    [3010505] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MAGIC_EVASION', percent = 7, cap = 25 },
        { kind = 'mod', modifier = 'OUTPUT', percent = 14, cap = 12 },
        { kind = 'mod', modifier = 'HP', flat = 15 },
    } },
    [3010506] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MAGIC_EVASION', percent = 12, cap = 10 },
        { kind = 'mod', modifier = 'OUTPUT', percent = 20, cap = 5 },
        { kind = 'mod', modifier = 'MIND', percent = 7, cap = 3 },
    } },
    [3010507] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MAGIC_EVASION', percent = 6, cap = 31 },
        { kind = 'mod', modifier = 'OUTPUT', percent = 12, cap = 15 },
        { kind = 'mod', modifier = 'PIETY', percent = 3, cap = 7 },
    } },
    [3010508] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MAGIC_EVASION', percent = 6, cap = 31 },
        { kind = 'mod', modifier = 'OUTPUT', percent = 12, cap = 15 },
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 3, cap = 7 },
    } },
    [3010509] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MAGIC_EVASION', percent = 12, cap = 11 },
        { kind = 'mod', modifier = 'OUTPUT', percent = 20, cap = 5 },
    } },
    [3010510] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MAGIC_EVASION', percent = 8, cap = 22 },
        { kind = 'mod', modifier = 'OUTPUT', percent = 16, cap = 10 },
        { kind = 'mod', modifier = 'MIND', percent = 4, cap = 5 },
    } },
    [3010603] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'CRAFTSMANSHIP', percent = 20, cap = 5 },
        { kind = 'mod', modifier = 'PERCEPTION', percent = 20, cap = 5 },
    } },
    [3010604] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'CRAFTSMANSHIP', percent = 18, cap = 7 },
        { kind = 'mod', modifier = 'PERCEPTION', percent = 18, cap = 7 },
    } },
    [3010605] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MP', percent = 15, cap = 30 },
        { kind = 'mod', modifier = 'MAGIC_CRAFTSMANSHIP', percent = 20, cap = 5 },
    } },
    [3010606] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MP', percent = 5, cap = 190 },
        { kind = 'mod', modifier = 'MAGIC_CRAFTSMANSHIP', percent = 12, cap = 15 },
    } },
    [3010607] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MP', percent = 7, cap = 120 },
        { kind = 'mod', modifier = 'MAGIC_CRAFTSMANSHIP', percent = 14, cap = 12 },
    } },
    [3010608] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MP', percent = 6, cap = 160 },
        { kind = 'mod', modifier = 'MAGIC_CRAFTSMANSHIP', percent = 12, cap = 16 },
        { kind = 'mod', modifier = 'PIETY', flat = 3 },
    } },
    [3010609] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
    } },
    [3010610] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MP', percent = 8, cap = 80 },
        { kind = 'mod', modifier = 'MAGIC_CRAFTSMANSHIP', percent = 16, cap = 10 },
    } },
    [3010611] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'MP', percent = 10, cap = 50 },
        { kind = 'mod', modifier = 'MAGIC_CRAFTSMANSHIP', percent = 18, cap = 7 },
    } },
    [3010612] = { family = 'food', recast = 5, duration = 1800, effects =
    {
        { kind = 'status', status = 223999, duration = 1800 },
        { kind = 'exp', percent = 3 },
        { kind = 'mod', modifier = 'CRAFTSMANSHIP', percent = 11, cap = 15 },
        { kind = 'mod', modifier = 'PERCEPTION', percent = 12, cap = 15 },
    } },
    [3020001] = { family = 'medicine', use = 'resource', recast = 70, duration = 0, effects =
    {
        { kind = 'recover', resource = 'HP', percent = 40, cap = 100 },
    } },
    [3020002] = { family = 'medicine', use = 'resource', recast = 80, duration = 0, effects =
    {
        { kind = 'recover', resource = 'HP', percent = 30, cap = 300 },
    } },
    [3020003] = { family = 'medicine', use = 'resource', recast = 90, duration = 0, effects =
    {
        { kind = 'recover', resource = 'HP', percent = 20, cap = 600 },
    } },
    [3020006] = { family = 'medicine', use = 'resource', recast = 45, duration = 0, effects =
    {
        { kind = 'recover', resource = 'HP', percent = 40, cap = 50 },
    } },
    [3020007] = { family = 'medicine', use = 'resource', recast = 45, duration = 0, effects =
    {
        { kind = 'recover', resource = 'HP', percent = 40, cap = 50 },
    } },
    [3020008] = { family = 'medicine', use = 'resource', recast = 45, duration = 0, effects =
    {
        { kind = 'recover', resource = 'HP', percent = 40, cap = 50 },
    } },
    [3020009] = { family = 'medicine', use = 'resource', recast = 45, duration = 0, effects =
    {
        { kind = 'recover', resource = 'HP', percent = 40, cap = 50 },
    } },
    [3020010] = { family = 'medicine', use = 'resource', recast = 45, duration = 0, effects =
    {
        { kind = 'recover', resource = 'HP', percent = 40, cap = 50 },
    } },
    [3020011] = { family = 'medicine', use = 'resource', recast = 45, duration = 0, effects =
    {
        { kind = 'recover', resource = 'HP', percent = 40, cap = 50 },
    } },
    [3020101] = { family = 'medicine', use = 'resource', recast = 240, duration = 0, effects =
    {
        { kind = 'recover', resource = 'MP', percent = 40, cap = 100 },
    } },
    [3020102] = { family = 'medicine', use = 'resource', recast = 270, duration = 0, effects =
    {
        { kind = 'recover', resource = 'MP', percent = 30, cap = 300 },
    } },
    [3020103] = { family = 'medicine', use = 'resource', recast = 300, duration = 0, effects =
    {
        { kind = 'recover', resource = 'MP', percent = 20, cap = 600 },
    } },
    [3020105] = { family = 'medicine', use = 'resource', recast = 300, duration = 0, effects =
    {
        { kind = 'recover', resource = 'MP', percent = 30, cap = 50 },
    } },
    [3020106] = { family = 'medicine', use = 'resource', recast = 300, duration = 0, effects =
    {
        { kind = 'recover', resource = 'MP', percent = 30, cap = 50 },
    } },
    [3020107] = { family = 'medicine', use = 'resource', recast = 300, duration = 0, effects =
    {
        { kind = 'recover', resource = 'MP', percent = 30, cap = 50 },
    } },
    [3020108] = { family = 'medicine', use = 'resource', recast = 300, duration = 0, effects =
    {
        { kind = 'recover', resource = 'MP', percent = 30, cap = 50 },
    } },
    [3020109] = { family = 'medicine', use = 'resource', recast = 300, duration = 0, effects =
    {
        { kind = 'recover', resource = 'MP', percent = 30, cap = 50 },
    } },
    [3020110] = { family = 'medicine', use = 'resource', recast = 300, duration = 0, effects =
    {
        { kind = 'recover', resource = 'MP', percent = 30, cap = 50 },
    } },
    [3020201] = { family = 'medicine', use = 'resource', recast = 450, duration = 0, effects =
    {
        { kind = 'recover', resource = 'HP', percent = 50, cap = 2000 },
        { kind = 'recover', resource = 'MP', percent = 30, cap = 1050 },
    } },
    [3020202] = { family = 'medicine', use = 'resource', recast = 210, duration = 0, effects =
    {
        { kind = 'recover', resource = 'HP', percent = 50, cap = 2000 },
    } },
    [3020203] = { family = 'medicine', use = 'resource', recast = 270, duration = 0, effects =
    {
        { kind = 'recover', resource = 'MP', percent = 30, cap = 1050 },
    } },
    [3020204] = { family = 'medicine', use = 'resource', recast = 270, duration = 0, effects =
    {
        { kind = 'recover', resource = 'HP', percent = 20, cap = 850 },
        { kind = 'recover', resource = 'MP', percent = 20, cap = 600 },
    } },
    [3020301] = { family = 'medicine', use = 'harmful', recast = 120, duration = 10, effects =
    {
        { kind = 'status', status = 223007, duration = 10 },
    } },
    [3020302] = { family = 'medicine', use = 'harmful', recast = 120, duration = 10, effects =
    {
        { kind = 'status', status = 223006, duration = 10 },
    } },
    [3020303] = { family = 'medicine', use = 'harmful', recast = 120, duration = 10, effects =
    {
        { kind = 'status', status = 228001, duration = 10 },
    } },
    [3020304] = { family = 'medicine', use = 'harmful', recast = 120, duration = 10, effects =
    {
        { kind = 'status', status = 223005, duration = 10 },
    } },
    [3020305] = { family = 'medicine', use = 'enmity', recast = 240, duration = 60, effects =
    {
        { kind = 'status', status = 223087, duration = 60 },
    } },
    [3020306] = { family = 'medicine', use = 'harmful', recast = 120, duration = 20, effects =
    {
        { kind = 'status', status = 223011, duration = 20, magnitude = 1 },
    } },
    [3020307] = { family = 'medicine', use = 'harmful', recast = 120, duration = 10, effects =
    {
        { kind = 'status', status = 223006, duration = 10 },
        { kind = 'status', status = 223011, duration = 10, magnitude = 1 },
    } },
    [3020308] = { family = 'medicine', use = 'harmful', recast = 120, duration = 10, effects =
    {
        { kind = 'status', status = 223005, duration = 10 },
        { kind = 'status', status = 223011, duration = 10, magnitude = 1 },
    } },
    [3020401] = { family = 'medicine', use = 'cleanse', recast = 270, duration = 0, effects =
    {
        { kind = 'cleanse', status = 223007 },
    } },
    [3020402] = { family = 'medicine', use = 'cleanse', recast = 240, duration = 0, effects =
    {
        { kind = 'cleanse', status = 223006 },
    } },
    [3020403] = { family = 'medicine', use = 'cleanse', recast = 210, duration = 0, effects =
    {
        { kind = 'cleanse', status = 228001 },
    } },
    [3020404] = { family = 'medicine', use = 'cleanse', recast = 240, duration = 0, effects =
    {
        { kind = 'cleanse', status = 223005 },
    } },
    [3020405] = { family = 'medicine', use = 'enmity', recast = 240, duration = 60, effects =
    {
        { kind = 'status', status = 223192, duration = 60 },
    } },
    [3020406] = { family = 'medicine', use = 'cleanse', recast = 180, duration = 0, effects =
    {
        { kind = 'cleanse', status = 223011 },
    } },
    [3020407] = { family = 'medicine', use = 'cleanse', recast = 240, duration = 0, effects =
    {
        { kind = 'cleanse', status = 223006 },
        { kind = 'cleanse', status = 223011 },
    } },
    [3020408] = { family = 'medicine', use = 'cleanse', recast = 240, duration = 0, effects =
    {
        { kind = 'cleanse', status = 223005 },
        { kind = 'cleanse', status = 223011 },
    } },
    [3020409] = { family = 'medicine', use = 'cleanse', recast = 240, duration = 0, effects =
    {
        { kind = 'cleanse', status = 223004 },
    } },
    [3020411] = { family = 'medicine', use = 'none', recast = 5, duration = 0, effects =
    {
        { kind = 'raise', qualifier = 'chance_based', chance = 0.6 },
    } },
    [3020412] = { family = 'medicine', use = 'tonic', recast = 5, duration = 0, effects =
    {
        { kind = 'raise', qualifier = 'standard' },
    } },
    [3020501] = { family = 'medicine', use = 'protect', recast = 600, duration = 300, effects =
    {
        { kind = 'status', status = 223129, duration = 300 },
    } },
    [3020502] = { family = 'medicine', use = 'protect', recast = 600, duration = 300, effects =
    {
        { kind = 'status', status = 223130, duration = 300 },
    } },
    [3020511] = { family = 'medicine', use = 'attribute', recast = 900, duration = 600, effects =
    {
        { kind = 'mod', modifier = 'HP', percent = 5, cap = 250 },
    } },
    [3020512] = { family = 'medicine', use = 'attribute', recast = 220, duration = 30, effects =
    {
        { kind = 'mod', modifier = 'STRENGTH', percent = 22, cap = 20 },
        { kind = 'mod', modifier = 'ATTACK', percent = 26, cap = 45 },
    } },
    [3020513] = { family = 'medicine', use = 'attribute', recast = 230, duration = 30, effects =
    {
        { kind = 'mod', modifier = 'STRENGTH', percent = 18, cap = 30 },
        { kind = 'mod', modifier = 'ATTACK', percent = 22, cap = 90 },
    } },
    [3020514] = { family = 'medicine', use = 'attribute', recast = 240, duration = 30, effects =
    {
        { kind = 'mod', modifier = 'STRENGTH', percent = 14, cap = 40 },
        { kind = 'mod', modifier = 'ATTACK', percent = 18, cap = 125 },
    } },
    [3020515] = { family = 'medicine', use = 'attribute', recast = 220, duration = 60, effects =
    {
        { kind = 'mod', modifier = 'VITALITY', percent = 22, cap = 20 },
        { kind = 'mod', modifier = 'DEFENSE', percent = 26, cap = 45 },
    } },
    [3020516] = { family = 'medicine', use = 'attribute', recast = 230, duration = 60, effects =
    {
        { kind = 'mod', modifier = 'VITALITY', percent = 18, cap = 30 },
        { kind = 'mod', modifier = 'DEFENSE', percent = 22, cap = 90 },
    } },
    [3020517] = { family = 'medicine', use = 'attribute', recast = 240, duration = 60, effects =
    {
        { kind = 'mod', modifier = 'VITALITY', percent = 14, cap = 40 },
        { kind = 'mod', modifier = 'DEFENSE', percent = 18, cap = 125 },
    } },
    [3020518] = { family = 'medicine', use = 'attribute', recast = 220, duration = 40, effects =
    {
        { kind = 'mod', modifier = 'DEXTERITY', percent = 22, cap = 20 },
        { kind = 'mod', modifier = 'ACCURACY', percent = 24, cap = 40 },
    } },
    [3020519] = { family = 'medicine', use = 'attribute', recast = 230, duration = 40, effects =
    {
        { kind = 'mod', modifier = 'DEXTERITY', percent = 18, cap = 30 },
        { kind = 'mod', modifier = 'ACCURACY', percent = 20, cap = 60 },
    } },
    [3020520] = { family = 'medicine', use = 'attribute', recast = 240, duration = 40, effects =
    {
        { kind = 'mod', modifier = 'DEXTERITY', percent = 14, cap = 40 },
        { kind = 'mod', modifier = 'ACCURACY', percent = 16, cap = 80 },
    } },
    [3020521] = { family = 'medicine', use = 'attribute', recast = 220, duration = 30, effects =
    {
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 22, cap = 20 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 24, cap = 40 },
    } },
    [3020522] = { family = 'medicine', use = 'attribute', recast = 230, duration = 30, effects =
    {
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 18, cap = 30 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 20, cap = 60 },
    } },
    [3020523] = { family = 'medicine', use = 'attribute', recast = 240, duration = 30, effects =
    {
        { kind = 'mod', modifier = 'INTELLIGENCE', percent = 14, cap = 40 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 16, cap = 80 },
    } },
    [3020524] = { family = 'medicine', use = 'attribute', recast = 220, duration = 60, effects =
    {
        { kind = 'mod', modifier = 'MIND', percent = 22, cap = 20 },
        { kind = 'mod', modifier = 'HEALING_MAGIC_POTENCY', percent = 24, cap = 40 },
    } },
    [3020525] = { family = 'medicine', use = 'attribute', recast = 230, duration = 60, effects =
    {
        { kind = 'mod', modifier = 'MIND', percent = 18, cap = 30 },
        { kind = 'mod', modifier = 'HEALING_MAGIC_POTENCY', percent = 20, cap = 60 },
    } },
    [3020526] = { family = 'medicine', use = 'attribute', recast = 240, duration = 60, effects =
    {
        { kind = 'mod', modifier = 'MIND', percent = 14, cap = 40 },
        { kind = 'mod', modifier = 'HEALING_MAGIC_POTENCY', percent = 16, cap = 80 },
    } },
    [3020527] = { family = 'medicine', use = 'attribute', recast = 220, duration = 60, effects =
    {
        { kind = 'mod', modifier = 'PIETY', percent = 22, cap = 20 },
        { kind = 'mod', modifier = 'MAGIC_EVASION', percent = 24, cap = 40 },
    } },
    [3020528] = { family = 'medicine', use = 'attribute', recast = 230, duration = 60, effects =
    {
        { kind = 'mod', modifier = 'PIETY', percent = 18, cap = 30 },
        { kind = 'mod', modifier = 'MAGIC_EVASION', percent = 20, cap = 60 },
    } },
    [3020529] = { family = 'medicine', use = 'attribute', recast = 240, duration = 60, effects =
    {
        { kind = 'mod', modifier = 'PIETY', percent = 14, cap = 40 },
        { kind = 'mod', modifier = 'MAGIC_EVASION', percent = 16, cap = 80 },
    } },
    [3020536] = { family = 'medicine', use = 'attribute', recast = 600, duration = 600, effects =
    {
        { kind = 'mod', modifier = 'HP', percent = 6, cap = 300 },
    } },
    [3020537] = { family = 'medicine', use = 'attribute', recast = 230, duration = 40, effects =
    {
        { kind = 'mod', modifier = 'ATTACK', percent = 22, cap = 90 },
        { kind = 'mod', modifier = 'ATTACK_MAGIC_POTENCY', percent = 20, cap = 60 },
    } },
    [3020538] = { family = 'medicine', use = 'none', recast = 1800, duration = 15, effects =
    {
        { kind = 'status', status = 223273, duration = 15 },
    } },
}
