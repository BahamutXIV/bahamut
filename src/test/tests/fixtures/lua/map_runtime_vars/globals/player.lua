function onLogin(player)
    player:setCharVar('TestVar', 5, 123)
    player:incrementCharVar('TestVar', 2)
    player:setCharVarExpiration('TestVar', 999999)
    player:clearVarsWithPrefix('Test')
    player:setLocalVar('Scratch', 7)
    player:setCharVar('EchoKnown', player:getCharVar('known'))
    player:setCharVar('EchoMissing', player:getCharVar('missing'))
    player:setCharVar('EchoExpired', player:getCharVar('expired'))
    player:setLocalVar('EchoLocal', player:getLocalVar('knownLocal'))
    -- Local variables preserve the full unsigned 32-bit range.
    player:setLocalVar('BigLocal', 3000000000)
    player:setLocalVar('EchoBigSeed', player:getLocalVar('bigSeeded'))
end

-- Variable writes must be visible to later reads in the same hook.
function onBeginLogin(player)
    player:setCharVar('Alpha', 10)
    player:setCharVar('EchoAlphaAfterSet', player:getCharVar('Alpha'))

    player:setCharVar('Alpha', 0)
    player:setCharVar('EchoAlphaAfterZero', player:getCharVar('Alpha'))

    player:incrementCharVar('Beta', 5)
    player:setCharVar('EchoBetaAfterInc', player:getCharVar('Beta'))

    player:setCharVar('PrefixOne', 11)
    player:clearVarsWithPrefix('Prefix')
    player:setCharVar('EchoPrefixOneAfterClear', player:getCharVar('PrefixOne'))
    player:setCharVar('EchoGammaAfterClear', player:getCharVar('gammaKeep'))

    player:setLocalVar('Delta', 21)
    player:setLocalVar('EchoDeltaAfterSet', player:getLocalVar('Delta'))

    -- Consecutive bit updates in one hook must preserve earlier writes.
    local bits = player:getCharVar('Bits')
    player:setCharVar('Bits', bits + 1)
    bits = player:getCharVar('Bits')
    player:setCharVar('Bits', bits + 2)
end
