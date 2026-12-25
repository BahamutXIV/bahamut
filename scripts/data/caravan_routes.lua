-----------------------------------
-- Caravan Routes
-- The chocobo caravan routes, keyed by the route manager's actor class.
-----------------------------------

bahamut = bahamut or {}
bahamut.caravan = bahamut.caravan or {}

-- Route identity, placement, level, party cap and UI labels.
-- leader is the caravan leader's actor class. Which leader serves which route is an inference
-- from the city each one is recorded under.
bahamut.caravan.routes =
{
    [1500213] = { zone = 130, company = 1, offset = 0, difficulty = 35, first = 130900, placeStart = 1031, placeEnd = 1030, name = 3210501, x = 1121.300, y = 45.470, z = -913.200, rot = 1.100, distance = 120, cargo = 9, leader = 1500290 },
    [1500214] = { zone = 154, company = 2, offset = 0, difficulty = 35, first = 154900, placeStart = 2004, placeEnd = 2003, name = 3210504, x = 739.150, y = -11.930, z = 1113.850, rot = 2.160, distance = 120, cargo = 9, leader = 1500291 },
    [1500215] = { zone = 172, company = 3, offset = 0, difficulty = 35, first = 172900, placeStart = 3043, placeEnd = 3044, name = 3210507, x = -1333.920, y = 55.676, z = -127.070, rot = 2.290, distance = 120, cargo = 9, leader = 1500292 },
    [1500284] = { zone = 129, company = 1, offset = 3, difficulty = 45, first = 129900, placeStart = 1030, placeEnd = 1031, name = 3210510, x = -1009.000, y = 61.700, z = -1125.100, rot = 0.000, distance = 150, cargo = 9, leader = 1500290 },
}
