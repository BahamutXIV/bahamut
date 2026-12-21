-----------------------------------
-- Command: Place Driven
-----------------------------------

local commandObject = {}

local gatheringCommands =
{
    [1200052] = 0xA0F055F2,
    [1200053] = 0xA0F055F6,
    [1200054] = 0xA0F055F3,
    [1200055] = 0xA0F055F7,
    [1200056] = 0xA0F055F4,
    [1200057] = 0xA0F055F8,
}

local fishingPoints =
{
    [1200056] = true,
    [1200057] = true,
}

-- Server-side reach for a place-driven actor. The client push circle of a full
-- aetheryte crystal is wider, so every AetheryteParent actor class in
-- sql/actor_class.sql keeps the larger limit.
local PLACE_DRIVEN_RANGE = 6.0
local AETHERYTE_PARENT_RANGE = 10.0

local aetheryteParentClasses =
{
    [1280000] = true,
    [1280001] = true,
    [1280002] = true,
    [1280003] = true,
    [1280004] = true,
    [1280005] = true,
    [1280006] = true,
    [1280031] = true,
    [1280032] = true,
    [1280033] = true,
    [1280034] = true,
    [1280035] = true,
    [1280036] = true,
    [1280057] = true,
    [1280058] = true,
    [1280059] = true,
    [1280061] = true,
    [1280062] = true,
    [1280063] = true,
    [1280064] = true,
    [1280065] = true,
    [1280066] = true,
    [1280088] = true,
    [1280089] = true,
    [1280091] = true,
    [1280092] = true,
    [1280093] = true,
    [1280094] = true,
    [1280095] = true,
    [1280096] = true,
    [1280117] = true,
    [1280118] = true,
    [1280119] = true,
    [1280121] = true,
    [1280122] = true,
    [1280126] = true,
    [1280127] = true,
}

local FREE_FISH_VARIATION = 30003
local FISH_COMMAND_ID = 22004
local FISH_READY_ACTOR_ID = 0xA0F055F4

-- getPos answers [0]=x, [1]=y, [2]=z on both handles.
local function isWithinPlaceDrivenRange(player, target)
    if type(target.getPos) ~= 'function' then
        return false
    end

    local playerPos = player:getPos()
    local targetPos = target:getPos()
    if type(playerPos) ~= 'table' or type(targetPos) ~= 'table' then
        return false
    end

    local dx = playerPos[0] - targetPos[0]
    local dz = playerPos[2] - targetPos[2]
    local range = PLACE_DRIVEN_RANGE
    local classId = tonumber(target:getActorClassId()) or 0
    if aetheryteParentClasses[classId] then
        range = AETHERYTE_PARENT_RANGE
    end

    return math.sqrt(dx * dx + dz * dz) <= range
end

local function getReadyCommand(player, readyActorId, cleanCommandId, sourceActorId, sourceTarget)
    local readyCommand = getStaticActorById(readyActorId)
    if readyCommand == nil then
        bahamut.gatheringCommand.endEvent(player)
        return
    end

    local stored = player:setPendingLandGatheringSource(sourceActorId, cleanCommandId)
    if stored ~= true then
        bahamut.gatheringCommand.endEvent(player)
        return
    end

    player:kickCommandEvent(readyCommand, 'commandJudgeMode',
        0, 0, 0, 0, 0x4E26, 0, nil, 0xF, sourceTarget, nil, nil, nil, nil)
end

local function refuseFishing(player, reason, text)
    player:sendMessage(bahamut.messageType.SYSTEM_ERROR, '', text)
    player:cancelActiveFishingSession(reason)
    bahamut.gatheringCommand.endEvent(player)
end

local function getReadyFishingCommand(
    player,
    sourceActorId,
    sourceTarget,
    readyActorId,
    commandId)
    readyActorId = readyActorId or FISH_READY_ACTOR_ID
    commandId = commandId or FISH_COMMAND_ID
    local readyCommand = getStaticActorById(readyActorId)
    if readyCommand == nil then
        refuseFishing(player, 'missing-ready-command', 'Fishing is unavailable right now.')
        return
    end

    local stored = player:setPendingFishingSource(sourceActorId, commandId)
    if stored ~= true then
        refuseFishing(player, 'source-handoff-refused', 'The fishing source is invalid or out of range.')
        return
    end

    player:kickCommandEvent(readyCommand, 'commandJudgeMode',
        0, 0, 0, 0, 0x4E26, 0, nil, 0xF, sourceTarget, nil, nil, nil, nil)
end

function commandObject.startAtPoint(player, target)
    if target == nil or type(target.getActorClassId) ~= 'function' or
        type(target.getID) ~= 'function' then
        return false
    end

    local actorClassId = tonumber(target:getActorClassId()) or 0
    if fishingPoints[actorClassId] == true then
        if player:isFishingEnabled() ~= true then
            refuseFishing(player, 'fishing-disabled', 'No fishing area is configured for this zone.')
            return true
        end
    end

    local readyActorId = gatheringCommands[actorClassId]
    if readyActorId ~= nil then
        local sourceActorId = tonumber(target:getID()) or 0
        if sourceActorId == 0 then
            if fishingPoints[actorClassId] == true then
                refuseFishing(player, 'missing-source', 'The fishing source is invalid or out of range.')
            else
                bahamut.gatheringCommand.endEvent(player)
            end

            return true
        end

        if fishingPoints[actorClassId] == true then
            getReadyFishingCommand(player, sourceActorId, target, readyActorId,
                readyActorId % 0x10000)
        else
            getReadyCommand(player, readyActorId, readyActorId % 0x10000,
                sourceActorId, target)
        end

        return true
    end

    return false
end

function commandObject.onEventStarted(
    player,
    actor,
    triggerName,
    variation,
    subVariation,
    unk1,
    unk2,
    ownerActorId)
    local normalizedVariation = tonumber(variation) or 0
    local normalizedOwnerActorId = bahamut.eventActor.idOrZero(ownerActorId)

    if normalizedVariation == FREE_FISH_VARIATION then
        local playerId = tonumber(player:getID()) or 0
        if player:isFishingEnabled() ~= true then
            refuseFishing(player, 'fishing-disabled', 'No fishing area is configured for this zone.')
            return
        end

        if playerId == 0 or (normalizedOwnerActorId ~= 0 and normalizedOwnerActorId ~= playerId) then
            refuseFishing(player, 'invalid-free-cast-owner', 'The fishing source is invalid or out of range.')
            return
        end

        getReadyFishingCommand(player, playerId, player)
        return
    end

    if normalizedOwnerActorId == 0 then
        if normalizedVariation == 20003 or normalizedVariation == 20007 or normalizedVariation == 20011 then
            refuseFishing(player, 'missing-source', 'The fishing source is invalid or out of range.')
        else
            bahamut.gatheringCommand.endEvent(player)
        end

        return
    end

    local target = player:getActorInInstance(normalizedOwnerActorId)
    if target == nil or type(target.getActorClassId) ~= 'function' or
        type(target.getID) ~= 'function' then
        if normalizedVariation == 20003 or normalizedVariation == 20007 or normalizedVariation == 20011 then
            refuseFishing(player, 'invalid-source', 'The fishing source is invalid or out of range.')
        else
            bahamut.gatheringCommand.endEvent(player)
        end

        return
    end

    if commandObject.startAtPoint(player, target) then
        return
    end

    if not isWithinPlaceDrivenRange(player, target) then
        bahamut.gatheringCommand.endEvent(player)
        return
    end

    player:kickEvent(target, 'pushCommand', false)
end

return commandObject
