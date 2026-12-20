CALLBACK_COUNT = 0

function init()
    CALLBACK_COUNT = CALLBACK_COUNT + 1
end

function fail()
    error('callback failed')
end

function onEventStarted(player, npc, triggerName, amount)
    CALLBACK_PLAYER_WAS_NIL = player == nil and 1 or 0
    CALLBACK_NPC_WAS_NIL = npc == nil and 1 or 0
    CALLBACK_TRIGGER_MATCHED = triggerName == 'inspect' and 1 or 0
    CALLBACK_AMOUNT_SEEN = amount
end

function inspectPlayer(player)
    CALLBACK_PLAYER_ZONE_ID = player:getZoneId()
    CALLBACK_PLAYER_PLAY_TIME = player:getPlaytime(false)
    CALLBACK_PLAYER_HAS_QUEST = player:hasQuest(110001) and 1 or 0
    CALLBACK_PLAYER_HAS_OTHER_QUEST = player:hasQuest(999999) and 1 or 0
    CALLBACK_PLAYER_MAIN_SKILL = player.charaWork.parameterSave.state_mainSkill[0]
    CALLBACK_PLAYER_TRIBE = player.playerWork.tribe
    player:setHomePoint(1280001)
    director = player:getZone():createDirector('OpeningDirector', false)
    player:addDirector(director)
    director:startDirector(true)
    player:setLoginDirector(director)
    player:kickEvent(director, 'noticeEvent', true)
    player:getQuest(110001):clearQuestData()
    player:getQuest(110001):clearQuestFlags()
    player:getItemPackage(0):addItem(8040001)
    player:getEquipment():set({ 9, 11 }, { 5, 6 }, 0)
    CALLBACK_PLAYER_DIRECTOR_FLOW = 1
    CALLBACK_PLAYER_SET_HOMEPOINT = 1
end

function inspectItemPackageAdds(player)
    -- Package 99 accumulates currency by item id and quality. Package 0 does not.
    ITEM_ADD_EXISTING_CURRENCY = player:getItemPackage(99):addItem(1000001, 500, 1)
    ITEM_ADD_NEW_CURRENCY = player:getItemPackage(99):addItem(1000005, 1, 1)
    ITEM_ADD_BATCH_EXISTING = player:getItemPackage(99):addItems({ 1000001, 1000200 })
    ITEM_ADD_NORMAL_FULL = player:getItemPackage(0):addItem(8040001)
    ITEM_ADD_NORMAL_ACCUMULATES = player:getItemPackage(0).accumulatesByKey and 1 or 0
    ITEM_ADD_ZERO_CAPACITY = player:getItemPackage(1):addItem(8040002)
    ITEM_ADD_EXCLUSIVE_STACK = player:getItemPackage(2):addItem(8040003)
end

function inspectEquipCommandItemRecord(player, item)
    local command = dofile('scripts/commands/client/EquipCommand.lua')
    command.onEventStarted(player, nil, nil, item, nil, nil, nil, nil, nil, nil, nil, 1, nil)
end

function returnValues()
    return nil, true, 12, 'done'
end

function writePlayerPosition(player)
    player.positionX = 1.250
    player.positionY = 2.500
    player.positionZ = -3.750
    player.rotation = 0.125
end

function recordPlayerCalls(player)
    player:Recordable(player, 25061, 'notice', true, nil)
end

function recordTargetStatusCalls(target)
    target:removeStatusEffect(223129)
    target:addStatusEffect(223129, 1)
    target:setMod(5, 9)
end

function inspectWorldMaster()
    local actor = getWorldMaster()
    CALLBACK_WORLD_MASTER_ACTOR_ID = actor.actorId
end

function inspectStaticActors()
    local actorByName = getStaticActor('DftSea')
    local actorById = getStaticActorById(0xA0F055F7)
    local missingByName = getStaticActor('MissingStaticActor')
    local missingById = getStaticActorById(0xA0F09999)

    CALLBACK_STATIC_NAME_ACTOR_ID = actorByName.actorId
    CALLBACK_STATIC_NAME_MATCHED = actorByName.actorName == 'DftSea' and 1 or 0
    CALLBACK_STATIC_ID_ACTOR_ID = actorById.actorId
    CALLBACK_STATIC_ID_NAME_MATCHED = actorById.actorName == 'PlaceDrivenCommand' and 1 or 0
    CALLBACK_STATIC_MISSING_NAME_WAS_NIL = missingByName == nil and 1 or 0
    CALLBACK_STATIC_MISSING_ID_WAS_NIL = missingById == nil and 1 or 0
end

function inspectRecipeMats()
    local resolver = getRecipeResolver()
    local function idOf(recipes)
        return recipes ~= nil and recipes[1].id or 0
    end

    RECIPE_MATS_CATALOG_ORDER = idOf(resolver.getRecipeFromMats(10008203, 10009216, 0, 0, 0, 0, 0, 0))
    RECIPE_MATS_REVERSED = idOf(resolver.getRecipeFromMats(10009216, 10008203, 0, 0, 0, 0, 0, 0))
    RECIPE_MATS_GAPS = idOf(resolver.getRecipeFromMats(0, 10009216, 0, 10008203, 0, 0, 0, 0))
    RECIPE_MATS_MISSING = idOf(resolver.getRecipeFromMats(10008203, 0, 0, 0, 0, 0, 0, 0))
    RECIPE_MATS_EXTRA = idOf(resolver.getRecipeFromMats(10008203, 10009216, 10009216, 0, 0, 0, 0, 0))
    RECIPE_MATS_DUPLICATES = idOf(resolver.getRecipeFromMats(10008003, 10008003, 10008003, 0, 0, 0, 0, 0))
    RECIPE_MATS_SHORT_DUPLICATES = idOf(resolver.getRecipeFromMats(10008003, 10008003, 0, 0, 0, 0, 0, 0))
end
