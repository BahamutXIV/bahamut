-----------------------------------
-- Attack Absorbed
-----------------------------------

---@type BahamutStatusScript
local effectObject = bahamut.effectModifiers.magnitudeHooks({ bahamut.modifier.ATTACK }, -1, true)

return effectObject
