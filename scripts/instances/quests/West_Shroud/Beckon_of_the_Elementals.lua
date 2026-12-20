-----------------------------------
-- Content: SimpleContentMan2g001
-- Quest: Beckon of the Elementals phase 4, zone 153
-- Wiki: https://bahamut.miraheze.org/wiki/Beckon_of_the_Elementals
-- Grinnaux, Handeloup and T'kebbe fight the elemental while O-App-Pesi attunes
-- wards; the player supports and cannot target the allies.
-----------------------------------

local contentName = 'SimpleContentMan2g001'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local text = bahamut.questText.beckonOfTheElementals
local questId = bahamut.quest.mainScenario.BECKON_OF_THE_ELEMENTALS
local questActorId = bahamut.actorId.QUEST_MASK + questId

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60
local afterWinGraceSeconds = 15 * 60
-- NeC2LU4fqQ8: the party engaged at 05:44 and the first aspect landed at 06:09.
local firstAspectSeconds = 25
-- NeC2LU4fqQ8: earth at 06:09, wind at 06:41.
local aspectIntervalSeconds = 32
-- Three strikes land per aspect window, so an unwarded ally falls in about 130 s.
local aspectStrikeIntervalSeconds = 8
local aspectStrikeDamage = 120
-- The adventurer takes a lighter chip than an ally on each unwarded beat,
-- a calibration: no capture reads the affliction tick.
local aspectPlayerStrikeDamage = 30
-- Retail asks the ward at O-App-Pesi's side: NeC2LU4fqQ8 has him call the player
-- to him, so a request waits for talk range. The radius itself is calibration.
local wardApproachYalms = 4.0
-- The call recurs while the ward goes unanswered; NeC2LU4fqQ8 reads it at 06:14,
-- 06:19, 06:26, 06:31 and 06:36, OCR samples of one banner rather than distinct
-- sends, so the repeat rate is calibration.
local wardCallRepeatSeconds = 15
-- An unanswered ward menu expires so the next aspect change can ask again.
local wardRequestTimeoutSeconds = 60
-- Wiki: "A fallen ally is replaced by a new one shortly."
local allyReplacementDelaySeconds = 10
-- Aspect ids match the WardElement CharVar the ward menu writes: the
-- processEventTrial001 choices are 1 wind, 2 earth, 3 water (quest texts 271-273).
local aspect = { wind = 1, earth = 2, water = 3 }
local aspectOrder = { aspect.earth, aspect.wind, aspect.water }
local aspectNames = { [aspect.wind] = 'wind', [aspect.earth] = 'earth', [aspect.water] = 'water' }

-- Choke on Handeloup under the wind aspect at XlTO66pe38s 02:15; the 1.0
-- elemental afflictions. Battle NPCs cannot hold a status, so only the
-- adventurer wears the icon.
local aspectAffliction =
{
    [aspect.earth] = bahamut.statusEffect.RASP,
    [aspect.wind] = bahamut.statusEffect.CHOKE,
    [aspect.water] = bahamut.statusEffect.DROWN,
}

-- Each slot holds one ally and the reserve that replaces it; a second spawn of a
-- live slot id would list that actor twice in getAllies(), so replacements have
-- their own spawn rows.
local allySlots =
{
    { live = bahamut.battleNpcSpawn.WEST_SHROUD.GRINNAUX_1,  reserve = bahamut.battleNpcSpawn.WEST_SHROUD.GRINNAUX_2 },
    { live = bahamut.battleNpcSpawn.WEST_SHROUD.HANDELOUP_1, reserve = bahamut.battleNpcSpawn.WEST_SHROUD.HANDELOUP_2 },
    { live = bahamut.battleNpcSpawn.WEST_SHROUD.TKEBBE_1,    reserve = bahamut.battleNpcSpawn.WEST_SHROUD.TKEBBE_2 },
}
local enemySpawnId = bahamut.battleNpcSpawn.WEST_SHROUD.SPIRIT_OF_THE_WOOD_1

