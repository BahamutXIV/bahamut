-- The login hooks do nothing unless a probe variable asks onLogin to create
-- content through an explicit script whose onCreate fails.

function onBeginLogin(player)
end

function onLogin(player)
    if player:getCharVar('content_explicit_create_probe') ~= 1 then
        return
    end

    player:getZone():createContentArea(
        player,
        '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        'Probe/ExplicitCreateFails',
        'QuestTransitionProbe',
        'Quest/QuestDirectorMan30001')
end

function onZoneIn(player, zone)
end
