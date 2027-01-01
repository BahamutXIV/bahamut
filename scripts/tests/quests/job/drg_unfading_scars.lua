-----------------------------------
-- Spec: Unfading Scars
-----------------------------------

dofile('scripts/tests/helpers/walkthrough.lua')
dofile('scripts/tests/helpers/msq_sandbox.lua')
dofile('scripts/enum/quest.lua')
dofile('scripts/enum/class_name.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/bnpc_class.lua')
dofile('scripts/enum/npc_linkshell.lua')
dofile('scripts/enum/action.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/quest_graphic.lua')

describe('Unfading Scars', function()
    local questId = 111323
    local path = 'scripts/quests/job/drg/03_Unfading_Scars.lua'
    local previous
    local quest

    before_each(function()
        previous = bahamut.quest._byQuestId[questId]
        quest = bahamut.test.msq.loadFixtureScript(path)
    end)

    after_each(function()
        bahamut.quest._byQuestId[questId] = previous
    end)

    local function candidate(options)
        options = options or {}
        return
        {
            hasQuest = function() return options.held == true end,
            hasCompletedQuest = function(_, id)
                if id == questId then
                    return options.completed == true
                end

                assert(id == 111322)
                return options.prerequisite ~= false
            end,
            getClass = function() return options.class or 8 end,
            getJob = function() return options.job or 19 end,
            getClassLevel = function(_, classId)
                if classId == 2 then
                    return options.pugilist or 15
                end

                return options.level or 40
            end,
            getZoneId = function() return options.zone or 145 end,
            getCharVar = function() return options.prog or 0 end,
        }
    end

    it('requires the previous quest, active Dragoon 40 and Pugilist 15', function()
        assert(quest.canAcceptQuest(candidate()))
        for _, options in ipairs(
            {
                { prerequisite = false }, { job = 0 }, { class = 2 },
                { level = 39 }, { pugilist = 14 }, { held = true }, { completed = true },
            }) do
            assert(not quest.canAcceptQuest(candidate(options)))
        end
    end)

    it('rejects unrelated kills, wrong jobs and stale runs before learning or settling', function()
        local attempts = 0
        local owned =
        {
            isValid = function() return true end,
            settle = function() attempts = attempts + 1 end,
        }
        for _, options in ipairs(
            {
                { job = 0 }, { class = 2 }, { level = 39 }, { pugilist = 14 },
                { zone = 131 }, { prog = 1 },
            }) do
            quest.onKillBNpc(candidate(options), owned, 2106207)
        end

        quest.onKillBNpc(candidate(), owned, 2106201)
        quest.onKillBNpc(candidate(), { isValid = function() return false end }, 2106207)
        assert(attempts == 0)
    end)

    -- Fixture levels and the job are setup only; the offer and kill use the production runtime.
    it('accepts from Alberic and completes only a Dragoon kill with one command grant', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.COERTHAS_CENTRAL_HIGHLANDS,
                mainSkill = bahamut.classId.PUG,
                level = 15,
                completed = { 111322 },
                gmLevel = 4,
            })
        local function chat(text)
            p.last = p.player:sendChat(text)
            p:expectSucceeded()
        end
        chat('!setjob dragoon')
        chat('!setplayerlevel 40')
        local alberic = p.app:scriptActorId(bahamut.zone.COERTHAS_CENTRAL_HIGHLANDS, 'Alberic')
        assert(alberic ~= 0)
        p:trigger(alberic, 'talkDefault', 'talk'):expectSucceeded():expectDelegatedEvent('processEventALBERICStart')
        p:advanceEvent(0):expectSucceeded()
        p:assertNoQuest(questId)
        p:trigger(alberic, 'talkDefault', 'talk'):expectSucceeded():expectDelegatedEvent('processEventALBERICStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId):assertPhase(questId, 0)
        assert(quest.rewards['command:learned'].commands[1] == 27267)
        assert(quest.rewards['completion:event'].exp == 4260)
        p:trigger(alberic, 'talkDefault', 'talk'):expectSucceeded():expectDelegatedEvent('processEvent000_ALBERICS')
        p:advanceEvent():expectSucceeded()

        assert(p.player:gotoZone(145))
        p.player:completeZoneIn()
        local function enemy(actorId, classId)
            p:registerMob({ actorId = actorId, classId = classId, zoneId = 145, hp = 100, hpMax = 100 })
            p:damageMob(actorId, 100):drain()
        end
        enemy(0x50080001, 2106201)
        p:assertHasQuest(questId)
        chat('!setjob lancer')
        enemy(0x50080002, 2106207)
        p:assertHasQuest(questId)
        chat('!setjob dragoon')
        enemy(0x50080003, 2106207)
        p:assertNoQuest(questId)
        enemy(0x50080004, 2106207)
        p:assertNoQuest(questId)
        chat('!addactions drg')
        local alreadyKnown = false
        for index = 1, #p.last.clientSends do
            local send = p.last.clientSends[index]
            if send.opcode == 0x0003 then
                local bytes = {}
                for offset = 0x25, 0x224 do
                    local value = send.payload[offset]
                    if value == nil or value == 0 then
                        break
                    end

                    bytes[#bytes + 1] = string.char(value)
                end

                alreadyKnown = alreadyKnown or table.concat(bytes):find('; 1 already known.', 1, true) ~= nil
            end
        end

        assert(alreadyKnown, 'Elusive Jump should be the single learned Dragoon command')
    end)
end)