-- O-App-Pesi's post, spawn 153007 in data/zones/west_shroud/mobs.yaml; the
-- proximity test falls back to it until his ally roster entry carries a position.
local oAppPesiPost = { x = -2013.375, y = -11.986, z = -926.686, rot = -2.953 }
local publicEject = { x = 220.416, y = 10.750, z = -1248.641, rot = -0.061 }

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        tickCount = 0,
        bannerShown = false,
        spiritId = nil,
        oAppPesiId = nil,
        sawSpirit = false,
        engagedAnnounced = false,
        aspectIndex = 0,
        currentAspect = 0,
        afflicted = false,
        nextAspectSeconds = nil,
        nextStrikeSeconds = nil,
        wardSerial = 0,
        wardArmedSeconds = nil,
        wardLastCallSeconds = nil,
        wardRequestedSeconds = nil,
        slots = {},
        wonAt = nil,
    }
    content:begin(contentArea, state)

    local allies = {}
    for i = 1, #allySlots do
        allies[i] = getWorldManager().spawnBattleNpcById(allySlots[i].live, contentArea)
        state.slots[i] =
        {
            actorId = allies[i].actorId,
            reserveUsed = false,
            downAtSeconds = nil,
            reserveSpawnedAtSeconds = nil,
        }
    end

    local spirit = getWorldManager().spawnBattleNpcById(enemySpawnId, contentArea)
    state.spiritId = spirit.actorId
    -- Retail lists O-App-Pesi as a Friendly party member for the whole fight
    -- (NeC2LU4fqQ8 05:29-07:01), so he is an ally battle NPC, not a content actor.
    local oAppPesi = getWorldManager().spawnBattleNpcById(bahamut.battleNpcSpawn.WEST_SHROUD.O_APP_PESI_1, contentArea)
    -- A database without spawn row 153007 still runs the fight: with WardNpc 0 the
    -- waiter answers each ward request itself instead of opening the menu.
    state.oAppPesiId = oAppPesi and oAppPesi.actorId or nil

    -- The ward channel is character state and outlives a failed run, so a
    -- retry must not inherit the previous attempt's element or answer serial.
    local definition = Quest.getByQuestId(questId)
    if definition ~= nil then
        definition:setCharVar(starterPlayer, 'WardElement', 0)
        definition:setCharVar(starterPlayer, 'WardRequest', 0)
        definition:setCharVar(starterPlayer, 'WardAnswer', 0)
        definition:setCharVar(starterPlayer, 'WardNpc', state.oAppPesiId or 0)
    end

    -- Battle stance for the elemental and the three archers. O-App-Pesi never
    -- attacks in retail (NeC2LU4fqQ8, XlTO66pe38s), so he keeps the civilian idle.
    spirit:changeState(2)
    for i = 1, #allies do
        allies[i]:changeState(2)
    end

    if oAppPesi ~= nil then
        oAppPesi:changeState(0)
    end

    -- The player cannot fall in this engine; the floor keeps a losing player
    -- standing while the allies resolve the fight.
    starterPlayer:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)
    for i = 1, #allies do
        starterPlayer.currentParty:addMember(allies[i].actorId)
    end

    if oAppPesi ~= nil then
        starterPlayer.currentParty:addMember(oAppPesi.actorId)
    end

    director:addMember(starterPlayer)
    director:addMember(director)
    for i = 1, #allies do
        director:addMember(allies[i])
    end

    director:addMember(spirit)
    if oAppPesi ~= nil then
        director:addMember(oAppPesi)
    end
end

local function say(area, textId)
    area:sendGameMessage(questActorId, textId, bahamut.messageType.SYSTEM)
end

local function failDuty(state, area, starterPlayer)
    state.done = true
    state.wonAt = nil
    content:sendLine(area, bahamut.gameMessage.UNBOUND_FROM_DUTY)
    starterPlayer:setHP(starterPlayer:getMaxHP())
    area:contentFinished()
    getWorldManager():changeZone(starterPlayer, nil, 0, 15, publicEject.x, publicEject.y, publicEject.z, publicEject.rot, bahamut.zone.GRIDANIA_206)
end

local function wardCall(state, starterPlayer, elapsed)
    -- Text 266 is ", pray come to me!" -- name-prefixed, and the display sheet
    -- carries no player name to substitute, so the whole line is a literal.
    starterPlayer:sendMessage(bahamut.messageType.SYSTEM, '',
        starterPlayer:getName() .. ', pray come to me!')
    state.wardLastCallSeconds = elapsed
end

