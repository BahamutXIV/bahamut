-----------------------------------
-- Quest ENpc Icon States
-- GENERATED from src/map/actor/quest_state.h; names pinned in data/enums/quest_icon.yaml. Do not edit.
-----------------------------------

bahamut = bahamut or {}

---@enum bahamut.questIcon
bahamut.questIcon =
{
    NONE  = 0,
    MAP   = 1,
    PLATE = 2,
    HIDE  = 3, -- Wire 3 draws a push trigger's '!' and hid a Populace talk actor in a live walk; talk rows take MAP, exits without an icon take NONE.
}
