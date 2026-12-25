-----------------------------------
-- Spec: Grand Company Officers
-----------------------------------

describe('grand company officer replies', function()
    dofile('scripts/enum/item.lua')
    dofile('scripts/enum/grand_company.lua')
    dofile('scripts/enum/enpc_class.lua')
    dofile('scripts/enum/status_effect.lua')
    dofile('scripts/enum/inventory_location.lua')
    dofile('scripts/enum/message_type.lua')
    dofile('scripts/enum/game_message.lua')

    local function loadOfficer(name, classId, callClientFunction)
        local chunk = assert(loadfile('scripts/actor_templates/populace/' .. name .. '.lua'))
        setfenv(chunk, setmetatable(
            {
                bahamut = bahamut,
                callClientFunction = callClientFunction,
                getStaticActor = function() return {} end,
                getWorldMaster = function() return {} end,
                wait = function() end,
            }, { __index = _G }))

        return chunk(), { getActorClassId = function() return classId end }
    end

    -- Runs one Sanction conversation and returns the client calls it made.
    local function talkSanction(choice, company, rank)
        local calls = {}
        local welcomeFlag
        local entity, npc = loadOfficer('PopulaceCompanyBuffer', bahamut.enpcClass.STORM_PRIVATE_KLINMOERSYN,
            function(_player, name, _self, flag)
                calls[#calls + 1] = name
                if name == 'eventTalkWelcome' then
                    welcomeFlag = flag
                    return choice
                end
            end)

        entity.onEventStarted(
            {
                gcCurrent = company,
                gcRankLimsa = rank,
                gcRankGridania = rank,
                gcRankUldah = rank,
                sendMessage = function() calls[#calls + 1] = 'sendMessage' end,
                addStatusEffect = function(_, id, tier, power, duration, tick)
                    assert(id == 223992 and tier == 1 and power == 0 and tick == 0)
                    assert(duration == 3 * 60 * 60, 'sanction lasts 3 hours')
                    calls[#calls + 1] = 'sanction'
                end,
                endEvent = function() calls[#calls + 1] = 'endEvent' end,
            }, npc, 'talk')

        assert(welcomeFlag == false, 'officers must turn other companies away')
        return table.concat(calls, ' ')
    end

    local silent = 'eventTalkWelcome eventTalkStepBreak endEvent'
    local bestowed = 'eventTalkWelcome eventTalkBufEffect eventTalkBufEffectAfter sanction eventTalkStepBreak endEvent'

    it('ends a cancelled or refused sanction conversation silently', function()
        assert(talkSanction(0, bahamut.grandCompany.MAELSTROM, 27) == silent)
        assert(talkSanction(0, 0, 127) == silent)
    end)

    it('bestows sanction only on own-company members from rank 27', function()
        local own = bahamut.grandCompany.MAELSTROM
        assert(talkSanction(1, own, 26) == silent)
        assert(talkSanction(1, own, 27) == bestowed)
        assert(talkSanction(1, own, 127) == silent, 'recruit is not above Chief Sergeant')
        assert(talkSanction(1, bahamut.grandCompany.TWIN_ADDER, 31) == silent)
        assert(talkSanction(1, 0, 127) == silent)
    end)

    it('greets only enlisted members at the company leve officer', function()
        local own = bahamut.grandCompany.MAELSTROM
        local function talk(company, rank, allowance)
            local calls = {}
            local entity, npc = loadOfficer('PopulaceCompanyGLPublisher', bahamut.enpcClass.STORM_SERGEANT_STERNN,
                function(_player, name, count)
                    calls[#calls + 1] = count and (name .. ':' .. count) or name
                end)

            entity.onEventStarted(
                {
                    gcCurrent = company,
                    gcRankLimsa = rank,
                    gcRankGridania = rank,
                    gcRankUldah = rank,
                    getGuildleveAllowance = function() return allowance end,
                    endEvent = function() calls[#calls + 1] = 'endEvent' end,
                }, npc, 'talk')

            return table.concat(calls, ' ')
        end

        local member = 'talkOfferWelcome:4 finishTalkTurn endEvent'
        local outsider = 'talkOutsider finishTalkTurn endEvent'
        assert(talk(own, 11, 4) == member)
        assert(talk(own, 111, 4) == member)
        assert(talk(own, 127, 4) == outsider, 'recruits are outsiders')
        assert(talk(bahamut.grandCompany.TWIN_ADDER, 31, 4) == outsider)
        assert(talk(0, 0, 4) == outsider)
        assert(talk(own, 11, nil) == 'finishTalkTurn endEvent', 'a failed allowance read prints no count')
    end)

    it('names the officer company in the supply status reply', function()
        for classId, company in pairs(
            {
                [bahamut.enpcClass.STORM_LIEUTENANT_TAQA] = bahamut.grandCompany.MAELSTROM,
                [bahamut.enpcClass.SERPENT_LIEUTENANT_HELBMOENSYN] = bahamut.grandCompany.TWIN_ADDER,
                [bahamut.enpcClass.FLAME_COMMANDER_BOMPTOND] = bahamut.grandCompany.IMMORTAL_FLAMES,
            }) do
            local menus = 0
            local replyCompany
            local entity, npc = loadOfficer('PopulaceCompanySupply', classId,
                function(_player, name, _self, _quest, method, argument)
                    if name ~= 'delegateEvent' then
                        return
                    end

                    if method == 'pENPCAskSupply' then
                        menus = menus + 1
                        return menus == 1 and 5 or -1 -- Requested items, then leave.
                    elseif method == 'pENPCAskNowTalk' then
                        replyCompany = argument
                    end
                end)

            entity.onEventStarted(
                {
                    gcCurrent = company,
                    getCharVar = function() return 0 end,
                    getSecondsToWeeklyReset = function() return 0 end,
                    endEvent = function() end,
                }, npc, 'talk')

            assert(replyCompany == company, 'company ' .. company .. ' got ' .. tostring(replyCompany))
        end
    end)

    -- Hands the first Maelstrom supply item in once per entry of selections.
    local function handIn(options)
        local seen = { calls = {}, handIns = {}, seals = {} }
        local itemReference = { itemPackage = bahamut.inventoryLocation.NORMAL, slot = 4 }
        local menus = 0
        local selections = 0
        local entity, npc = loadOfficer('PopulaceCompanySupply', bahamut.enpcClass.STORM_LIEUTENANT_TAQA,
            function(_player, name, _self, _quest, method, ...)
                if name == 'eventQuestItemMenuSelect' then
                    selections = selections + 1
                    if selections == 1 then
                        return true, 10, 1, 0, itemReference
                    end

                    return false
                end

                if name ~= 'delegateEvent' then
                    seen.calls[#seen.calls + 1] = name
                    return
                end

                if method == 'pENPCAskSupply' then
                    menus = menus + 1
                    return menus == 1 and options.menu or -1
                elseif method == 'pItem' then
                    seen.items = (seen.items or 0) + 1
                    return seen.items == 1 and 2 or 1
                elseif method == 'pESuppylMaxErrKeyWait' or method == 'showSupplyLimit' or
                    method == 'pESuppylSealMaxErr' then
                    seen.calls[#seen.calls + 1] = method
                    seen[method] = { ... }
                end
            end)

        entity.onEventStarted(
            {
                gcCurrent = bahamut.grandCompany.MAELSTROM,
                getID = function() return 1 end,
                getCharVar = function(_, name) return options.vars[name] or 0 end,
                getSecondsToWeeklyReset = function() return 2 * 86400 + 3 * 3600 + 4 * 60 + 5 end,
                sendGameMessage = function(_, _, _, _, itemId, amount) seen.seals = { itemId, amount } end,
                deliverGrandCompanySupply = function(_, ...)
                    seen.handIns[#seen.handIns + 1] = { ... }
                    return options.outcome
                end,
                endEvent = function() end,
            }, npc, 'talk')

        return seen
    end

    it('hands a supply item in at the displayed price and weekly cap', function()
        local seen = handIn({ menu = 2, vars = {}, outcome = { applied = true, delivered = 10, seals = 80 } })

        assert(#seen.handIns == 1)
        local expected = { 1, 1, 1, bahamut.item.COBALT_INGOT, 8, 12, 1900, 4, 10 }
        for index, value in ipairs(expected) do
            assert(seen.handIns[1][index] == value, 'argument ' .. index)
        end

        assert(seen.seals[1] == bahamut.grandCompany.sealItem[1] and seen.seals[2] == 80)
    end)

    it('takes nothing once the requested quantity is delivered', function()
        local seen = handIn({ menu = 2, vars = { ['gcSupply.1.1.1'] = 1900 } })

        assert(#seen.handIns == 0)
        local shown = seen.pESuppylMaxErrKeyWait
        assert(shown[1] == true and shown[2] == 51 and shown[3] == 4 and shown[4] == 1900 and shown[5] == 1900)
    end)

    it('reports a refused hand-in at the seal cap', function()
        local seen = handIn({ menu = 2, vars = {}, outcome = { applied = false, refusal = 'seal_cap' } })

        assert(seen.pESuppylSealMaxErr ~= nil)
        assert(seen.seals[1] == nil)
    end)

    it('shows the time to the weekly reset and the filled requests', function()
        local seen = handIn({ menu = 5, vars = { ['gcSupply.1.1.1'] = 1900, ['gcSupply.1.2.4'] = 3400 } })

        local shown = seen.showSupplyLimit
        assert(shown[1] == 51 and shown[2] == 4, 'hours and minutes')
        assert(shown[3] == 2 and shown[4] == 8, 'filled of listed requests')
    end)
end)
