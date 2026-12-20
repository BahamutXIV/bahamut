-----------------------------------
-- Spec: Pugilist class quests
-----------------------------------

-- A --file filter that names only this spec skips the framework files.
if not (bahamut and bahamut.test and bahamut.test.walkthrough) then
    dofile('scripts/tests/helpers/walkthrough.lua')
end

if not (bahamut and bahamut.test and bahamut.test.msq and bahamut.test.msq.loadFixtureScript) then
    dofile('scripts/tests/helpers/msq_sandbox.lua')
end

if not (bahamut and bahamut.test and bahamut.test.content and bahamut.test.content.load) then
    dofile('scripts/tests/helpers/content_sandbox.lua')
end

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/class_name.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/quest_graphic.lua')
dofile('scripts/enum/journal_marker.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/npc_linkshell.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/actor_id.lua')
dofile('scripts/enum/actor_state.lua')
dofile('scripts/enum/battle_npc_spawn.lua')
dofile('scripts/data/instance_routes.lua')
dofile('scripts/globals/interaction/quest_items.lua')

-- World master lines ride 0x0166 to 0x0168 with the text id at payload offset 0x04.
local messageOpcodes = { [0x0166] = true, [0x0167] = true, [0x0168] = true }
local contentAreaType = 1

local function newWalk(zoneId, level, opts)
    opts = opts or {}
    local p = bahamut.test.walkthrough.start(
        {
            zoneId = zoneId,
            mainSkill = bahamut.classId.PUG,
            level = level,
            quests = opts.quests or {},
            completed = opts.completed or {},
            privateArea = opts.privateArea,
            privateAreaType = opts.privateAreaType,
            gmLevel = 3,
        })
    return p
end

local function actorIn(p, zoneId, uniqueId)
    local actorId = p.app:scriptActorId(zoneId, uniqueId)
    assert(actorId ~= 0, uniqueId .. ' should resolve from the production spawn rows')
    return actorId
end

local function talkTo(p, zoneId, uniqueId)
    return p:trigger(actorIn(p, zoneId, uniqueId), 'talkDefault', 'talk'):expectSucceeded()
end

local function progOf(p, questId)
    return p.player:getCharVar('Quest[' .. questId .. ']Prog')
end

-- Answers the switchEvent topic list with (nav 0, row): two int32 Lua params,
-- the second the 1-based row.
local function chooseTopicRow(p, row)
    p.last = p.player:updateEvent(nil, nil, { 0x00, 0, 0, 0, 0, 0x00, 0, 0, 0, row })
    return p
end

local function seedProg(p, questId, prog)
    p.player:seedCharVar('Quest[' .. questId .. ']Prog', prog)
end

local function gameMessageCount(p, textId)
    local count = 0
    local sends = p.last and p.last.clientSends or {}
    for index = 1, #sends do
        local packet = sends[index]
        if messageOpcodes[packet.opcode] and packet.payload[5] + packet.payload[6] * 0x100 == textId then
            count = count + 1
        end
    end

    return count
end

-- A content member's actor id: the zone's content band plus spawn id % 1000.
local function contentActorId(zoneId, spawnId)
    return 1073741824 + (zoneId * 524288) + 0x40000 + (spawnId % 1000)
end

local function assertSpawned(p, actorId, label)
    local spawned = false
    for index = 1, #p.last.zoneInClientSends do
        local packet = p.last.zoneInClientSends[index]
        spawned = spawned or (packet.opcode == 0x00CA and packet.sourceId == actorId)
    end

    assert(spawned, 'the zone-in must spawn ' .. label .. ' with 0x00CA')
end

