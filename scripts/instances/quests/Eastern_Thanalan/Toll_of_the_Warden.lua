-----------------------------------
-- Content: SimpleContentMan30001
-- Quest: Toll of the Warden phase 25, zone 171
-- Wiki: https://bahamut.miraheze.org/wiki/Toll_of_the_Warden
-- At the excavation mesa, parley with each shaman or subdue both fighters of each tribe.
-----------------------------------

local contentName = 'SimpleContentMan30001'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local text = bahamut.questText.tollOfTheWarden
local questId = bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN
local man300QuestActorId = bahamut.actorId.QUEST_MASK + questId

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
-- Retail's 30-minute clock remains held during an open parley or settled win
-- (Y_rJ4M19Bds 00:07:20, pwZtrzwEMVY 00:05:47; 6OEydPWGAUo 00:00:40, 00:03:50, 00:09:42).
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60
-- worldMaster row 25019 "There [is/are] [$E8(1)] [second/seconds] remaining.", which the message enum does not pin.
local secondsRemainingMessageId = 25019
local reminders =
{
    -- Retail 20-minute reminder (Y_rJ4M19Bds 00:13:45); 10/5 are sibling-duty calibration.
    { bahamut.gameMessage.TIME_REMAINING, 20, at = dutyLimitSeconds - 20 * 60 },
    { bahamut.gameMessage.TIME_REMAINING, 10, at = dutyLimitSeconds - 10 * 60 },
    { bahamut.gameMessage.TIME_REMAINING, 5,  at = dutyLimitSeconds - 5 * 60 },
    -- Retail 30-second reminder precedes unbind (6OEydPWGAUo 00:00:10, 00:00:40).
    { secondsRemainingMessageId,          30, at = dutyLimitSeconds - 30 },
}
-- Failure restores the mesa journal phase; Prog keeps spent milestones.
local retryPhase = 20
-- Retail starts man30050 15 to 38 s after a win or subdue
-- (AWFs4RDjIfA 00:05:00 to 00:05:15, 3l4jUBMLSxE 00:11:55 to 00:12:33).
local settleDelaySeconds = 15

-- MINIMUM_HP_LOCK makes a fighter withdraw without dying
-- (pwZtrzwEMVY 00:09:07, "Ixali Swordfighter: 0%").
local floorHp = 1
-- Sibling-duty calibration: engagement radius and companion leash.
local assistRange = 15.0
local assistLeash = 20.0
-- Together We Stand follower calibration.
local companionLeadDistance = 5.0
-- A running player covers 6.8 yalms per 1 s tick.
local runSpeed = 6.8
local runStep = runSpeed * tickSeconds

-- worldMaster row 51022: "End the fighting between [$E8(1),$E8(2)] and [$E8(3),$E8(4)]."
local objectiveMessageId = 51022
-- worldMaster row 51002 uses "has" for the first fighter and "have" for the second.
local willToFightMessageId = 51002
-- Retail banner uses plural tribe names (AWFs4RDjIfA 00:02:19).
local bannerCount = 2

-- Public mesa exit: Nananoby's marker 11001506.
local publicEject = { x = 1034.830, y = 251.660, z = -269.040, rot = -2.860 }

-- Spawn IDs and dialogue match the zone catalog and retail captures
-- (AWFs4RDjIfA 00:03:30, 00:04:20, 00:04:50; e5ZWDewSwJo 00:01:57, 00:05:42).
local fighters =
{
    {
        id = bahamut.battleNpcSpawn.EASTERN_THANALAN.IXALI_SWORDFIGHTER_1,
        tribe = 'ixal',
        displayNameId = bahamut.displayName.IXALI_SWORDFIGHTER_3206404,
        engageTextId = text.QUAAAWK_MEDDLE_MUST_QUAAAWK,
        withdrawTextId = text.QUAAARK_BEST_SHALL,
    },
    {
        id = bahamut.battleNpcSpawn.EASTERN_THANALAN.IXALI_SWORDFIGHTER_2,
        tribe = 'ixal',
        displayNameId = bahamut.displayName.IXALI_SWORDFIGHTER_3206404,
        engageTextId = text.SQUEEEAAARK_BEGONE,
        withdrawTextId = text.UNFEATHERED_FOOLS,
    },
    {
        id = bahamut.battleNpcSpawn.EASTERN_THANALAN.AMALJAA_DRUBBER_1,
        tribe = 'amaljaa',
        displayNameId = bahamut.displayName.AMALJAA_DRUBBER_3206503,
        engageTextId = text.DARE_RAISE_WEAPON_AGAINST_MERE,
        withdrawTextId = text.LIFE_BUT_CANDLE_WIND_STORM,
    },
    {
        id = bahamut.battleNpcSpawn.EASTERN_THANALAN.AMALJAA_BOWYER_1,
        tribe = 'amaljaa',
        displayNameId = bahamut.displayName.AMALJAA_BOWYER_3206511,
        engageTextId = text.PITIFUL_CREATURE_RUN_BEFORE_GIVE,
        withdrawTextId = text.WAS_UNWISE_UNDERESTIMATE_WILL_HAPPEN,
    },
}

