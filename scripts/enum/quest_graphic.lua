-----------------------------------
-- Quest Graphics
-- GENERATED from src/common/protocol/game/s2c/0x00e3_set_actor_quest_graphic.h; names pinned in data/enums/quest_graphic.yaml. Do not edit.
-----------------------------------

bahamut = bahamut or {}

---@enum bahamut.questGraphic
bahamut.questGraphic =
{
    NONE       = 0x0,
    AVAILABLE  = 0x2,
    NO_GRAPHIC = 0x3,
    COMPLETE   = 0x4,
    -- Lua-only: no C++ name; wire meaning unresolved.
    MAP_ONLY   = 0x5,
}
