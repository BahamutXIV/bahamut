-----------------------------------
-- Spec helper: job quests that complete on a notorious monster kill
-----------------------------------

if not (bahamut and bahamut.test and bahamut.test.walkthrough) then
    dofile('scripts/tests/helpers/walkthrough.lua')
end

if not (bahamut and bahamut.test and bahamut.test.msq and bahamut.test.msq.loadFixtureScript) then
    dofile('scripts/tests/helpers/msq_sandbox.lua')
end

bahamut.test.jobHunt = bahamut.test.jobHunt or {}

-- spec: title, path, questId, unlockId, classId, className, secondaryId, jobId, jobName, jobKey,
-- commandId, targetId, otherId, pearlRow, zoneId, giver, actor, offerEvent, reminderEvent
function bahamut.test.jobHunt.describe(spec)
    local questId = spec.questId
    local progName = 'Quest[' .. questId .. ']Prog'
    local noticeDirector = 'AfterQuestWarpDirector'
    local questCompleteText = 25086

    local function chat(p, text)
        p.last = p.player:sendChat(text)
        p:expectSucceeded()
    end

    local function start(opts)
        opts = opts or {}
        local quests = {}
        if opts.held then
            quests[1] = { id = questId, phase = 0 }
        end

        local p = bahamut.test.walkthrough.start(
            {
                zoneId = spec.zoneId,
                mainSkill = spec.secondaryId,
                level = 15,
                quests = quests,
                completed = { spec.unlockId },
                gmLevel = 4,
            })
        chat(p, '!setjob ' .. spec.className)
        chat(p, '!setplayerlevel 35')
        if not opts.noJob then
            chat(p, '!setjob ' .. spec.jobName)
        end

        return p
    end

    local function talk(p)
        local actorId = p.app:scriptActorId(spec.zoneId, spec.giver)
        assert(actorId ~= 0, spec.giver .. ' should resolve from the production spawn rows')
        return p:trigger(actorId, 'talkDefault', 'talk'):expectSucceeded()
    end

    -- Starts with the quest held and its reminder already heard.
    local function held(opts)
        opts = opts or {}
        opts.held = true
        local p = start(opts)
        talk(p):expectDelegatedEvent(spec.reminderEvent)
        p:advanceEvent():expectSucceeded()
        return p
    end

    local function kill(p, classId)
        chat(p, '!simulatekill ' .. (classId or spec.targetId))
    end

    local function progOf(p)
        return p.player:getCharVar(progName)
    end

    local function openNotice(p)
        local directorId = p:findDirector(noticeDirector)
        assert(directorId ~= 0, 'the kill must stage the notice director')
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('onJobQuestCompleteSecond')
    end

    local function completeLines(p)
        local count = 0
        local sends = p.last.clientSends
        for index = 1, #sends do
            local packet = sends[index]
            if packet.opcode >= 0x0166 and packet.opcode <= 0x0168 and
                packet.payload[5] + packet.payload[6] * 0x100 == questCompleteText then
                count = count + 1
            end
        end

        return count
    end

    -- The GM echo (SendMessage, opcode 0x0003) reports how many job actions were already known.
    local function assertKnownActions(p, known)
        -- The base class is active, so the command requests no hotbar placement.
        chat(p, '!setjob ' .. spec.className)
        chat(p, '!addactions ' .. spec.jobKey)
        local expected = string.format('Granted %d job actions; %d already known.', 5 - known, known)
        local sends = p.last.clientSends
        for sendIndex = 1, #sends do
            local send = sends[sendIndex]
            if send.opcode == 0x0003 then
                local text = {}
                for index = 0x25, 0x24 + 0x200 do
                    local byte = send.payload[index]
                    if not byte or byte == 0 then
                        break
                    end

                    text[#text + 1] = string.char(byte)
                end

                if table.concat(text) == expected then
                    return
                end
            end
        end

        error('expected the GM echo: ' .. expected)
    end

    describe(spec.title, function()
        it('admits only the job after the unlock quest at level 35 and 15', function()
            local quest = bahamut.test.msq.loadFixtureScript(spec.path)
            assert(quest.settlement == 'native')
            assert(quest.rewards['completion:event'].exp == 3360)
            assert(quest.rewards['command:learned'].commands[1] == spec.commandId)

            local function accepts(changes)
                local facts = { job = spec.jobId, level = 35, secondary = 15, unlocked = true, done = false }
                for name, value in pairs(changes) do
                    facts[name] = value
                end

                return quest.canAcceptQuest(
                    {
                        hasQuest = function() return false end,
                        hasCompletedQuest = function(_, id)
                            if id == questId then
                                return facts.done
                            end

                            return id == spec.unlockId and facts.unlocked
                        end,
                        getJob = function() return facts.job end,
                        getClass = function() return spec.classId end,
                        getClassLevel = function(_, classId)
                            return classId == spec.secondaryId and facts.secondary or facts.level
                        end,
                    })
            end

            assert(accepts({}))
            assert(not accepts({ job = 0 }), 'the job must be on')
            assert(not accepts({ unlocked = false }), 'the unlock quest comes first')
            assert(not accepts({ level = 34 }))
            assert(not accepts({ secondary = 14 }))
            assert(not accepts({ done = true }))
        end)

        it('offers at the giver and accepts into Prog 0', function()
            local p = start()
            talk(p):expectDelegatedEvent(spec.offerEvent)
            p:advanceEvent(1):expectSucceeded()
            p:assertHasQuest(questId):assertPhase(questId, 0)
            assert(progOf(p) == 0)
        end)

        it('leaves no quest when the offer is declined', function()
            local p = start()
            talk(p):expectDelegatedEvent(spec.offerEvent)
            p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
        end)

        it('hands over the job linkpearl on acceptance', function()
            local quest = bahamut.test.msq.loadFixtureScript(spec.path)
            local pearls = {}
            local advanced
            local passThrough = { actor = function(self) return self end, expect = function(self) return self end }
            quest.event = function() return passThrough end
            quest.lambda = function(_, action) return action end
            quest.sequence = function(_, ...) return { ... } end
            quest.advanceTo = function(_, _, to) advanced = to end

            local offer = quest.offers[1][spec.zoneId][spec.giver].onTrigger
            setfenv(offer, setmetatable({ getStaticActor = function() return {} end }, { __index = getfenv(offer) }))
            offer()[2](
                {
                    addQuest = function() end,
                    getQuest = function() return {} end,
                    grantNpcLinkshell = function(_, row) pearls[#pearls + 1] = row end,
                })

            assert(#pearls == 1 and pearls[1] == spec.pearlRow and advanced == 0)
        end)

        it('credits only the named monster while the job is on', function()
            local p = held({ noJob = true })
            kill(p)
            assert(progOf(p) == 0, 'the base class earns no credit')

            chat(p, '!setjob ' .. spec.jobName)
            kill(p, spec.otherId)
            assert(progOf(p) == 0, 'another monster earns no credit')
            assert(p:findDirector(noticeDirector) == 0)

            kill(p)
            assert(progOf(p) == 10)
            p:assertHasQuest(questId):assertPhase(questId, 0)
            assert(p:findDirector(noticeDirector) ~= 0)
        end)

        it('completes once from the kill notice and learns the action', function()
            local p = held()
            kill(p)
            openNotice(p)
            p:assertHasQuest(questId)
            p:advanceEvent():expectSucceeded()
            assert(completeLines(p) == 1, 'completion must send one complete line')
            p:assertNoQuest(questId)

            kill(p)
            p:assertNoQuest(questId)
            assertKnownActions(p, 1)
        end)

        it('completes at the giver when the notice was missed', function()
            local p = held()
            kill(p)
            talk(p):expectDelegatedEvent('onJobQuestCompleteSecond')
            p:advanceEvent():expectSucceeded()
            p:assertNoQuest(questId)
            assertKnownActions(p, 1)
        end)

        it('pays nothing when the job comes off during the scene', function()
            local p = held()
            kill(p)
            openNotice(p)
            chat(p, '!setjob ' .. spec.className)
            p:advanceEvent():expectSucceeded()
            p:assertHasQuest(questId)
            assert(progOf(p) == 10)

            talk(p):expectDelegatedEvent('processEventChuui2'):expectNoDelegatedEvent('onJobQuestCompleteSecond')
            p:advanceEvent():expectSucceeded():expectEnd()
            assertKnownActions(p, 0)
        end)

        it('leaves the quest open when the action cannot be learned', function()
            local quest = bahamut.test.msq.loadFixtureScript(spec.path)
            local owned = { isValid = function() return true end }
            local settled = false
            quest.meetsLevelRequirement = function() return true end
            quest.delegate = function() end
            quest.transition = function() settled = true end

            local ok = pcall(quest.sections[2][spec.zoneId][spec.giver].onTrigger,
                {
                    getQuest = function() return owned end,
                    getCharVar = function(_, name) return name == progName and 10 or 0 end,
                    getJob = function() return spec.jobId end,
                    endEvent = function() end,
                    learnCommand = function() error('command save failed') end,
                }, {}, owned)

            assert(not ok and not settled)
        end)
    end)
end