local settledFlags = { amaljaa = 'AmaljaaSettled', ixal = 'IxalSettled' }

local mesaCrowd =
{
    { classId = bahamut.enpcClass.NANANOBY,            uniqueId = 'Man300_Nananoby',            x = 1034.830, y = 251.660, z = -269.040, rot = -0.974 },
    { classId = bahamut.enpcClass.ALMXIO,              uniqueId = 'Man300_Almxio',              x = 1032.456, y = 251.827, z = -271.512, rot = -1.297 },
    { classId = bahamut.enpcClass.ZOXIO,               uniqueId = 'Man300_Zoxio',               x = 1032.292, y = 252.210, z = -273.272, rot = -1.387 },
    { classId = bahamut.enpcClass.LOYAL_IXAL,          uniqueId = 'Man300_Loyal_Ixal',          x = 1025.807, y = 251.071, z = -238.023, rot = -1.907 },
    { classId = bahamut.enpcClass.ABLE_BODIED_AMALJAA, uniqueId = 'Man300_Able_Bodied_Amaljaa', x = 1013.015, y = 251.960, z = -272.674, rot = 0.713 },
}

local ixaliBalloon = { classId = bahamut.enpcClass.IXALI_BALLOON, uniqueId = 'Man300_Ixali_Balloon', x = 1037.955, y = 251.258, z = -231.589, rot = -1.968 }

local failDuty

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        tickCount = 0,
        companionId = nil,
        companionTarget = nil,
        -- spawnBattleNpcById exposes only actorId and movement/state methods.
        fighterById = {},
        engageSpoken = {},
        withdrawnAt = {},
        subdued = { amaljaa = 0, ixal = 0 },
        expired = false,
        settledAt = nil,
        settledSignalledAt = nil,
    }
    content:begin(contentArea, state)

    local definition = Quest.getByQuestId(questId)
    if definition ~= nil then
        definition:setFlag(starterPlayer, 'AmaljaaIntroduced', false)
        definition:setFlag(starterPlayer, 'IxalIntroduced', false)
        definition:setFlag(starterPlayer, 'AmaljaaSettled', false)
        definition:setFlag(starterPlayer, 'IxalSettled', false)
        definition:setFlag(starterPlayer, 'ParleyUnlockShown', false)
        definition:setFlag(starterPlayer, 'ParleyWinSeen', false)
        definition:setCharVar(starterPlayer, 'ParleyInProgress', 0)
        definition:setCharVar(starterPlayer, 'DutyExpired', 0)
    end

    -- Content battle NPCs spawn with no behavior flags and the sight pass needs
    -- an ambient owner, so the fighters never aggro and a crafter can walk to the shamans.
    local mobs = {}
    for _, entry in ipairs(fighters) do
        local mob = getWorldManager().spawnBattleNpcById(entry.id, contentArea)
        if mob ~= nil then
            state.fighterById[mob.actorId] = entry
            mob:changeState(bahamut.actorState.ACTIVE)
            mob:setMod(bahamut.modifier.MINIMUM_HP_LOCK, floorHp)
            mobs[#mobs + 1] = mob
        end
    end

    -- spawnActor hands back an empty handle once the spawn ordinal would leave
    -- the content-actor band (CallGeneratedContentAreaArms in lua_content_bindings.cpp).
    local crowd = {}
    for _, entry in ipairs(mesaCrowd) do
        local handle = contentArea:spawnActor(entry.classId, entry.uniqueId,
            entry.x, entry.y, entry.z, entry.rot, 0)
        if handle ~= nil then
            crowd[#crowd + 1] = handle
        end
    end

    local companion = getWorldManager().spawnBattleNpcById(
        bahamut.battleNpcSpawn.EASTERN_THANALAN.PATH_COMPANION_1, contentArea,
        starterPlayer:getSNpcActorClassId(), starterPlayer:getSNpcNickname())
    if companion == nil then
        failDuty(state, contentArea, starterPlayer, true)
        return
    end

    companion:changeState(bahamut.actorState.PASSIVE)
    companion:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)
    -- The player has no HP lock; a knockout fails the duty.
    state.companionId = companion.actorId
    starterPlayer.currentParty:addMember(companion.actorId)

    local balloon = contentArea:spawnActor(ixaliBalloon.classId, ixaliBalloon.uniqueId,
        ixaliBalloon.x, ixaliBalloon.y, ixaliBalloon.z, ixaliBalloon.rot, 0)

    director:addMember(starterPlayer)
    director:addMember(director)
    director:addMember(companion)
    for i = 1, #crowd do
        director:addMember(crowd[i])
    end

    for i = 1, #mobs do
        director:addMember(mobs[i])
    end

    if balloon ~= nil then
        director:addMember(balloon)
    end

    director:startContentGroup()
end

local function say(area, actorId, textId)
    area:sendGameMessage(actorId, textId, bahamut.messageType.SAY)
end

-- Knockouts return the player; other failures may eject.
failDuty = function(state, area, player, eject)
    state.done = true
    local definition = Quest.getByQuestId(questId)
    if definition ~= nil then
        definition:setCharVar(player, 'ParleyInProgress', 0)
    end

    -- The phase write comes before the unbind line, the pinned order.
    area:setQuestPhase(man300QuestActorId, retryPhase)
    if not state.expired then
        content:sendLine(area, bahamut.gameMessage.UNBOUND_FROM_DUTY)
    end

    area:contentFinished()
    if eject then
        getWorldManager():warpToPublicArea(player, publicEject.x, publicEject.y, publicEject.z, publicEject.rot)
    end
end

-- The retail entry order after the transfer's own 34108 (Y_rJ4M19Bds 00:07:15 to 00:07:20).
local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
    {
        objectiveMessageId,
        bahamut.displayName.AMALJAA_DRUBBER_3206503,
        bannerCount,
        bahamut.displayName.IXALI_SWORDFIGHTER_3206404,
        bannerCount,
    },
    { bahamut.gameMessage.TIME_REMAINING, dutyLimitMinutes },
}

