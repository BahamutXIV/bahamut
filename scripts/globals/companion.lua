-----------------------------------
-- Companion
-- The player's scenario companion.
-----------------------------------

bahamut = bahamut or {}
bahamut.companion = bahamut.companion or {}

-- A personality's position in the companion's pack rows. Personalities 7 and 8
-- swap. A player with no personality reads as 1.
function bahamut.companion.packPosition(personality)
    local position = bahamut.utils.clamp(personality or 1, 1, 9)
    return (position == 7 and 8) or (position == 8 and 7) or position
end