-- Mock-driven checks of one duty script across abandonment, re-adding and its own failures.
local function describeDutyRun(spec)
    describe(spec.name .. ' content script', function()
        local starterId = 0x100
        local masterId = 0x5FF80001

        local function load()
            local rec = { ops = {} }
            local spawned = 0
            local worldManager = {}
            worldManager.spawnBattleNpcById = function(spawnId, area)
                spawned = spawned + 1
                local mob = { actorId = 0x4F000000 + spawned, spawnId = spawnId }
                mob.changeState = function() end
                area.mobs[#area.mobs + 1] = mob
                return mob
            end
            local function eject()
                rec.ops[#rec.ops + 1] = { tag = 'eject' }
            end
            worldManager.warpToPublicArea = eject
            worldManager.changeZone = eject

            local env = setmetatable(
                {
                    getWorldManager = function() return worldManager end,
                    getWorldMaster = function() return { actorId = masterId } end,
                    sendSignal = function(name)
                        rec.ops[#rec.ops + 1] = { tag = 'signal', name = name }
                    end,
                    bahamut = setmetatable(
                        {
                            ally = { engageTarget = function() end },
                        }, { __index = bahamut }),
                }, { __index = _G })

            local chunk, err = loadfile(spec.path)
            assert(chunk, 'failed to loadfile ' .. spec.path .. ': ' .. tostring(err))
            setfenv(chunk, env)
            bahamut.test.content.load(env)
            local content = chunk()

            local starter = { actorId = starterId, dead = false, privateArea = nil }
            starter.currentParty = { addMember = function() end }
            starter.isDead = function(self) return self.dead end
            starter.getPrivateArea = function(self) return self.privateArea end
            -- The quest handle goes invalid on abandonment; a re-add makes a new one.
            local function newRun()
                local run = { valid = true }
                run.isValid = function(self) return self.valid end
                return run
            end

            starter.run = newRun()
            starter.getQuest = function(self, id)
                return id == spec.questId and self.run.valid and self.run or nil
            end
            starter.readd = function(self) self.run = newRun() end

            local director = { addMember = function() end, startContentGroup = function() end }
            local area = { contentAreaId = 1, runId = 1, players = { starter }, mobs = {} }
            area.getPlayers = function(self)
                local index = 0
                return function()
                    index = index + 1
                    return self.players[index]
                end
            end
            area.getMobs = function(self) return self.mobs end
            area.getContentDirector = function() return director end
            area.sendGameMessage = function(_, _, id)
                rec.ops[#rec.ops + 1] = { tag = 'msg', id = id }
            end
            area.setQuestPhase = function(_, questActorId, phase)
                rec.ops[#rec.ops + 1] = { tag = 'phase', questActorId = questActorId, phase = phase }
            end
            area.contentFinished = function()
                rec.ops[#rec.ops + 1] = { tag = 'finished' }
            end

            content.onCreate(starter, area, director)
            starter.privateArea = { name = spec.content, type = 0, instance = 1 }
            return
            {
                rec = rec,
                area = area,
                starter = starter,
                director = director,
                content = content,
                tick = function(count)
                    for _ = 1, count or 1 do
                        content.onUpdate(starter, area)
                    end
                end,
            }
        end

        local function opsTagged(rec, tag)
            local found = {}
            for _, op in ipairs(rec.ops) do
                if op.tag == tag then
                    found[#found + 1] = op
                end
            end

            return found
        end

        it('restores the duty step once on a knockout', function()
            local w = load()
            w.tick()
            w.starter.dead = true
            w.tick(3)
            local phases = opsTagged(w.rec, 'phase')
            assert(#phases == 1 and phases[1].phase == spec.retryPhase and
                phases[1].questActorId == bahamut.actorId.QUEST_MASK + spec.questId,
                'a failure restores the duty step once')
            assert(#opsTagged(w.rec, 'finished') == 1 and #opsTagged(w.rec, 'eject') == 0)
        end)

        it('tears down without a phase write when the quest was abandoned', function()
            local w = load()
            w.tick(2)
            w.starter.run.valid = false
            w.content.onAbort(w.starter, w.area, w.director)
            assert(#opsTagged(w.rec, 'phase') == 0, 'an abandoned quest has no phase to restore')
            assert(#opsTagged(w.rec, 'finished') == 1 and #opsTagged(w.rec, 'eject') == 1)
        end)

        it('closes itself without a phase write once the quest is abandoned', function()
            local w = load()
            w.tick(2)
            w.starter.run.valid = false
            w.tick(10)
            assert(#opsTagged(w.rec, 'phase') == 0, 'an abandoned quest has no phase to restore')
            assert(#opsTagged(w.rec, 'finished') == 1 and #opsTagged(w.rec, 'eject') == 1)
            assert(#opsTagged(w.rec, 'signal') == 0, 'no win is raised for an abandoned quest')
        end)

        it('leaves a run re-added before the next update untouched', function()
            local w = load()
            w.tick(2)
            w.starter.run.valid = false
            w.starter:readd()
            w.tick(2)
            assert(#opsTagged(w.rec, 'phase') == 0, 'the replacement run keeps its own phase')
            assert(#opsTagged(w.rec, 'finished') == 1 and #opsTagged(w.rec, 'signal') == 0)
        end)

        if spec.confirmsKill then
            -- Leaves the roster the way a defeated or a despawned enemy does, then answers lookups.
            local function removeEnemies(w, hpOf)
                local gone = {}
                for _, mob in ipairs(w.area.mobs) do
                    mob.getHP = function() return hpOf(mob) end
                    gone[mob.actorId] = mob
                end

                w.area.mobs = {}
                w.starter.getActorInInstance = function(_, actorId) return gone[actorId] end
            end

            it('does not read a living enemy that left the area as a win', function()
                local w = load()
                w.tick(2)
                removeEnemies(w, function() return 100 end)
                w.tick(10)
                assert(#opsTagged(w.rec, 'signal') == 0, 'removal alone is no victory')
                assert(#opsTagged(w.rec, 'finished') == 0 and #opsTagged(w.rec, 'phase') == 0)
            end)

            it('does not read an enemy that cannot be found as a win', function()
                local w = load()
                w.tick(2)
                removeEnemies(w, function() return 0 end)
                w.starter.getActorInInstance = function() return nil end
                w.tick(10)
                assert(#opsTagged(w.rec, 'signal') == 0, 'an unknown enemy is no victory')
            end)

            it('raises the win once every enemy is confirmed at zero HP', function()
                local w = load()
                w.tick(2)
                removeEnemies(w, function() return 0 end)
                w.tick(6)
                assert(#opsTagged(w.rec, 'signal') >= 1, 'a confirmed defeat raises the win')
                assert(#opsTagged(w.rec, 'phase') == 0 and #opsTagged(w.rec, 'finished') == 0)
            end)

            it('raises the win for an enemy felled before the first update', function()
                local w = load()
                removeEnemies(w, function() return 0 end)
                w.tick(6)
                assert(#opsTagged(w.rec, 'signal') >= 1, 'a defeat before the first update still wins')
                assert(#opsTagged(w.rec, 'phase') == 0 and #opsTagged(w.rec, 'finished') == 0)
            end)
        end
    end)
end

local function chat(p, text)
    p.last = p.player:sendChat(text)
    p:expectSucceeded()
end

-- An off-class talk gets the actor's normal reply, which is answered so it
-- cannot park ahead of the next talk.
local function talkOffClass(p, zoneId, uniqueId, heldEvent)
    talkTo(p, zoneId, uniqueId):expectNoDelegatedEvent(heldEvent)
    local sends = p.last.clientSends
    for index = 1, #sends do
        if sends[index].opcode == 0x131 then
            return
        end
    end

    p:advanceEvent():expectSucceeded():expectEnd()
end

describe('Here There Be Pirates walkthrough', function()
    local questId = bahamut.quest.class.pugilist.HERE_THERE_BE_PIRATES
    local questPath = 'scripts/quests/class/pgl/02_Here_There_Be_Pirates.lua'
    local directorPath = 'Quest/QuestDirectorPgl30001'
    local contentName = 'SimpleContentPgl30001'
    local winSignal = 'pgl300DeckhandsDefeated'
    local prerequisite = { bahamut.quest.class.pugilist.THE_HOUSE_ALWAYS_WINS }

    local function start(zoneId, prog, level, completed)
        local p = newWalk(zoneId, level or 30,
            {
                quests = prog ~= nil and { { id = questId, phase = prog } } or {},
                completed = completed or prerequisite,
            })
        if prog ~= nil then
            seedProg(p, questId, prog)
        end

        return p
    end

    local function assertProg(p, prog)
        p:assertPhase(questId, prog)
        assert(progOf(p, questId) == prog, 'expected Prog ' .. prog .. ', got ' .. tostring(progOf(p, questId)))
    end

    it('declares the rewards, the boarding and the markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 3420 and reward.gil == 30000)
        assert(quest.rewards['waekbyrt:met'].npcLinkshells[1] == bahamut.npcLinkshell.PLATINUM_MIRAGE)
        assert(quest.phases[30].markers[1] == bahamut.journalMarker.hereThereBePirates.OBJECTIVE)
        assert(quest.phases[90].markers[1] == bahamut.journalMarker.hereThereBePirates.GAGARUNA)
        local area = quest.contentAreas.kraken
        assert(area.content == contentName and area.actor == 'Pgl30001' and
            area.contentZoneId == bahamut.zone.LIMSA_LOMINSA_230)
        assert(bahamut.instance.lookup[contentName] == 'Limsa_Lominsa/Here_There_Be_Pirates')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
    end)

    it('accepts at Gagaruna after The House Always Wins', function()
        local p = start(bahamut.zone.ULDAH, nil)
        talkTo(p, bahamut.zone.ULDAH, 'Gagaruna'):expectDelegatedEvent('processEventGagarunaStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId)
        assertProg(p, 0)
        p:assertQuestEnpc(questId, bahamut.enpcClass.WAEKBYRT, bahamut.questIcon.MAP)
    end)

    it('does not offer below level 30', function()
        local p = start(bahamut.zone.ULDAH, nil, 29)
        talkTo(p, bahamut.zone.ULDAH, 'Gagaruna'):expectNoDelegatedEvent('processEventGagarunaStart')
        p:assertNoQuest(questId)
    end)

    it('takes the key from Mytesyn after Waekbyrt', function()
        local p = start(bahamut.zone.LIMSA_LOMINSA_230, 0)
        talkTo(p, bahamut.zone.LIMSA_LOMINSA_230, 'Waekbyrt'):expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded()
        assertProg(p, 20)

        p.player:gotoZone(bahamut.zone.LIMSA_LOMINSA)
        talkTo(p, bahamut.zone.LIMSA_LOMINSA, 'Mytesyn'):expectDelegatedEvent('processEvent025')
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 1, 'the Kraken key is announced once')
        assertProg(p, 30)
    end)

    it('boards the Kraken, defeats the deckhands and returns to Mytesyn at Prog 40', function()
        local p = start(bahamut.zone.LIMSA_LOMINSA, 30)
        talkTo(p, bahamut.zone.LIMSA_LOMINSA, 'Mytesyn'):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEvent030')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.LIMSA_LOMINSA_230):assertPrivateArea(contentName, contentAreaType)
        for n = 1, 5 do
            assertSpawned(p, contentActorId(bahamut.zone.LIMSA_LOMINSA_230,
                bahamut.battleNpcSpawn.LIMSA_LOMINSA_230['KRAKEN_DECKHAND_' .. n]), 'Kraken deckhand ' .. n)
        end

        local directorId = p:findDirector(directorPath)
        assert(directorId ~= 0, 'the boarding director should be the content area\'s own')
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p.last = p.player:updateEvent(directorId, 5)
        p:assertWaitSignal(winSignal)
        p:driveSignal(winSignal)
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 1, 'the win sends one unbind line')
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 1, 'the mold is announced once')
        assertProg(p, 40)
        p:assertZone(bahamut.zone.LIMSA_LOMINSA):assertPublicArea()
    end)

    it('holds the reward while another class is active and pays once as a Pugilist again', function()
        local p = start(bahamut.zone.ULDAH, 90)

        chat(p, '!setjob fisher')
        talkOffClass(p, bahamut.zone.ULDAH, 'Gagaruna', 'processEvent090')
        assertProg(p, 90)
        p:assertHasQuest(questId)

        chat(p, '!setjob pugilist')
        talkTo(p, bahamut.zone.ULDAH, 'Gagaruna'):expectDelegatedEvent('processEvent090')
        p:advanceEvent():expectSucceeded()
        p:assertNoQuest(questId)
    end)

    it('keeps an Echo open when its ask is declined', function()
        local p = start(bahamut.zone.ULDAH, 60)
        talkTo(p, bahamut.zone.ULDAH, 'Melisie'):expectDelegatedEvent('processEvent070')
        p:advanceEvent(2):expectSucceeded()
        p:assertNamedFlag(questId, 'MelisieHeard', false)
        assertProg(p, 60)
    end)
end)

describe('Two Sides to Every Chip walkthrough', function()
    local questId = bahamut.quest.class.pugilist.TWO_SIDES_TO_EVERY_CHIP
    local questPath = 'scripts/quests/class/pgl/03_Two_Sides_to_Every_Chip.lua'
    local contentName = 'SimpleContentPgl30601'
    local winSignal = 'pgl306AlmstakersDefeated'
    local prerequisite = { bahamut.quest.class.pugilist.HERE_THERE_BE_PIRATES }

    local function start(zoneId, prog, level, completed)
        local p = newWalk(zoneId, level or 36,
            {
                quests = prog ~= nil and { { id = questId, phase = prog } } or {},
                completed = completed or prerequisite,
            })
        if prog ~= nil then
            seedProg(p, questId, prog)
        end

        return p
    end

    local function assertProg(p, prog)
        p:assertPhase(questId, prog)
        assert(progOf(p, questId) == prog, 'expected Prog ' .. prog .. ', got ' .. tostring(progOf(p, questId)))
    end

    it('declares the rewards, the ambush and the markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 4720 and reward.gil == 36000)
        assert(quest.phases[40].markers[1] == bahamut.journalMarker.twoSidesToEveryChip.OBJECTIVE2)
        assert(quest.phases[40].enpcs[1].push == true and quest.phases[40].enpcs[1].icon == bahamut.questIcon.HIDE)
        local area = quest.contentAreas.ambush
        assert(area.content == contentName and area.actor == 'Pgl30601' and
            area.contentZoneId == bahamut.zone.WESTERN_THANALAN)
        assert(bahamut.instance.lookup[contentName] == 'Western_Thanalan/Two_Sides_to_Every_Chip')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
    end)

    it('does not offer before Here There Be Pirates', function()
        local p = start(bahamut.zone.ULDAH, nil, 36, { bahamut.quest.class.pugilist.THE_HOUSE_ALWAYS_WINS })
        talkTo(p, bahamut.zone.ULDAH, 'Gagaruna'):expectDelegatedEvent('processEventGagarunaStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(bahamut.quest.class.pugilist.HERE_THERE_BE_PIRATES):assertNoQuest(questId)
    end)

    it('closes at Titinin and Gagaruna', function()
        local p = start(bahamut.zone.ULDAH, 50)
        talkTo(p, bahamut.zone.ULDAH, 'Titinin'):expectDelegatedEvent('processEvent060')
        p:advanceEvent():expectSucceeded()
        assertProg(p, 60)

        talkTo(p, bahamut.zone.ULDAH, 'Gagaruna'):expectDelegatedEvent('processEvent070')
        p:advanceEvent():expectSucceeded()
        assertProg(p, 70)

        talkTo(p, bahamut.zone.ULDAH, 'Gagaruna'):expectDelegatedEvent('processEvent080')
        p:advanceEvent():expectSucceeded()
        assertProg(p, 80)
        p:assertQuestEnpc(questId, bahamut.enpcClass.GAGARUNA, bahamut.questIcon.PLATE)

        talkTo(p, bahamut.zone.ULDAH, 'Gagaruna'):expectDelegatedEvent('processEvent090')
        p:advanceEvent():expectSucceeded()
        p:assertNoQuest(questId)
    end)
end)

describe('The House Always Wins walkthrough', function()
    local questId = bahamut.quest.class.pugilist.THE_HOUSE_ALWAYS_WINS
    local questPath = 'scripts/quests/class/pgl/01_The_House_Always_Wins.lua'
    local directorPath = 'Quest/QuestDirectorPgl20002'
    local contentName = 'SimpleContentPgl20002'
    local winSignal = 'pgl200GladiatorDefeated'
    local hallName = 'PrivateAreaMasterPast'
    local hallType = 9
    local city = bahamut.zone.ULDAH_209
    local gladiatorId = contentActorId(city, 209004)

    local function start(prog, inHall, zoneId)
        local p = newWalk(zoneId or city, 10,
            {
                quests = { { id = questId, phase = prog } },
                privateArea = inHall and hallName or nil,
                privateAreaType = inHall and hallType or nil,
            })
        seedProg(p, questId, prog)
        return p
    end

    local function assertProg(p, prog)
        p:assertPhase(questId, prog)
        assert(progOf(p, questId) == prog, 'expected Prog ' .. prog .. ', got ' .. tostring(progOf(p, questId)))
    end

    local function hallActor(p, uniqueId)
        local actorId = p.app:scriptActorId(city, uniqueId, hallName, hallType)
        assert(actorId ~= 0, uniqueId .. ' should resolve from the production spawn rows')
        return actorId
    end

    local function pushCoin(p, coin)
        return p:trigger(hallActor(p, 'Pgl200_Coin_' .. coin), 'pushDefault', 'push'):expectSucceeded()
    end

    local function talkToEsperaunce(p)
        return p:trigger(hallActor(p, 'Pgl200_Esperaunce'), 'talkDefault', 'talk'):expectSucceeded()
    end

    local function ticks(p, count)
        for _ = 1, count or 1 do
            p:tickContentUpdate()
        end

        p:drain()
    end

    local function enterDuel(p)
        talkTo(p, city, 'Singleton'):expectDelegatedEvent('processEvent050_4')
        p:advanceEvent(1):expectSucceeded()
        p:assertZone(city):assertPrivateArea(contentName, contentAreaType)
    end

    local function beginNotice(p)
        local directorId = p:findDirector(directorPath)
        assert(directorId ~= 0, 'the duel director should be the content area\'s own')
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():assertWaitSignal(winSignal)
        p.player:completeZoneIn()
        return directorId
    end

    it('declares the coin flags, the coin rows and the duel', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        for index = 1, 5 do
            assert(quest.flags['Coin' .. index] == index - 1, 'Coin' .. index .. ' should own bit ' .. (index - 1))
        end

        local coinRows = 0
        for _, row in ipairs(quest.phases[10].enpcs) do
            if type(row) == 'table' and row.enpc == bahamut.enpcClass.PGL_COIN_OBJECTIVE then
                coinRows = coinRows + 1
                assert(row.talk == false and type(row.push) == 'function' and type(row.when) == 'function')
            end
        end

        assert(coinRows == 5, 'one coin row per placement')
        local area = quest.contentAreas.duel
        assert(area.content == contentName and area.actor == 'Pgl20002' and area.contentZoneId == city)
        assert(bahamut.instance.lookup[contentName] == 'Uldah/The_House_Always_Wins')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
    end)

    it('arms every coin placement for push at Prog 10', function()
        local p = start(10, true)
        for index = 1, 5 do
            p:assertQuestEnpc(questId, bahamut.enpcClass.PGL_COIN_OBJECTIVE, bahamut.questIcon.HIDE,
                'Pgl200_Coin_' .. index)
        end
    end)

    it('refuses the coin return with no coins collected', function()
        local p = start(10, true)
        talkToEsperaunce(p):expectNoDelegatedEvent('processEvent020_2')
        assertProg(p, 10)
        p:assertPrivateArea(hallName, hallType)
    end)

    it('refuses the coin return with four coins collected', function()
        local p = start(10, true)
        for index = 1, 4 do
            pushCoin(p, index)
        end

        talkToEsperaunce(p):expectNoDelegatedEvent('processEvent020_2')
        assertProg(p, 10)
    end)

    it('counts a coin once however often it is pushed', function()
        local p = start(10, true)
        pushCoin(p, 1)
        pushCoin(p, 1)
        pushCoin(p, 2)
        p:assertNamedFlag(questId, 'Coin1', true):assertNamedFlag(questId, 'Coin2', true)
        p:assertNamedFlag(questId, 'Coin3', false)
        talkToEsperaunce(p):expectNoDelegatedEvent('processEvent020_2')
        assertProg(p, 10)
    end)

    it('returns the five coins to Esperaunce and moves on to Prog 15', function()
        local p = start(10, true)
        for index = 1, 5 do
            pushCoin(p, index)
            p:assertNamedFlag(questId, 'Coin' .. index, true)
        end

        talkToEsperaunce(p):expectDelegatedEvent('processEvent020_2')
        p:advanceEvent():expectDelegatedEvent('processEvent030')
        p:advanceEvent():expectSucceeded()
        assertProg(p, 15)
        p:assertPublicArea()
    end)

    it('opens the duel on the Singleton confirm without paying it', function()
        local p = start(30, false)
        talkTo(p, city, 'Singleton'):expectDelegatedEvent('processEvent050_4')
        p:advanceEvent(1):expectSucceeded()
        assertProg(p, 30)
        p:assertPrivateArea(contentName, contentAreaType)
        assertSpawned(p, gladiatorId, 'the Toothless Gladiator')
    end)

    it('stays at Prog 30 outside the duel when the confirm is declined', function()
        local p = start(30, false)
        talkTo(p, city, 'Singleton'):expectDelegatedEvent('processEvent050_4')
        p:advanceEvent(2):expectSucceeded()
        assertProg(p, 30)
        p:assertPublicArea()
    end)

    it('keeps Prog 30 while the Toothless Gladiator lives', function()
        local p = start(30, false)
        enterDuel(p)
        beginNotice(p)
        ticks(p, 12)
        assertProg(p, 30)
        p:assertWaitSignal(winSignal)
        assert(p.app:mobAIState(gladiatorId) ~= 'Dead', 'the gladiator is still fighting')
    end)

    it('wins the duel when the gladiator falls before the first content update', function()
        local p = start(30, false)
        enterDuel(p)
        local directorId = beginNotice(p)
        p:damageMob(gladiatorId, 999999)
        assert(p.app:mobAIState(gladiatorId) == 'Dead')
        ticks(p, 6)
        assertProg(p, 30)

        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('processEvent060')
        p.last = p.player:updateEvent(directorId, 5)
        p:expectSucceeded()
        assertProg(p, 35)
        p:assertCounter(questId, 3, 1)
    end)

    it('wins the duel only by defeating the Toothless Gladiator', function()
        local p = start(30, false)
        enterDuel(p)
        local directorId = beginNotice(p)
        ticks(p, 1)
        assert(p.app:mobPosition(gladiatorId) ~= nil, 'the gladiator should be on the field')
        p:damageMob(gladiatorId, 999999)
        assert(p.app:mobAIState(gladiatorId) == 'Dead')
        ticks(p, 6)
        assertProg(p, 30)

        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('processEvent060')
        p.last = p.player:updateEvent(directorId, 5)
        p:expectSucceeded()
        assertProg(p, 35)
        p:assertCounter(questId, 3, 1)
        assert(gameMessageCount(p, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 1, 'the win sends one unbind line')
        p:assertPublicArea()
    end)
end)

describeDutyRun(
    {
        name = 'Here There Be Pirates',
        path = 'scripts/instances/quests/Limsa_Lominsa/Here_There_Be_Pirates.lua',
        content = 'SimpleContentPgl30001',
        questId = bahamut.quest.class.pugilist.HERE_THERE_BE_PIRATES,
        retryPhase = 30,
    })

describeDutyRun(
    {
        name = 'The House Always Wins',
        path = 'scripts/instances/quests/Uldah/The_House_Always_Wins.lua',
        content = 'SimpleContentPgl20002',
        questId = bahamut.quest.class.pugilist.THE_HOUSE_ALWAYS_WINS,
        retryPhase = 30,
        confirmsKill = true,
    })

describeDutyRun(
    {
        name = 'Two Sides to Every Chip',
        path = 'scripts/instances/quests/Western_Thanalan/Two_Sides_to_Every_Chip.lua',
        content = 'SimpleContentPgl30601',
        questId = bahamut.quest.class.pugilist.TWO_SIDES_TO_EVERY_CHIP,
        retryPhase = 40,
    })

-- The abandon and completion hooks take back exactly the quest's key items.
local function describeKeyItemCleanup(name, questPath, itemIds)
    describe(name .. ' key items', function()
        for _, hook in ipairs({ 'onAbandonQuest', 'onCompleteQuest' }) do
            it(hook .. ' takes back the quest key items and nothing else', function()
                local quest = bahamut.test.msq.loadFixtureScript(questPath)
                local unrelated = bahamut.item.TAYLORS_LETTER
                local held = { [unrelated] = true }
                for _, itemId in ipairs(itemIds) do
                    held[itemId] = true
                end

                local removed = {}
                local keyItems =
                {
                    hasItem = function(_, itemId) return held[itemId] == true end,
                    removeItem = function(_, itemId, quantity)
                        assert(held[itemId] and quantity == 1, 'only a held item is removed, once')
                        held[itemId] = nil
                        removed[#removed + 1] = itemId
                    end,
                }
                local player =
                {
                    getItemPackage = function(_, location)
                        assert(location == bahamut.inventoryLocation.KEYITEMS, 'key items live in the key item package')
                        return keyItems
                    end,
                    getCharVar = function() return 0 end,
                    setCharVar = function() end,
                }
                quest[hook](player)
                assert(#removed == #itemIds, 'every quest key item is removed once')
                for _, itemId in ipairs(itemIds) do
                    assert(held[itemId] == nil, 'item ' .. itemId .. ' is taken back')
                end

                assert(held[unrelated] == true, 'an unrelated key item stays')
                quest[hook](player)
                assert(#removed == #itemIds, 'a repeat call removes nothing more')
            end)
        end
    end)
end

describeKeyItemCleanup('Here There Be Pirates', 'scripts/quests/class/pgl/02_Here_There_Be_Pirates.lua',
    { bahamut.item.BRONZE_KRAKEN_KEY, bahamut.item.COUNTERFEIT_CHIP_MOLD })
