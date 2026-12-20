-----------------------------------
-- func: raid <ifrit_normal|ifrit_hard|ifrit_extreme|garuda_hard> | list | status | reset
-- desc: Enters a raid with the caller's party, skipping the level, class, clear, quest and retry timer checks; a run it starts still sets the retry timer. ifrit_normal sets up It Kills with Fire first (!raidprep) when the caller is before its raid step. list names the keys; status reports the caller's content state and party entrants. reset (GM level 4) aborts the caller's own raid run through its onAbort hook; only the run's owner can.
-----------------------------------
---@type BahamutGmCommand
local commandObject    = {}
commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}
local fail             = bahamut.gmCommands.usageReporter('raid',
    '<ifrit_normal|ifrit_hard|ifrit_extreme|garuda_hard> | list | status | reset')

local ifritNormalRaid  = bahamut.gmCommands.IFRIT_NORMAL_RAID

local guideRaids       =
{
    ifrit_hard = true,
    ifrit_extreme = true,
    garuda_hard = true,
}

-- getPartyEntrants refuses with a reason code and, when one member caused it,
-- that member's actor id.
local function partyRefusalText(refusal, memberActorId)
    return 'The party cannot enter: ' .. tostring(refusal) ..
        (memberActorId and string.format(' (member 0x%X)', memberActorId) or '') .. '.'
end

local function refuseParty(player, refusal, memberActorId)
    fail(player, partyRefusalText(refusal, memberActorId))
end

local function sortedRaidKeys()
    local keys = { ifritNormalRaid }
    for key in pairs(guideRaids) do
        keys[#keys + 1] = key
    end

    table.sort(keys)
    return keys
end

-- The caller's content state, and the party that would enter beside them
-- under the largest party size any raid takes, which the line names because
-- ifrit_normal takes fewer.
local function reportStatus(player)
    local groupId = player:getContentGroupId()
    local privateArea = player:getPrivateArea()
    if groupId == 0 and privateArea == nil then
        bahamut.gmCommands.info(player, 'raid', 'Not in content.')
    else
        bahamut.gmCommands.info(player, 'raid', string.format('In content: group %d, %s.', groupId,
            privateArea and 'private area ' .. privateArea.name or 'no private area'))
    end

    local maxPartySize = bahamut.itKillsWithFire.maxPartySize
    for key in pairs(guideRaids) do
        maxPartySize = math.max(maxPartySize, bahamut.instanceRaid.defs[key].partySize)
    end

    local members, refusal, memberActorId = player:getPartyEntrants(maxPartySize)
    if members == nil then
        bahamut.gmCommands.error(player, 'raid', partyRefusalText(refusal, memberActorId))
        return
    end

    local ids = {}
    for _, member in ipairs(members) do
        ids[#ids + 1] = string.format('0x%X', member.actorId)
    end

    bahamut.gmCommands.info(player, 'raid', #ids == 0
        and 'No party members would enter beside you.'
        or string.format('Party members entering beside you at party size %d (%d): %s.',
            maxPartySize, #ids, table.concat(ids, ', ')))
end

-- Louisoix's entry for It Kills with Fire. A caller before the raid step is
-- set up first, as !raidprep ifrit_normal does.
local function enterIfritNormal(player)
    local itKillsWithFire = bahamut.itKillsWithFire
    local quest = itKillsWithFire.getHeldQuest(player)
    if quest ~= nil and quest:getProg(player) > 5 then
        fail(player, 'It Kills with Fire is past the raid step; !raidprep ifrit_normal resets it.')
        return
    end

    local members, refusal, memberActorId = player:getPartyEntrants(itKillsWithFire.maxPartySize)
    if members == nil then
        refuseParty(player, refusal, memberActorId)
        return
    end

    local entrants = {}
    for _, member in ipairs(members) do entrants[#entrants + 1] = member.actorId end

    if quest == nil or quest:getProg(player) < 5 then
        local _, prepRefusal = bahamut.gmCommands.prepareIfritRaid(player, bahamut.grandCompany.MAELSTROM)
        if prepRefusal ~= nil then
            fail(player, 'It Kills with Fire could not be set up: ' .. prepRefusal .. '.')
            return
        end
    end

    local heldQuest, activeQuest = itKillsWithFire.getHeldQuest(player)
    if not heldQuest.enterRaid(player, activeQuest, entrants) then
        fail(player, 'The raid area could not be created.')
    end
end

local function resetRaid(player)
    if not bahamut.gmCommands.requireGmLevel(player, 'raid', 'reset', 4) then
        return
    end

    local privateArea = player:getPrivateArea()
    if privateArea == nil then
        bahamut.gmCommands.error(player, 'raid', 'The caller is not inside content.')
        return
    end

    if not bahamut.gmCommands.inRaid(player, privateArea) then
        -- A held quest with no definition hides the Lesser Ifrit route.
        local heldQuest, activeQuest = bahamut.itKillsWithFire.getHeldQuest(player)
        if heldQuest == nil and activeQuest ~= nil then
            bahamut.gmCommands.error(player, 'raid', string.format("Content '%s' could not be matched to a raid. %s.",
                privateArea.name, bahamut.gmCommands.unregisteredQuestText(activeQuest:getQuestId())))
            return
        end

        bahamut.gmCommands.error(player, 'raid', string.format("Content '%s' is not a raid.", privateArea.name))
        return
    end

    bahamut.gmCommands.requestAbort(player, 'raid', privateArea.name)
end

function commandObject.onTrigger(player, key)
    key = key and string.lower(key) or nil
    if key == 'reset' then
        resetRaid(player)
        return
    end

    if key == 'list' then
        bahamut.gmCommands.info(player, 'raid', 'Raid keys: ' .. table.concat(sortedRaidKeys(), ', ') .. '.')
        return
    end

    if key == 'status' then
        reportStatus(player)
        return
    end

    if key == nil then
        fail(player, 'A raid key is required.')
        return
    end

    if not guideRaids[key] and key ~= ifritNormalRaid then
        fail(player, string.format('Unknown raid key "%s".', key))
        return
    end

    if player:getContentGroupId() ~= 0 or player:getPrivateArea() ~= nil then
        fail(player, 'Leave the duty or private area first.')
        return
    end

    if key == ifritNormalRaid then
        enterIfritNormal(player)
        return
    end

    local raid = bahamut.instanceRaid
    local entrants, refusal, memberActorId = player:getPartyEntrants(raid.defs[key].partySize)
    if entrants == nil then
        refuseParty(player, refusal, memberActorId)
        return
    end

    local ids = {}
    for _, entrant in ipairs(entrants) do ids[#ids + 1] = entrant.actorId end

    if not raid.enter(key, player, ids, nil, true) then
        fail(player, 'The raid area could not be created.')
    end
end

return commandObject