-- Open parley and settled wins hold an expired clock.
local function isExpiryHeld(player)
    local definition = Quest.getByQuestId(questId)
    if definition == nil then
        return false
    end

    if definition:getCharVar(player, 'ParleyInProgress') == 1 then
        return true
    end

    return definition:getProg(player) == 30 and
        definition:getFlag(player, 'AmaljaaSettled') and definition:getFlag(player, 'IxalSettled')
end

-- Retail unbinds at expiry but keeps held duties for a later win.
local function runExpiry(state, area, player)
    if not isExpiryHeld(player) then
        return true
    end

    if not state.expired then
        state.expired = true
        Quest.getByQuestId(questId):setCharVar(player, 'DutyExpired', 1)
        content:sendLine(area, bahamut.gameMessage.UNBOUND_FROM_DUTY)
    end

    return false
end

local function runEngageDialogue(state, area, mobs)
    for i = 1, #mobs do
        local mob = mobs[i]
        local entry = mob ~= nil and state.fighterById[mob.actorId] or nil
        if entry ~= nil and not state.engageSpoken[mob.actorId] and state.withdrawnAt[mob.actorId] == nil
            and mob:isEngaged() then
            state.engageSpoken[mob.actorId] = true
            say(area, mob.actorId, entry.engageTextId)
        end
    end
end

local function withdrawFighter(state, area, player, owner, mob, entry, elapsed)
    local count = state.subdued[entry.tribe] + 1
    state.subdued[entry.tribe] = count
    state.withdrawnAt[mob.actorId] = elapsed
    content:sendLine(area, willToFightMessageId, entry.displayNameId, count)
    say(area, mob.actorId, entry.withdrawTextId)
    -- Retail prints the claim-release line as the fighter gives up (AWFs4RDjIfA 00:04:50 to 00:05:00).
    content:sendLine(area, bahamut.gameMessage.M32_TARGET_WILL_DISENGAGED_20_SECONDS)
    mob:clearEnmity()
    mob:setAttackable(false)
    if owner.target == mob.actorId then
        player:disengage()
    end

    if count >= 2 then
        local definition = Quest.getByQuestId(questId)
        if definition ~= nil then
            definition:setFlag(player, settledFlags[entry.tribe], true)
        end
    end
end

