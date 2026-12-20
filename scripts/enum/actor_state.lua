-----------------------------------
-- Actor States
-- GENERATED from src/common/protocol/game/s2c/0x0134_set_actor_state.h; names pinned in data/enums/actor_state.yaml. Do not edit.
-----------------------------------

bahamut = bahamut or {}

---@enum bahamut.actorState
bahamut.actorState =
{
    PASSIVE         = 0,
    DEAD1           = 1,
    ACTIVE          = 2,
    DEAD2           = 3,
    SITTING_ONOBJ   = 11,
    SITTING_ONFLOOR = 13,
    MOUNTED         = 15,
}
