-----------------------------------
-- Combat Weapon Damage
-- The expected weapon damage curve the physical and magic formulas share.
-----------------------------------

bahamut = bahamut or {}
bahamut.combat = bahamut.combat or {}

function bahamut.combat.expectedWeaponDamage(level)
    local l = math.max(level or 1, 1) - 1
    return 7 + l + 0.012 * l * l
end