-- Withdraw once at the floor; Parley-settled tribes stay attackable
-- (Y_rJ4M19Bds 00:12:40).
local function runWithdrawals(state, area, player, owner, mobs, elapsed)
    -- A flag read asserts without the quest; the Prog is 25 or 30 for the whole live run.
    local settled = {}
    local definition = Quest.getByQuestId(questId)
    if definition ~= nil then
        local sequence = definition:getProg(player)
        if sequence == 25 or sequence == 30 then
            for tribe, flag in pairs(settledFlags) do
                settled[tribe] = definition:getFlag(player, flag)
            end
        end
    end

    for i = 1, #mobs do
        local mob = mobs[i]
        local entry = mob ~= nil and state.fighterById[mob.actorId] or nil
        if entry ~= nil and state.withdrawnAt[mob.actorId] == nil and not settled[entry.tribe]
            and bahamut.utils.hasLivePosition(mob) and mob:getHP() <= floorHp then
            withdrawFighter(state, area, player, owner, mob, entry, elapsed)
        end
    end
end

-- She joins the fighter the player attacks, or any fighter engaged near the player, and never
-- targets a shaman.
local assistOptions =
{
    leash = assistLeash,
    range = assistRange,
    ownerTargetFirst = true,
    eligible = function(state, mob, owner)
        return state.fighterById[mob.actorId] ~= nil
            and state.withdrawnAt[mob.actorId] == nil
            and (mob:isEngaged() or owner.target == mob.actorId)
    end,
}

-- The briefing transition runs from the content tick after the waiter parks.
local function runBriefingAdvance(player)
    local definition = Quest.getByQuestId(questId)
    if definition == nil or definition:getProg(player) ~= 25 or not definition:getFlag(player, 'BriefingSeen') then
        return
    end

    local result = definition:transition(player,
        {
            milestone = 'nananoby:briefed',
            prog = { from = 25, to = 30 },
            journal = { phase = 30 },
            cause = 'immediate',
        })
    if result == 'applied' then
        bahamut.quest.refreshENpcs(player:getQuest(questId))
    end
end

local function runSettlement(state, player, elapsed)
    local definition = Quest.getByQuestId(questId)
    if definition == nil or definition:getProg(player) ~= 30 or
        not definition:getFlag(player, 'AmaljaaSettled') or not definition:getFlag(player, 'IxalSettled') then
        state.settledAt = nil
        return
    end

    state.settledAt = state.settledAt or elapsed
    if elapsed - state.settledAt >= settleDelaySeconds then
        content:raiseWithResend(state, 'settledSignalledAt',
            bahamut.instance.outcomes.SimpleContentMan30001.winSignal, elapsed)
    end
end

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local state = content:runOf(area)
    if not state or state.done then return end

    state.tickCount = state.tickCount + 1
    local elapsed = state.tickCount * tickSeconds

    -- A retail knockout releases the duty (YgxMAHU1yB8 00:00:00); area:getPlayers() skips a dead player.
    if starterPlayer:isDead() then
        failDuty(state, area, starterPlayer, false)
        return
    end

    -- A roster entry carries only positions and the attack target; quest state and disengage use starterPlayer.
    local owner = content:firstPlayer(area)

    if not owner then return end

    if elapsed >= dutyLimitSeconds then
        if runExpiry(state, area, starterPlayer) then
            failDuty(state, area, starterPlayer, true)
            return
        end
    else
        content:sendReminders(state, area, elapsed, reminders)
    end

    runBriefingAdvance(starterPlayer)

    local companion = starterPlayer:getActorInInstance(state.companionId)
    if companion == nil or not bahamut.utils.hasLivePosition(companion) or not bahamut.utils.hasLivePosition(owner) then
        -- Pre-apply tick: a content spawn reaches the session on a later tick.
        return
    end

    content:sendEntryLines(state, area, elapsed, entryLines)

    local mobs = area:getMobs()
    runEngageDialogue(state, area, mobs)
    runWithdrawals(state, area, starterPlayer, owner, mobs, elapsed)
    bahamut.ally.assist(state, companion, owner, mobs, assistOptions)
    -- Do not override the engine chase while the companion is engaged.
    if state.companionTarget == nil and not companion:isEngaged() then
        bahamut.ally.follow(companion, owner, companionLeadDistance, runStep)
    end

    runSettlement(state, starterPlayer, elapsed)
end

function content.onAbort(player, contentArea, director)
    local state = content:runOf(contentArea)
    if state and not state.done then
        failDuty(state, contentArea, player, true)
    end
end

return content
