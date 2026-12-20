_G.PLAYER_SCRIPT_LOADS = (PLAYER_SCRIPT_LOADS or 0) + 1

function onBeginLogin(player, target)
    _G.BEGIN_LOGIN_CALLED = (BEGIN_LOGIN_CALLED or 0) + 1
    _G.BEGIN_LOGIN_PLAYER_WAS_NIL = player == nil and 1 or 0
    _G.BEGIN_LOGIN_TARGET_WAS_NIL = target == nil and 1 or 0
    _G.BEGIN_LOGIN_ZONE_ID = player:getZoneId()
    _G.BEGIN_LOGIN_PLAY_TIME = player:getPlaytime(false)
    _G.BEGIN_LOGIN_INITIAL_TOWN = player:getInitialTown()
    _G.BEGIN_LOGIN_HAS_QUEST = player:hasQuest(110001) and 1 or 0
    _G.BEGIN_LOGIN_HAS_OTHER_QUEST = player:hasQuest(999999) and 1 or 0
    local pos = player:getPos()
    _G.BEGIN_LOGIN_POS_X = pos[0]
    _G.BEGIN_LOGIN_POS_Y = pos[1]
    _G.BEGIN_LOGIN_POS_Z = pos[2]
    _G.BEGIN_LOGIN_POS_ROT = pos[3]
    _G.BEGIN_LOGIN_POS_ZONE = pos[4]
end

function onLogin(player, target)
    _G.LOGIN_CALLED = (LOGIN_CALLED or 0) + 1
    _G.LOGIN_PLAYER_WAS_NIL = player == nil and 1 or 0
    _G.LOGIN_TARGET_WAS_NIL = target == nil and 1 or 0
    _G.LOGIN_ZONE_ID = player:getZoneId()
    _G.LOGIN_PLAY_TIME = player:getPlaytime(false)
    _G.LOGIN_MAIN_SKILL = player.charaWork.parameterSave.state_mainSkill[0]
    _G.LOGIN_ACTIVE_CLASS_LEVEL = player:getClassLevel()
    _G.LOGIN_NAMED_CLASS_LEVEL = player:getClassLevel(22)
    _G.LOGIN_TRIBE = player.playerWork.tribe
    _G.LOGIN_GC_CURRENT = player.gcCurrent
    local worldMaster = getWorldMaster()
    _G.LOGIN_WORLD_MASTER_ACTOR_ID = worldMaster.actorId
    local worldManager = getWorldManager()
    local defaultFst = getStaticActor('DftFst')
    local placeCommand = getStaticActorById(0xA0F055F7)
    local worldManagerActor = worldManager:getActorInWorldByUniqueId('DftFst')
    local scriptActor = worldManager:getActorInWorldByUniqueId('Pfarahr')
    local missingScriptActor = worldManager:getActorInWorldByUniqueId('missing_actor')
    local pcInWorld = worldManager:getPCInWorld('Naoki')
    local missingPcInWorld = worldManager:getPCInWorld('Missing')
    _G.LOGIN_PC_IN_WORLD_ACTOR_ID = pcInWorld ~= nil and pcInWorld.actorId or 0
    _G.LOGIN_MISSING_PC_IN_WORLD_WAS_NIL = missingPcInWorld == nil and 1 or 0
    _G.LOGIN_STATIC_NAME_ACTOR_ID = defaultFst.actorId
    _G.LOGIN_STATIC_ID_ACTOR_ID = placeCommand.actorId
    _G.LOGIN_WORLD_MANAGER_ACTOR_ID = worldManagerActor.actorId
    _G.LOGIN_SCRIPT_ACTOR_ID = scriptActor ~= nil and scriptActor.actorId or 0
    _G.LOGIN_SCRIPT_ACTOR_CLASS_ID = scriptActor ~= nil and scriptActor:getActorClassId() or 0
    _G.LOGIN_MISSING_DIRECTOR_WAS_NIL = player:getDirector('OpeningDirector') == nil and 1 or 0
    _G.LOGIN_MISSING_SCRIPT_ACTOR_WAS_NIL = missingScriptActor == nil and 1 or 0
    _G.LOGIN_HAS_STATUS = player.statusEffects.hasStatusEffect(223129) and 1 or 0
    _G.LOGIN_HAS_OTHER_STATUS = player.statusEffects.hasStatusEffect(999999) and 1 or 0
    _G.LOGIN_HAS_STATUS_FLAG = player.statusEffects.hasStatusEffectByFlag(8) and 1 or 0
    local status = player.statusEffects.getStatusEffect(223129)
    local tieredStatus = player.statusEffects.getStatusEffect(223129, 2)
    local otherStatus = player.statusEffects.getStatusEffect(223140)
    _G.LOGIN_STATUS_EFFECT_ID = status.getStatusEffectId()
    _G.LOGIN_STATUS_ID = status.getStatusId()
    _G.LOGIN_STATUS_TIER = tieredStatus.getTier()
    _G.LOGIN_STATUS_MAGNITUDE = status.getMagnitude()
    _G.LOGIN_STATUS_EXTRA = status.getExtra()
    player:sendGameMessage(player, player, 25061, 0x20, 8040001, 1, 2, 3)
    player:sendGameMessageCustomSender(player, 25075, 0x20, 'custom', 8040001)
    player:sendGameMessageLocalizedDisplayName(player, 25071, 0x20, 12345, 8040001)
    player:sendGameMessage(player, worldMaster, 50014, 0x20, player)
    player:sendGameMessage(player, defaultFst, 50015, 0x20, placeCommand)
    player:getItemPackage(0):addItem(8040001)
    player:getItemPackage(0):addItems({ 8040002, 8060002 })
    player:getItemPackage(0):removeItem(8040001, 1)
    player:getItemPackage(0):removeItemAtSlot(5, 1)
    player:getItemPackage(99):removeItem(1000001, 25)
    player:sendMessage(0x20, '', '[DEBUG] Server Error on adding item.')
    player.statusEffects.replaceEffect(status, 223131, 3, 88, 120)
    player.statusEffects.removeStatusEffect(otherStatus)
    player.statusEffects.addStatusEffect(223130, 2, 75, 60, 3000)
    if scriptActor ~= nil then
        player:setEventStatus(scriptActor, 'pushDefault', true, 0x2)
    end

    player:getEquipment():set({ 9, 11 }, { 5, 6 }, 0)
    worldManager:movePlayerInZone(player, 10.5, 20.25, -30.75, 1.25, 0)
    worldManager:movePlayerInZone(player, math.huge, 0, 0, 0, 0)
    worldManager:movePlayerInZone(player, -math.huge, 0, 0, 0, 0)
    worldManager:movePlayerInZone(player, 0 / 0, 0, 0, 0, 0)
    worldManager:movePlayerInZone(player, 18)
    worldManager:changeZone(player, nil, 0, 2, 9, 8, 7, 1.5, 24002)
    worldManager:changeZone(player, 8)
    worldManager:changeZoneContent(player, nil, 1, 2, 3, 0.5, 16)
    worldManager:warpToPrivateArea(player, 'PrivateAreaMasterPast', 5, -33.7, 7.8, -1272.3, -0.8)
    worldManager:warpToPrivateArea(player, 'PrivateAreaMasterPast', 7)
    if scriptActor ~= nil then
        scriptActor:setQuestGraphic(player, 0x2)
    end

    player:changeEquipment(12, nil, nil)
    _G.LOGIN_TABLE_METHODS_CALLED = 1
end
