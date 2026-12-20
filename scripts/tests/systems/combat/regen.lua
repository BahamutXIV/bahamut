-----------------------------------
-- Spec: Regen
-----------------------------------

describe('regen end-to-end', function()
    local regenStorageId = 223180
    local regenMagnitude = 100
    local regenDurationSeconds = 30
    local regenTickSeconds = 3
    local regenTier = 1

    it('heals each tick and clears the icon on expiry', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(0x100)
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'pre-test login should succeed (error=' .. loginResult.errorName .. ')')

        local maxHp = player.hpMax
        assert(maxHp > 0,
            'spawn baseline should set a non-zero hpMax (got ' .. tostring(maxHp) .. ')')

        local roomToHeal = math.min(500, maxHp)
        local startHp = math.max(1, maxHp - roomToHeal)
        player:setHP(startHp)
        assert(player.hp == startHp,
            'baseline setHP should land (expected ' .. tostring(startHp)
            .. ', got ' .. tostring(player.hp) .. ')')

        local addResult = player:addStatusEffect(
            regenStorageId,
            regenMagnitude,
            regenDurationSeconds,
            regenTickSeconds,
            regenTier)
        assert(addResult.succeeded,
            'addStatusEffect should succeed (error=' .. addResult.errorName .. ')')

        local expectedHp = math.min(startHp + regenMagnitude, maxHp)
        local tick1 = player:advanceStatusEffectTick(regenTickSeconds * 1000)
        assert(tick1.succeeded,
            'first tick should succeed (error=' .. tick1.errorName .. ')')
        assert(player.hp == expectedHp,
            'first tick should heal by magnitude (expected '
            .. tostring(expectedHp) .. ', got ' .. tostring(player.hp) .. ')')

        local tick2 = player:advanceStatusEffectTick(regenTickSeconds * 1000)
        assert(tick2.succeeded,
            'second tick should succeed (error=' .. tick2.errorName .. ')')
        local expectedHp2 = math.min(expectedHp + regenMagnitude, maxHp)
        assert(player.hp == expectedHp2,
            'second tick should heal by magnitude (expected '
            .. tostring(expectedHp2) .. ', got ' .. tostring(player.hp) .. ')')

        local pastExpiry = player:advanceStatusEffectTick(
            (regenDurationSeconds + 1) * 1000)
        assert(pastExpiry.succeeded,
            'expiry advance should succeed (error=' .. pastExpiry.errorName .. ')')
        assert(#pastExpiry.clientSends >= 1,
            'expiry should emit at least one client packet (got '
            .. tostring(#pastExpiry.clientSends) .. ')')
    end)

    it('Divine Regen heals each tick by its magnitude', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(0x100)
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'pre-test login should succeed (error=' .. loginResult.errorName .. ')')

        local divineRegenStorageId = 223264
        local divineRegenMagnitude = 85
        local maxHp = player.hpMax
        local startHp = math.max(1, maxHp - math.min(500, maxHp))
        player:setHP(startHp)

        local addResult = player:addStatusEffect(
            divineRegenStorageId,
            divineRegenMagnitude,
            regenDurationSeconds,
            regenTickSeconds,
            regenTier)
        assert(addResult.succeeded,
            'addStatusEffect should succeed (error=' .. addResult.errorName .. ')')

        local tick = player:advanceStatusEffectTick(regenTickSeconds * 1000)
        assert(tick.succeeded,
            'tick should succeed (error=' .. tick.errorName .. ')')
        local expectedHp = math.min(startHp + divineRegenMagnitude, maxHp)
        assert(player.hp == expectedHp,
            'tick should heal by magnitude (expected '
            .. tostring(expectedHp) .. ', got ' .. tostring(player.hp) .. ')')
    end)
end)
