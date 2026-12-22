-----------------------------------
-- Minuet of Rigor
-----------------------------------

---@type BahamutStatusScript
local effectObject = bahamut.effectModifiers.magnitudeHooks(
    {
        bahamut.modifier.ACCURACY,
        bahamut.modifier.MAGIC_ACCURACY,
    })

return effectObject
