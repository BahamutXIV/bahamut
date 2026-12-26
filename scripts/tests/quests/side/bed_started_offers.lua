-----------------------------------
-- Spec: Quests that start in an inn's night scene
-----------------------------------

local loadDispatchScript = bahamut.test.dispatch.loadScript

describe('bed-started quest offers', function()
    local rows

    setup(function()
        dofile('scripts/enum/quest.lua')
        dofile('scripts/enum/zone.lua')
        dofile('scripts/enum/item.lua')
        dofile('scripts/enum/inventory_location.lua')
        dofile('scripts/enum/game_message.lua')
        dofile('scripts/enum/message_type.lua')
        dofile('scripts/globals/interaction/quest_items.lua')

        rows =
        {
            {
                questPath = 'scripts/quests/side/The_Usual_Suspect.lua',
                questId = bahamut.quest.side.THE_USUAL_SUSPECT,
                zoneId = bahamut.zone.ULDAH,
                firstStep = 'Gauwyn_The_Gannet',
            },
            {
                questPath = 'scripts/quests/side/In_Plain_Sight.lua',
                questId = bahamut.quest.side.IN_PLAIN_SIGHT,
                zoneId = bahamut.zone.GRIDANIA,
                firstStep = 'Nicoliaux',
            },
            {
                questPath = 'scripts/quests/side/Private_Eyes.lua',
                questId = bahamut.quest.side.PRIVATE_EYES,
                zoneId = bahamut.zone.LIMSA_LOMINSA,
                firstStep = 'Bertrand',
            },
        }
    end)

    it('hands the poster over without adding the quest', function()
        for _, row in ipairs(rows) do
            local quest = Quest.getByQuestId(row.questId) or loadDispatchScript(row)
            local trigger
            for _, offer in ipairs(quest.offers) do
                local npcs = offer[bahamut.zone.ULDAH]
                if npcs and npcs.Otopa_Pottopa then
                    trigger = npcs.Otopa_Pottopa.onTrigger
                end
            end

            local given
            local realGive = bahamut.questItems.giveNotice
            bahamut.questItems.giveNotice = function(_player, itemId) given = itemId end
            quest.event = function() return { actor = function(self) return self end } end
            quest.lambda = function(_self, fn) return fn end
            quest.sequence = function(_self, ...) return { ... } end

            local player =
            {
                getItemPackage = function()
                    return { hasItem = function() return false end }
                end,
                addQuest = function() error('the talk must not add the quest') end,
                sendGameMessage = function() end,
            }
            local realWorldMaster = _G.getWorldMaster
            local realStaticActor = _G.getStaticActor
            _G.getWorldMaster = function() return {} end
            _G.getStaticActor = function() return {} end
            local ok, err = pcall(function()
                trigger(player, {})[2](player)
            end)
            _G.getWorldMaster = realWorldMaster
            _G.getStaticActor = realStaticActor
            bahamut.questItems.giveNotice = realGive
            quest.event, quest.lambda, quest.sequence = nil, nil, nil

            assert(ok, err)
            assert(given == bahamut.item.WANTED_GAUWYN_THE_GANNET, row.questPath)
        end
    end)

    it('still routes the first step of a quest already held', function()
        for _, row in ipairs(rows) do
            bahamut.questDispatch.reset()
            loadDispatchScript(row)

            local player =
            {
                getZoneId = function() return row.zoneId end,
                getCharVar = function() return 0 end,
                hasQuest = function(_self, id) return id == row.questId end,
                hasCompletedQuest = function() return false end,
                getQuest = function(_self, id) return id == row.questId and {} or nil end,
                getEventName = function() return nil end,
                getEventResult = function() return nil end,
                getEventType = function() return 1 end,
                runEventFunction = function() return true end,
                endEvent = function() end,
            }
            local npc = { actorName = row.firstStep, setQuestGraphic = function() end }

            -- The held step plays a client scene, so a routed talk parks on it.
            local talk = coroutine.create(function()
                bahamut.questDispatch.tryRouteEvent(player, npc, row.firstStep)
            end)
            local ok, err = coroutine.resume(talk)
            assert(ok, err)
            assert(coroutine.status(talk) == 'suspended', row.questPath)
        end
    end)
end)
