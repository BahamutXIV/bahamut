-----------------------------------
-- Spec: Quest completion rewards
-----------------------------------

dofile('scripts/enum/inv_error.lua')
dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/grand_company.lua')

describe('quest completion rewards', function()
    local savedReward
    local savedCompany
    local savedNpc
    local savedItemData
    local savedWorldMaster

    before_each(function()
        savedReward = bahamut.questReward
        savedCompany = bahamut.grandCompany
        savedNpc = bahamut.npc
        savedItemData = getItemData
        savedWorldMaster = getWorldMaster
        bahamut.questReward = {}
        bahamut.grandCompany =
        {
            sealItem = savedCompany.sealItem,
            rankSealCap = savedCompany.rankSealCap,
        }
        bahamut.npc = {}
        dofile('scripts/globals/npc_registry.lua')
        dofile('scripts/globals/grand_company.lua')
        dofile('scripts/globals/interaction/quest_rewards.lua')
        dofile('scripts/globals/interaction/quest_items.lua')
        getWorldMaster = function() return {} end
        getItemData = function(itemId)
            local seal = itemId == savedCompany.sealItem[1] or
                itemId == savedCompany.sealItem[2] or itemId == savedCompany.sealItem[3]
            return { itemId = itemId, maxStack = seal and 100000 or 99, isRare = false }
        end
    end)

    after_each(function()
        bahamut.questReward = savedReward
        bahamut.grandCompany = savedCompany
        bahamut.npc = savedNpc
        getItemData = savedItemData
        getWorldMaster = savedWorldMaster
    end)

    local function newFixture(rewards)
        local quest = Quest:new(990051)
        quest.rewards = { ['completion:event'] = rewards }
        local calls = { transitions = 0, completions = 0, adds = {}, exp = 0, messages = {}, order = {} }
        local vars = {}
        local completed = false
        local active = true
        local marked = false
        local fixture = { quest = quest, calls = calls, vars = vars, failComplete = false }
        local function newPackage(capacity)
            local package = { capacity = capacity, stacks = {}, status = bahamut.invError.SUCCESS }
            package.getItemAtSlot = function(self, slot) return self.stacks[slot + 1] end
            package.getItemCount = function(self, itemId, quality)
                local count = 0
                for _, item in ipairs(self.stacks) do
                    if item.itemId == itemId and item.quality == (quality or 1) then
                        count = count + item.quantity
                    end
                end

                return count
            end
            package.hasItem = function(self, itemId)
                for _, item in ipairs(self.stacks) do
                    if item.itemId == itemId then
                        return true
                    end
                end

                return false
            end
            package.addItem = function(self, itemId, quantity, quality)
                calls.adds[#calls.adds + 1] = { itemId = itemId, quantity = quantity, quality = quality }
                calls.order[#calls.order + 1] = 'add'
                return self.status
            end
            return package
        end

        fixture.currency = newPackage(10)
        fixture.normal = newPackage(2)
        fixture.keyItems = newPackage(2)
        fixture.owned =
        {
            transition = function(_, spec)
                calls.transitions = calls.transitions + 1
                if marked then
                    return 'alreadyApplied'
                end

                if (vars['Quest[990051]Prog'] or 0) ~= spec.prog.from then
                    return 'preconditionFailed'
                end

                marked = true
                vars['Quest[990051]Milestone:' .. spec.milestone] = 1
                vars['Quest[990051]Prog'] = spec.prog.to
                calls.order[#calls.order + 1] = 'transition'
                return 'applied'
            end,
        }
        fixture.player =
        {
            gcRankLimsa = 11,
            gcRankGridania = 11,
            gcRankUldah = 11,
            getQuest = function() return fixture.owned end,
            getCharVar = function(_, name) return vars[name] or 0 end,
            hasQuest = function() return active end,
            hasCompletedQuest = function() return completed end,
            completeQuest = function(_, questId)
                assert(questId == quest.questId, 'completion must use the definition quest id')
                calls.completions = calls.completions + 1
                calls.order[#calls.order + 1] = 'complete'
                if fixture.failComplete then
                    return
                end

                completed = true
                active = false
                return true
            end,
            getItemPackage = function(_, packageId)
                if packageId == bahamut.inventoryLocation.CURRENCY then
                    return fixture.currency
                end

                return packageId == bahamut.inventoryLocation.KEYITEMS and fixture.keyItems or fixture.normal
            end,
            addExp = function(_, amount)
                calls.exp = calls.exp + amount
                calls.order[#calls.order + 1] = 'exp'
            end,
            sendGameMessage = function(_, sender, message)
                calls.messages[#calls.messages + 1] = message
            end,
        }
        fixture.spec =
        {
            milestone = 'completion:event',
            prog = { from = 0, to = 1 },
            journal = { phase = 1 },
            cause = 'immediate',
            complete = true,
        }
        fixture.run = function(self) return self.quest:transition(self.player, self.spec) end
        return fixture
    end

    local function assertRefused(fixture)
        assert(fixture:run() == 'refused', 'inadmissible rewards must refuse completion')
        assert(fixture.calls.transitions == 0 and fixture.calls.completions == 0 and
            #fixture.calls.adds == 0 and fixture.calls.exp == 0 and next(fixture.vars) == nil,
            'refusal must precede every transition, reward and completion write')
    end

    it('refuses seals at rank zero and at an unknown rank', function()
        for _, rank in ipairs({ 0, 12 }) do
            local fixture = newFixture({ exp = 100, gil = 20, seal_company = 1, seal_amount = 1 })
            fixture.player.gcRankLimsa = rank
            assertRefused(fixture)
            assert(#fixture.calls.messages == 0, 'no existing seal cap message applies')
        end
    end)

    it('refuses a reward exceeding the remaining seal wallet capacity', function()
        local fixture = newFixture({ exp = 100, seal_company = 2, seal_amount = 2 })
        fixture.currency.stacks =
        {
            { itemId = bahamut.grandCompany.sealItem[2], quantity = bahamut.grandCompany.rankSealCap[11] - 1, quality = 1 },
        }
        assertRefused(fixture)
    end)

    it('refuses gil exceeding its catalog maximum', function()
        local fixture = newFixture({ exp = 100, gil = 2 })
        fixture.currency.stacks = { { itemId = bahamut.item.GIL, quantity = 98, quality = 1 } }
        assertRefused(fixture)
        assert(fixture.calls.messages[1] == bahamut.gameMessage.M25_UNABLE_CARRY_MUCH_GIL,
            'gil overflow must send the existing gil cap message')
    end)

    it('pays crystals into the currency package without using bag room', function()
        local fixture = newFixture({ crystals = { { itemId = 1000013, quantity = 20 } } })
        fixture.normal.stacks =
        {
            { itemId = bahamut.item.POTION, quantity = 99, quality = 1 },
            { itemId = bahamut.item.POTION, quantity = 99, quality = 1 },
        }
        local currencyAdds = 0
        local add = fixture.currency.addItem
        fixture.currency.addItem = function(...)
            currencyAdds = currencyAdds + 1
            return add(...)
        end

        assert(fixture:run() == 'applied', 'a full bag must not refuse crystals')
        local granted = fixture.calls.adds[1]
        assert(currencyAdds == 1 and #fixture.calls.adds == 1 and
            granted.itemId == 1000013 and granted.quantity == 20,
            'the crystals must be added once, to the currency package')
        assert(fixture.calls.messages[1] == bahamut.gameMessage.OBTAIN_ITEM)
    end)

    it('refuses crystals that would overflow the held stack', function()
        local fixture = newFixture({ exp = 100, crystals = { { itemId = 1000013, quantity = 20 } } })
        fixture.currency.stacks = { { itemId = 1000013, quantity = 90, quality = 1 } }
        assertRefused(fixture)
    end)

    it('refuses item rewards when normal inventory has no room', function()
        local fixture = newFixture({ exp = 100, items = { { itemId = bahamut.item.POTION } } })
        fixture.normal.stacks =
        {
            { itemId = bahamut.item.POTION, quantity = 99, quality = 1 },
            { itemId = bahamut.item.POTION, quantity = 99, quality = 1 },
        }
        assertRefused(fixture)
        assert(fixture.calls.messages[1] == bahamut.gameMessage.INVENTORY_FULL,
            'item refusal must send the existing inventory full message')
    end)

    it('shares stack room across all item reward rows and respects quality', function()
        local fixture = newFixture(
            { items = { { itemId = bahamut.item.POTION, quantity = 1 }, { itemId = bahamut.item.POTION, quantity = 1 } } })
        fixture.normal.stacks =
        {
            { itemId = bahamut.item.POTION, quantity = 98, quality = 1 },
            { itemId = bahamut.item.POTION, quantity = 1,  quality = 2 },
        }
        assertRefused(fixture)
        fixture.quest.rewards = { ['completion:event'] = { items = { { itemId = bahamut.item.POTION } } } }
        assert(fixture:run() == 'applied' and #fixture.calls.adds == 1,
            'a full bag must admit an item that fits a matching quality stack')
        assert(fixture.normal.stacks[1].quantity == 98,
            'admission must not mutate the package read snapshot')
    end)

    it('grants once before completing a direct transition', function()
        local fixture = newFixture(
            {
                exp = 100,
                gil = 20,
                seal_company = 1,
                seal_amount = 5,
                items = { { itemId = bahamut.item.POTION, quantity = 2 } },
            })
        assert(fixture:run() == 'applied' and fixture.player:hasCompletedQuest(990051),
            'a successful completion must finish the quest')
        assert(fixture.calls.exp == 100 and #fixture.calls.adds == 3 and
            table.concat(fixture.calls.order, ',') == 'transition,exp,add,add,add,complete',
            'the milestone must precede the plain grants and final completion')
        assert(fixture:run() == 'alreadyApplied' and #fixture.calls.adds == 3 and
            fixture.calls.exp == 100 and fixture.calls.completions == 1,
            'an already completed quest must neither pay nor complete again')
    end)

    it('retries a failed shorthand completion without admitting or granting again', function()
        local fixture = newFixture(
            {
                exp = 100,
                gil = 20,
                seal_company = 1,
                seal_amount = 5,
                items = { { itemId = bahamut.item.POTION } },
            })
        local done = fixture.quest:transition(
            { milestone = 'completion:event', prog = { to = 1 }, journal = { phase = 1 }, complete = true })
        fixture.failComplete = true
        assert(done(fixture.player, {}, fixture.owned, nil, 'eventFinish') == 'applied' and
            fixture.player:hasQuest(990051), 'a failed completion must leave the quest active')
        fixture.player.gcRankLimsa = 0
        fixture.normal.capacity = 0
        fixture.currency.stacks = { { itemId = bahamut.item.GIL, quantity = 99, quality = 1 } }
        fixture.failComplete = false
        assert(done(fixture.player, {}, fixture.owned, nil, 'eventFinish') == 'alreadyApplied' and
            fixture.player:hasCompletedQuest(990051), 'the saved milestone must allow a completion retry')
        assert(fixture.calls.completions == 2 and #fixture.calls.adds == 3 and fixture.calls.exp == 100,
            'retry must not admit or re-grant rewards already paid')
    end)

    it('leaves transitions without complete on their existing plain reward path', function()
        local fixture = newFixture({ exp = 100, seal_company = 1, seal_amount = 5 })
        fixture.spec.complete = nil
        fixture.player.gcRankLimsa = 0
        assert(fixture:run() == 'applied' and fixture.calls.exp == 100 and
            fixture.calls.completions == 0 and fixture.player:hasQuest(990051),
            'a legacy transition must grant without admission or automatic completion')
        assert(fixture:run() == 'alreadyApplied' and fixture.calls.exp == 100 and
            fixture.calls.completions == 0, 'a legacy replay must keep its previous behavior')
    end)

    it('refuses an item step that does not complete when the bag is full', function()
        local fixture = newFixture({ exp = 100, items = { { itemId = bahamut.item.POTION } } })
        fixture.spec.complete = nil
        fixture.normal.stacks =
        {
            { itemId = bahamut.item.POTION, quantity = 99, quality = 1 },
            { itemId = bahamut.item.POTION, quantity = 99, quality = 1 },
        }
        assertRefused(fixture)
        assert(fixture.calls.messages[1] == bahamut.gameMessage.INVENTORY_FULL,
            'a refused step must send the inventory full message')
        fixture.normal.stacks = {}
        assert(fixture:run() == 'applied' and #fixture.calls.adds == 1 and fixture.calls.exp == 100 and
            fixture.calls.completions == 0, 'a retry with room must save the step and grant its item')
        fixture.normal.stacks =
        {
            { itemId = bahamut.item.POTION, quantity = 99, quality = 1 },
            { itemId = bahamut.item.POTION, quantity = 99, quality = 1 },
        }
        assert(fixture:run() == 'alreadyApplied' and #fixture.calls.adds == 1,
            'a paid step must not be refused or granted again')
    end)

    it('admits only the items of a step that does not complete', function()
        local fixture = newFixture({ gil = 20, seal_company = 1, seal_amount = 5, items = { { itemId = bahamut.item.POTION } } })
        fixture.spec.complete = nil
        fixture.player.gcRankLimsa = 0
        fixture.currency.stacks = { { itemId = bahamut.item.GIL, quantity = 99, quality = 1 } }
        assert(fixture:run() == 'applied' and #fixture.calls.adds == 2,
            'gil must keep its grant after the step, and a seal refusal must not undo it')
    end)

    it('admits and grants key items the way giveKeyItem does', function()
        local fixture = newFixture(
            { exp = 100, keyItems = { bahamut.item.BARREL_FEED, bahamut.item.IMPERIAL_LETTER } })
        fixture.spec.complete = nil
        fixture.keyItems.stacks =
        {
            { itemId = bahamut.item.WAWALAGO_MESSAGE, quantity = 1, quality = 1 },
            { itemId = bahamut.item.MAGITEK_DESIGNS,  quantity = 1, quality = 1 },
        }
        assertRefused(fixture)
        assert(#fixture.calls.messages == 0, 'a full key item package refuses without a message')

        fixture.keyItems.stacks = { { itemId = bahamut.item.BARREL_FEED, quantity = 1, quality = 1 } }
        assert(fixture:run() == 'applied' and #fixture.calls.adds == 1 and
            fixture.calls.adds[1].itemId == bahamut.item.IMPERIAL_LETTER and
            fixture.calls.adds[1].quantity == 1, 'a held key item needs no room and no second add')
        assert(#fixture.calls.messages == 1 and
            fixture.calls.messages[1] == bahamut.gameMessage.OBTAIN_KEY_ITEM,
            'only the new key item announces itself')
    end)

    it('refuses a completing step whose key item has no room', function()
        local fixture = newFixture({ keyItems = { bahamut.item.BARREL_FEED } })
        fixture.keyItems.stacks =
        {
            { itemId = bahamut.item.WAWALAGO_MESSAGE, quantity = 1, quality = 1 },
            { itemId = bahamut.item.MAGITEK_DESIGNS,  quantity = 1, quality = 1 },
        }
        assertRefused(fixture)
    end)

    it('reports a key item grant that finds no room', function()
        local fixture = newFixture({})
        fixture.keyItems.status = bahamut.invError.FULL
        assert(bahamut.questReward.grant(fixture.player, { keyItems = { bahamut.item.BARREL_FEED } }) ==
            bahamut.invError.FULL, 'a failed key item add must be reported')
    end)

    it('hands a native completion to settle after admission and without plain grants', function()
        local fixture = newFixture({ exp = 100, seal_company = 1, seal_amount = 5 })
        fixture.quest.settlement = 'native'
        local settled
        fixture.owned.settle = function(_, spec)
            settled = spec
            return 'queued'
        end
        assert(fixture:run() == 'queued', 'a native completion must return the settle result')
        assert(settled.milestone == 'completion:event' and settled.prog.from == 0 and
            settled.cause == 'immediate' and settled.rewards.exp == 100 and
            settled.rewards.seal_company == 1 and settled.rewards.seal_amount == 5,
            'settle must receive the spec and the declared rewards')
        assert(fixture.calls.transitions == 0 and fixture.calls.completions == 0 and
            #fixture.calls.adds == 0 and fixture.calls.exp == 0,
            'a native completion must not transition, grant or complete through Lua')

        settled = nil
        fixture.player.gcRankLimsa = 0
        assertRefused(fixture)
        assert(settled == nil, 'admission must refuse before settle')

        fixture.player.gcRankLimsa = 11
        fixture.spec.complete = nil
        assert(fixture:run() == 'applied' and settled == nil and fixture.calls.exp == 100,
            'a transition without complete must keep the plain reward path')
    end)

    it('returns seal and plain add failures while preserving separate grants', function()
        local fixture = newFixture({})
        fixture.player.gcRankLimsa = 0
        assert(bahamut.grandCompany.addSeals(fixture.player, 1, 5) == bahamut.invError.FULL,
            'a seal cap failure must be reported')
        fixture.player.gcRankLimsa = 11
        fixture.currency.status = bahamut.invError.SYSTEM_ERROR
        assert(bahamut.grandCompany.addSeals(fixture.player, 1, 5) == bahamut.invError.SYSTEM_ERROR,
            'a seal package add failure must be reported')
        fixture.normal.status = bahamut.invError.FULL
        assert(bahamut.questReward.grant(fixture.player,
                { gil = 20, items = { { itemId = bahamut.item.POTION } } }) == bahamut.invError.SYSTEM_ERROR,
            'a grant must return its first failed add')
        assert(#fixture.calls.adds == 3, 'a failed grant must retain the later separate item add')
        fixture.currency.status = bahamut.invError.SUCCESS
        assert(bahamut.questReward.grant(fixture.player,
                { items = { { itemId = bahamut.item.POTION } } }) == bahamut.invError.FULL,
            'an item add failure must be reported')
        fixture.player.gcRankLimsa = 0
        assert(bahamut.questReward.grant(fixture.player,
                { seal_company = 1, seal_amount = 1 }) == bahamut.invError.FULL,
            'a grant must report the seal helper failure')
    end)
end)