-- The aspect rotates earth, wind, water (XlTO66pe38s reads the same order).
-- Only the announcement is real: no engine path changes an actor's element,
-- so the aspect means the chip damage below, cancelled while the matching
-- ward is up.
local function advanceAspect(state, area, starterPlayer, elapsed)
    state.aspectIndex = (state.aspectIndex % #aspectOrder) + 1
    state.currentAspect = aspectOrder[state.aspectIndex]
    state.nextAspectSeconds = elapsed + aspectIntervalSeconds
    state.nextStrikeSeconds = elapsed + aspectStrikeIntervalSeconds
    state.afflicted = false
    -- No game message id names an element, so this line is a literal.
    starterPlayer:sendMessage(bahamut.messageType.SYSTEM, '',
        "The elemental's aspect changes to " .. aspectNames[state.currentAspect] .. '.')
    say(area, text.ELEMENTALS_ASPECT_HAS_CHANGED)
    wardCall(state, starterPlayer, elapsed)
end

-- The ward menu is server-pushed: the content hook cannot yield, so it raises a
-- serial and signals the director waiter, which owns the client event.
local function requestWard(state, starterPlayer, elapsed)
    local definition = Quest.getByQuestId(questId)
    -- A reloaded quest tree can leave the definition unregistered for a tick; the
    -- ward beat is then skipped rather than the run erroring out.
    if definition == nil then
        return
    end

    state.wardSerial = state.wardSerial + 1
    state.wardRequestedSeconds = elapsed
    -- onCreate's WardNpc write is skipped while the definition is unregistered,
    -- so the channel is re-asserted on every request the waiter reads.
    definition:setCharVar(starterPlayer, 'WardNpc', state.oAppPesiId or 0)
    definition:setCharVar(starterPlayer, 'WardRequest', state.wardSerial)
    sendSignal('wardRequest')
end

-- The approach test reads O-App-Pesi's roster position and falls back to his
-- spawn row while that entry carries none.
local function nearWardNpc(owner, wardNpc)
    if not bahamut.utils.hasLivePosition(owner) then
        return false
    end

    local x, z = oAppPesiPost.x, oAppPesiPost.z
    if bahamut.utils.hasLivePosition(wardNpc) then
        x, z = wardNpc.positionX, wardNpc.positionZ
    end

    return bahamut.utils.horizontalDistance(owner.positionX, owner.positionZ, x, z) <= wardApproachYalms
end

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local owner = content:firstPlayer(area)
    local mobs = area:getMobs()
    local allies = area:getAllies()

    if not owner then return end

    local state = content:runOf(area)
    if not state then return end

    local worldMasterId = getWorldMaster().actorId

    state.tickCount = state.tickCount + 1
    local elapsed = state.tickCount * tickSeconds

    if state.done then
        if state.wonAt ~= nil then
            if elapsed - state.wonAt >= afterWinGraceSeconds then
                failDuty(state, area, starterPlayer)
            else
                -- A win raised while the ward menu holds the waiter on a client event is
                -- stashed and then dropped by that branch's endEvent.
                content:raiseWithResend(state, 'wonAt', 'spiritOfTheWoodDefeated', elapsed)
            end
        end

        return
    end

    if elapsed >= dutyLimitSeconds then
        failDuty(state, area, starterPlayer)
        return
    end

    -- No capture reaches 10 minutes, so the reminder thresholds are calibration.
    content:sendReminders(state, area, elapsed)

    local spirit = nil
    for i = 1, #mobs do
        local mob = mobs[i]
        if mob and mob.actorId == state.spiritId then
            spirit = mob
        end
    end

    local liveById = {}
    local wardNpc = nil
    for i = 1, #allies do
        local ally = allies[i]
        if ally then
            liveById[ally.actorId] = ally
            if state.oAppPesiId ~= nil and ally.actorId == state.oAppPesiId then
                wardNpc = ally
            end
        end
    end

    local liveAllies = {}
    for i = 1, #state.slots do
        local ally = liveById[state.slots[i].actorId]
        if ally then
            liveAllies[#liveAllies + 1] = ally
        end
    end

    -- First-sighting latch: the banner is the last system line before combat in
    -- the retail capture (NeC2LU4fqQ8 05:29 then 05:34), so nothing else goes
    -- out on this tick.
    if not state.bannerShown then
        if spirit == nil or #liveAllies < #state.slots then
            return
        end

        state.bannerShown = true
        state.sawSpirit = true
        content:sendLine(area, bahamut.gameMessage.BOUND_BY_DUTY)
        content:sendLine(area, bahamut.gameMessage.TIME_REMAINING, dutyLimitMinutes)
        return
    end

    if spirit == nil then
        if state.sawSpirit then
            area:sendGameMessageLocalizedDisplayName(
                worldMasterId, bahamut.gameMessage.MOB_DEFEATED, bahamut.messageType.SYSTEM,
                bahamut.displayName.SPIRIT_OF_THE_WOOD)
            state.done = true
            content:raiseWithResend(state, 'wonAt', 'spiritOfTheWoodDefeated', elapsed)
        end

        return
    end

    -- The 30-point enmity seed decays by 1 a second, so re-seed anyone who dropped out.
    for i = 1, #liveAllies do
        if not liveAllies[i]:isEngaged() then
            bahamut.ally.engageTarget(liveAllies[i], spirit)
        end
    end

    if #liveAllies > 0 and not spirit:isEngaged() then
        bahamut.ally.engageTarget(spirit, liveAllies[1])
    end

    if not state.engagedAnnounced and #liveAllies > 0 then
        state.engagedAnnounced = true
        state.nextAspectSeconds = elapsed + firstAspectSeconds
        area:sendGameMessageLocalizedDisplayName(
            worldMasterId, bahamut.gameMessage.MOB_ENGAGED, bahamut.messageType.SYSTEM,
            bahamut.displayName.SPIRIT_OF_THE_WOOD)
    end

    if state.nextAspectSeconds ~= nil and elapsed >= state.nextAspectSeconds then
        advanceAspect(state, area, starterPlayer, elapsed)
        -- A request already armed or pending keeps its serial; the new aspect
        -- only changes which element answers it.
        if state.wardArmedSeconds == nil and state.wardRequestedSeconds == nil then
            state.wardArmedSeconds = elapsed
        end
    end

    -- An armed request signals only at O-App-Pesi's side; unapproached, it
    -- repeats his call and then lapses so the next aspect can ask again.
    if state.wardArmedSeconds ~= nil then
        if nearWardNpc(owner, wardNpc) then
            state.wardArmedSeconds = nil
            requestWard(state, starterPlayer, elapsed)
        elseif (elapsed - state.wardArmedSeconds) >= wardRequestTimeoutSeconds then
            state.wardArmedSeconds = nil
        elseif state.wardLastCallSeconds == nil
            or (elapsed - state.wardLastCallSeconds) >= wardCallRepeatSeconds then
            wardCall(state, starterPlayer, elapsed)
        end
    end

    local definition = Quest.getByQuestId(questId)
    local wardElement = 0
    if definition ~= nil then
        wardElement = definition:getCharVar(starterPlayer, 'WardElement') or 0
        if state.wardRequestedSeconds ~= nil then
            local answered = definition:getCharVar(starterPlayer, 'WardAnswer') or 0
            if answered == state.wardSerial
                or (elapsed - state.wardRequestedSeconds) >= wardRequestTimeoutSeconds then
                state.wardRequestedSeconds = nil
            end
        end
    end

    if state.currentAspect ~= 0 and state.nextStrikeSeconds ~= nil and elapsed >= state.nextStrikeSeconds then
        state.nextStrikeSeconds = elapsed + aspectStrikeIntervalSeconds
        if wardElement ~= state.currentAspect then
            for i = 1, #liveAllies do
                local ally = liveAllies[i]
                local hp = ally:getHP()
                if hp <= aspectStrikeDamage then
                    -- setHP(0) is the kill path; despawnActor removes an owned
                    -- content monster without a kill, which this strike does not want.
                    ally:setHP(0)
                else
                    ally:setHP(hp - aspectStrikeDamage)
                end
            end

            starterPlayer:setHP(math.max(1, starterPlayer:getHP() - aspectPlayerStrikeDamage))
            if not state.afflicted then
                state.afflicted = true
                -- addStatusEffect(effectId, tier, power, duration s, tick s), the GM addeffect
                -- order; the affliction wears off with the aspect window.
                starterPlayer:addStatusEffect(aspectAffliction[state.currentAspect], 1, 0,
                    math.max(1, math.floor(state.nextAspectSeconds - elapsed)), 0)
            end
        end
    end

    for i = 1, #state.slots do
        local slot = state.slots[i]
        if liveById[slot.actorId] ~= nil then
            slot.downAtSeconds = nil
        elseif not slot.reserveUsed then
            if slot.downAtSeconds == nil then
                slot.downAtSeconds = elapsed
            elseif (elapsed - slot.downAtSeconds) >= allyReplacementDelaySeconds then
                local replacement = getWorldManager().spawnBattleNpcById(allySlots[i].reserve, area)
                slot.actorId = replacement.actorId
                slot.reserveUsed = true
                slot.downAtSeconds = nil
                slot.reserveSpawnedAtSeconds = elapsed
                replacement:changeState(2)
                local contentDirector = area:getContentDirector()
                if contentDirector ~= nil then
                    contentDirector:addMember(replacement)
                end

                starterPlayer.currentParty:addMember(replacement.actorId)
                -- A fresh spawn handle carries no engage; the re-seed above
                -- takes the replacement onto the spirit on the next tick.
            end
        end
    end

    -- A seat is still in play while its ally is live, its reserve is unused, or
    -- a reserve spawned this tick has not yet reached the roster read above.
    local seatsInPlay = 0
    for i = 1, #state.slots do
        local slot = state.slots[i]
        if liveById[slot.actorId] ~= nil
            or not slot.reserveUsed
            or (slot.reserveSpawnedAtSeconds ~= nil
                and (elapsed - slot.reserveSpawnedAtSeconds) <= allyReplacementDelaySeconds) then
            seatsInPlay = seatsInPlay + 1
        end
    end

    if seatsInPlay == 0 then
        content:sendLine(area, bahamut.gameMessage.M51_PARTY_DEFEATED_DUTY_WILL_NOW)
        failDuty(state, area, starterPlayer)
        return
    end
end

function content.onAbort(player, contentArea, director)
    local state = content:runOf(contentArea)
    if state and not state.done then
        failDuty(state, contentArea, player)
    end
end

return content
