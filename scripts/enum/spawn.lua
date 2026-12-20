-----------------------------------
-- Spawn Types
-- GENERATED from src/common/protocol/game/s2c/0x00ce_set_actor_position.h; names pinned in data/enums/spawn.yaml. Do not edit.
-----------------------------------

bahamut = bahamut or {}

---@enum bahamut.spawn
bahamut.spawn =
{
    NO_ANIM1       = 0x0,
    PLAYER_WAKE    = 0x1,
    ANIM1          = 0x2,
    RETAINER       = 0x3,
    POPMOB         = 0x4,
    UKN1           = 0x5,
    WARP_DUTY2     = 0x6,
    UKN2           = 0x7,
    -- Lua-only: no C++ name; wire meaning unresolved.
    NO_ANIM        = 0xF,
    LOADING2       = 0x10,
    INSTANCE_ERROR = 0x12,
    CHOCOBO_GET    = 0x13,
    CHOCOBO_RENTAL = 0x14,
    CUTTER_SANDS   = 0x17,
    NIGHTMARE      = 0x18,
}
