-----------------------------------
-- Mob EXP policy fixture
-----------------------------------

function onBeginLogin(player)
end

function onLogin(player)
    if AMBIENT_ACTOR_ID then
        local mob = player:getActorInInstance(AMBIENT_ACTOR_ID)
        if EXP_POLICY ~= -1 then
            mob:setMobMod(bahamut.mobModifier.NO_EXP, EXP_POLICY)
        end

        if LINK_RADIUS_OVERRIDE ~= nil then
            mob:setMobMod(bahamut.mobModifier.LINK_RADIUS, LINK_RADIUS_OVERRIDE)
            mob:setMobMod(NO_LINK_MODIFIER_ID, NO_LINK_OVERRIDE)
        end

        return
    end

    local area = player:getZone():createContentArea(
        player,
        '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        'ExpPolicyProbe',
        'ExpPolicyProbe',
        'Quest/QuestDirectorMan0u001',
        player:getZoneId(),
        0)
    for _, id in ipairs({ 184000, 193001 }) do
        local mob = getWorldManager().spawnBattleNpcById(id, area)
        if EXP_POLICY ~= -1 then
            mob:setMobMod(bahamut.mobModifier.NO_EXP, EXP_POLICY)
        end

        if RESPAWN then
            getWorldManager().spawnBattleNpcById(id, area)
        end
    end

    if OBJECTIVE_REWARD and OBJECTIVE_REWARD > 0 then
        player:addExp(OBJECTIVE_REWARD)
    end
end
