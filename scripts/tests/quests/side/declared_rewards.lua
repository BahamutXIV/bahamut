-----------------------------------
-- Spec: Side quest declared rewards
-- EXP, items, crystals and gil follow each quest's client offer row
-- (xivl-client-data quest_new_reward.csv). No side quest row offers seals.
-----------------------------------

if not (bahamut and bahamut.test and bahamut.test.questScene and bahamut.test.questScene.load) then
    dofile('scripts/tests/helpers/quest_sandbox.lua')
end

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/bnpc_class.lua')
dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/inv_error.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/enum/journal_marker.lua')

describe('side quest declared rewards', function()
    local savedQuestReward

    before_each(function()
        savedQuestReward = bahamut.questReward
    end)

    after_each(function()
        bahamut.questReward = savedQuestReward
    end)

    it('declares no seals, and gil only where the offer row has it', function()
        local offeredGil =
        {
            A_Hypocritical_Oath = 12500,
            Food_for_Thought = 10000,
            Monster_of_Maw_Most_Massive = 8000,
            Stone_Deaf = 10000,
        }
        local names =
        {
            'A_Call_to_Arms',
            'A_Forbidden_Love',
            'A_Hypocritical_Oath',
            'A_Knock_in_the_Night',
            'A_Misty_Past',
            'A_Slippery_Stone',
            'A_Well_Balanced_Diet',
            'An_Inconvenient_Dodo',
            'Assessing_the_Damage',
            'Beryl_Overboard',
            'Besmitten_and_Besmirched',
            'Bridging_the_Gap',
            'Call_of_Booty',
            'Counting_Sheep',
            'Cutthroat_Prices',
            'Dressed_to_Be_Killed',
            'Embarrassing_Excerpts',
            'Fishing_for_Answers',
            'Food_for_Thought',
            'Freedom_Isnt_Free',
            'Have_You_Seen_My_Son',
            'In_Plain_Sight',
            'Last_Respects',
            'Monster_of_Maw_Most_Massive',
            'Mysteries_of_the_Red_Moon',
            'Ore_for_an_Ore',
            'Private_Eyes',
            'Revenge_on_the_Reavers',
            'Ring_of_Deceit',
            'Say_it_with_Wolf_Tails',
            'Seeing_the_Seers',
            'Sleepless_in_Eorzea',
            'Stone_Deaf',
            'The_Customer_Comes_First',
            'The_Ink_Thief',
            'The_Penultimate_Prank',
            'The_Search_for_Sicksa',
            'The_Tug_of_the_Whorl',
            'The_Ultimate_Prank',
            'The_Usual_Suspect',
            'Till_Death_Do_Us_Part',
            'Waste_Not_Want_Not',
            'What_a_Pirate_Wants',
        }

        for _, name in ipairs(names) do
            local quest = dofile('scripts/quests/side/' .. name .. '.lua')
            for milestone, reward in pairs(quest.rewards) do
                local gil = milestone == 'completion:event' and offeredGil[name] or nil
                assert(reward.gil == gil and reward.seal_company == nil and reward.seal_amount == nil,
                    name .. ' ' .. milestone .. ' must pay only the offered currency')
            end
        end
    end)

    -- Runs body with the real reward module and a one-slot package that reads and
    -- writes like the player's, full of heldItemId. Every package answers as it.
    local function withPackage(f, heldItemId, body)
        local savedItemData = getItemData
        local savedWorldMaster = getWorldMaster
        local package =
        {
            capacity = 1,
            stacks = { { itemId = heldItemId, quantity = 1, quality = 1 } },
            added = {},
            getItemAtSlot = function(self, slot) return self.stacks[slot + 1] end,
            addItem = function(self, itemId, quantity, quality)
                self.added[#self.added + 1] = itemId
                self.stacks[#self.stacks + 1] = { itemId = itemId, quantity = quantity, quality = quality }
                return bahamut.invError.SUCCESS
            end,
        }
        local messages = {}
        f.player.getItemPackage = function() return package end
        f.player.sendGameMessage = function(_self, _master, messageId)
            messages[#messages + 1] = messageId
        end
        _G.getWorldMaster = function() return {} end
        _G.getItemData = function() return { maxStack = 99, isRare = false } end
        bahamut.questReward = savedQuestReward

        local ok, err = pcall(body, package, messages)
        _G.getItemData = savedItemData
        _G.getWorldMaster = savedWorldMaster
        assert(ok, err)
    end

    -- An airship offer's accept is the last action of its sequence.
    local function assertAcceptRefused(f, offer)
        withPackage(f, bahamut.item.POTION,
            function(bag, messages)
                local actions = offer(f.player, f.npc).actions
                local accept = actions[#actions]
                local accepted = false
                f.player.addQuest = function() accepted = true end
                accept.actionFunc(f.player, f.npc)
                assert(not accepted and #bag.added == 0 and
                    #messages == 1 and messages[1] == bahamut.gameMessage.INVENTORY_FULL,
                    'a full bag must refuse the accept with no quest and no pass')

                bag.stacks = {}
                f.player.addQuest = function() return false end
                accept.actionFunc(f.player, f.npc)
                assert(#bag.added == 0 and #messages == 1, 'a full journal must grant no pass')

                f.player.addQuest = function() accepted = true end
                accept.actionFunc(f.player, f.npc)
                assert(accepted and #bag.added == 1,
                    'a later accept with room must add the quest and the pass')
            end)
    end

    local rows =
    {
        {
            name = 'A Bitter Oil to Swallow',
            id = 110764,
            path = 'scripts/quests/side/A_Bitter_Oil_to_Swallow.lua',
            zone = bahamut.zone.GRIDANIA_206,
            start = 1,
            turnIn = { 'Eugenaire', 'processEvent_010' },
            reward =
            {
                exp = 960,
                items = { { itemId = bahamut.item.COTTON_DOUBLET_VEST } },
            },
            worldMaster = true,
        },
        {
            name = 'A Call to Arms',
            id = 110695,
            path = 'scripts/quests/side/A_Call_to_Arms.lua',
            zone = bahamut.zone.ULDAH_209,
            start = 1,
            turnIn = { 'Fruhybolg', 'processEvent010' },
            reward =
            {
                exp = 200,
                items = { { itemId = bahamut.item.SHEEPSKIN_LEGGINGS } },
            },
            worldMaster = true,
            flags = true,
        },
        {
            name = 'A Forbidden Love',
            id = 110664,
            path = 'scripts/quests/side/A_Forbidden_Love.lua',
            zone = bahamut.zone.SOUTH_SHROUD,
            start = 2,
            turnIn = { 'Ethelinda', 'processEvent005' },
            reward =
            {
                exp = 2661,
                items = { { itemId = bahamut.item.BRONZE_AZAGAI, quantity = 12 } },
            },
            flags = true,
            checks =
            {
                {
                    name = 'clears the Lonsygg marker only when his beat applies',
                    run = function(f)
                        f:startAt(1, bahamut.zone.GRIDANIA)
                        f.player._zoneId = bahamut.zone.GRIDANIA
                        f.owned._prog = 9
                        f:route('Lonsygg', 'processEvent000')
                        assert(f.npc.graphic == nil and #f.rec.rewards == 0,
                            'a Lonsygg beat that did not apply must not clear his marker')
                        f.owned._prog = 1
                        f:route('Lonsygg', 'processEvent000')
                        assert(f.npc.graphic == 0x0,
                            'the applied Lonsygg beat should clear his marker')
                        assert(f.rec.transitions[1].milestone == 'event:processEvent000' and
                            f.rec.transitions[1].prog.to == 2,
                            'the Lonsygg beat should advance to the report phase')
                        assert(#f.rec.rewards == 0,
                            'the Lonsygg beat pays nothing; only the turn-in is declared')
                    end,
                },
            },
        },
        {
            name = 'A Hypocritical Oath',
            id = 110707,
            path = 'scripts/quests/side/A_Hypocritical_Oath.lua',
            zone = bahamut.zone.COERTHAS_EASTERN_LOWLANDS,
            start = 1,
            turnIn = { 'Arscelin', 'processEvent010' },
            reward = { exp = 1620, gil = 12500 },
        },
        {
            name = 'A Knock in the Night',
            id = 110675,
            path = 'scripts/quests/side/A_Knock_in_the_Night.lua',
            zone = bahamut.zone.ULDAH_209,
            start = 1,
            turnIn = { 'Eleanor', 'processEvent010' },
            reward =
            {
                exp = 3360,
                items = { { itemId = bahamut.item.PEARL_EARRINGS } },
            },
        },
        {
            name = 'A Misty Past',
            id = 110646,
            path = 'scripts/quests/side/A_Misty_Past.lua',
            zone = bahamut.zone.LOWER_LA_NOSCEA,
            start = 2,
            turnIn = { 'Fongho', 'processEvent_020' },
            reward = { exp = 841 },
            worldMaster = true,
            flags = true,
            checks =
            {
                {
                    name = 'refuses the search with a full bag and keeps the ring for a later search',
                    run = function(f)
                        withPackage(f, bahamut.item.POTION,
                            function(bag, messages)
                                f:startAt(0, bahamut.zone.EASTERN_LA_NOSCEA)
                                f:route('Misty_Marker_Etc2l3', 'processEvent_010')
                                assert(f.owned._prog == 0 and #bag.added == 0 and f.npc.graphic == nil,
                                    'a full bag must keep the phase, the ring and the marker')
                                assert(#messages == 1 and messages[1] == bahamut.gameMessage.INVENTORY_FULL,
                                    'a refused search must say the bag is full')

                                bag.stacks = {}
                                f:route('Misty_Marker_Etc2l3', 'processEvent_010')
                                assert(f.owned._prog == 1 and #bag.added == 1 and
                                    bag.added[1] == bahamut.item.MISTBEARD_INSIGNIA_RING,
                                    'a later search with room must hand over the ring once')
                                assert(#messages == 2 and messages[2] == bahamut.gameMessage.OBTAIN_ITEM and
                                    f.npc.graphic == 0x0, 'the ring announces itself once and clears the marker')
                            end)
                    end,
                },
            },
        },
        {
            name = 'A Slippery Stone',
            id = 110737,
            path = 'scripts/quests/side/A_Slippery_Stone.lua',
            zone = bahamut.zone.LIMSA_LOMINSA_230,
            start = 1,
            turnIn = { 'Hasthwab', 'processEvent_010' },
            reward =
            {
                exp = 500,
                items = { { itemId = bahamut.item.COTTON_TABARD } },
            },
            worldMaster = true,
            flags = true,
            checks =
            {
                {
                    name = 'refuses the accept while the bag is full',
                    run = function(f)
                        local offer = f.quest.offers[1][bahamut.zone.GRIDANIA]['Miounne'].onTrigger
                        assertAcceptRefused(f, offer)
                    end,
                },
            },
        },
        {
            name = 'A Well-Balanced Diet',
            id = 110656,
            path = 'scripts/quests/side/A_Well_Balanced_Diet.lua',
            zone = bahamut.zone.GRIDANIA_206,
            start = 2,
            turnIn = { 'Vnabyano', 'processEvent05_3' },
            reward =
            {
                exp = 1891,
                items = { { itemId = bahamut.item.VELVETEEN_ROPE_BELT } },
            },
            worldMaster = true,
            flags = true,
        },
        {
            name = 'An Inconvenient Dodo',
            id = 110680,
            path = 'scripts/quests/side/An_Inconvenient_Dodo.lua',
            zone = bahamut.zone.ULDAH_209,
            reward =
            {
                exp = 500,
                items = { { itemId = bahamut.item.BRASS_GORGET } },
            },
            mode = 'dodo',
            counter = true,
            counterGuard = true,
            markers = true,
        },
        {
            name = 'Assessing the Damage',
            id = 110633,
            path = 'scripts/quests/side/Assessing_the_Damage.lua',
            zone = bahamut.zone.LIMSA_LOMINSA_230,
            start = 1,
            turnIn = { 'Haldberk', 'processEvent010' },
            reward =
            {
                exp = 1440,
                items = { { itemId = bahamut.item.FINGERLESS_LEATHER_GLOVES } },
            },
            worldMaster = true,
            flags = true,
        },
        {
            name = 'Beryl Overboard',
            id = 110639,
            path = 'scripts/quests/side/Beryl_Overboard.lua',
            zone = bahamut.zone.LIMSA_LOMINSA_230,
            start = 1,
            turnIn = { 'Nanapiri', 'processEvent010' },
            reward =
            {
                exp = 1440,
                items = { { itemId = bahamut.item.TARRED_VELVETEEN_LONGSASH } },
            },
            worldMaster = true,
            flags = true,
        },
        {
            name = 'Call of Booty',
            id = 110810,
            path = 'scripts/quests/side/Call_of_Booty.lua',
            zone = bahamut.zone.LOWER_LA_NOSCEA,
            start = 0,
            turnIn = { 'Fongho', 'processEvent_005' },
            reward =
            {
                exp = 500,
                items = { { itemId = bahamut.item.COTTON_SHEPHERDS_SLOPS } },
            },
            worldMaster = true,
            flags = true,
        },
        {
            name = 'Cutthroat Prices',
            id = 110728,
            path = 'scripts/quests/side/Cutthroat_Prices.lua',
            zone = bahamut.zone.LIMSA_LOMINSA_230,
            start = 1,
            turnIn = { 'Hasthwab', 'processEvent_010' },
            reward =
            {
                exp = 500,
                items = { { itemId = bahamut.item.COTTON_TABARD } },
            },
            worldMaster = true,
            flags = true,
            checks =
            {
                {
                    name = 'refuses the accept while the bag is full',
                    run = function(f)
                        local offer = f.quest.offers[1][bahamut.zone.ULDAH]['Momodi'].onTrigger
                        assertAcceptRefused(f, offer)
                    end,
                },
            },
        },
        {
            name = 'Dressed to Be Killed',
            id = 110677,
            path = 'scripts/quests/side/Dressed_to_Be_Killed.lua',
            zone = bahamut.zone.ULDAH_209,
            start = 1,
            turnIn = { 'Tutubuki', 'processEvent010' },
            reward =
            {
                exp = 5340,
                items = { { itemId = bahamut.item.WOOLEN_COWL } },
            },
        },
        {
            name = 'Embarrassing Excerpts',
            id = 110663,
            path = 'scripts/quests/side/Embarrassing_Excerpts.lua',
            zone = bahamut.zone.GRIDANIA,
            start = 1,
            turnIn = { 'Lonsygg', 'processEvent010' },
            reward =
            {
                exp = 2661,
                crystals = { { itemId = bahamut.item.LIGHTNING_CRYSTAL, quantity = 20 } },
            },
        },
        {
            name = 'Fishing for Answers',
            id = 110643,
            path = 'scripts/quests/side/Fishing_for_Answers.lua',
            zone = bahamut.zone.LIMSA_LOMINSA_230,
            start = 1,
            turnIn = { 'Robairlain', 'processEvent005' },
            reward =
            {
                exp = 1891,
                items = { { itemId = bahamut.item.CRAB_BALL, quantity = 50 } },
            },
        },
        {
            name = 'Food for Thought',
            id = bahamut.quest.side.FOOD_FOR_THOUGHT,
            path = 'scripts/quests/side/Food_for_Thought.lua',
            zone = bahamut.zone.LIMSA_LOMINSA_230,
            reward =
            {
                exp = 1120,
                gil = 10000,
                items = { { itemId = bahamut.item.PADDED_SHEEPSKIN_DUCKBILLS } },
            },
            mode = 'food',
            worldMaster = false,
            counter = true,
        },
        {
            name = 'Freedom Isnt Free',
            id = 110686,
            path = 'scripts/quests/side/Freedom_Isnt_Free.lua',
            zone = bahamut.zone.ULDAH,
            start = 1,
            turnIn = { 'Halstein', 'processEventClear' },
            reward =
            {
                exp = 2820,
                items = { { itemId = bahamut.item.CRABSHELL_HORA } },
            },
        },
        {
            name = 'Have You Seen My Son',
            id = 110640,
            path = 'scripts/quests/side/Have_You_Seen_My_Son.lua',
            zone = bahamut.zone.ULDAH,
            start = 3,
            turnIn = { 'Hildie', 'processEventHildie' },
            reward =
            {
                exp = 3040,
                items = { { itemId = bahamut.item.STEEL_CHAINMAIL } },
            },
            completeFrom = 3,
            completeTo = 4,
            checks =
            {
                {
                    name = 'pays nothing on the Yuyubesu intro and hand-off beats',
                    run = function(f)
                        f:startAt(0, bahamut.zone.ULDAH_209)
                        f:route('Yuyubesu', 'processEventYuyubesuStart')
                        assert(#f.rec.rewards == 0 and f.owned._prog == 1,
                            'the intro beat should advance to phase 1 and pay nothing')
                        f.owned._prog = 2
                        f.player._charVars['Quest[' .. f.row.id .. ']Prog'] = 2
                        f:route('Yuyubesu', 'processEventYuyubesuAfter')
                        assert(#f.rec.rewards == 0 and f.owned._prog == 3,
                            'the hand-off beat should advance to phase 3 and pay nothing')
                    end,
                },
            },
        },
        {
            name = 'Hearing Confession',
            id = 110763,
            path = 'scripts/quests/side/Hearing_Confession.lua',
            zone = bahamut.zone.GRIDANIA_206,
            start = 1,
            turnIn = { 'Swaenhylt', 'processEvent025' },
            reward =
            {
                exp = 300,
                items = { { itemId = bahamut.item.STRAW_HAT }, { itemId = bahamut.item.FLATBREAD, quantity = 12 } },
            },
            worldMaster = true,
            flags = true,
            checks =
            {
                {
                    name = 'pays nothing when the last soul closes the rounds',
                    run = function(f)
                        f:startAt(0)
                        f.env.attentionMessage = function() end
                        for _, bit in ipairs({ 1, 2, 3 }) do
                            f.owned:setQuestFlag(bit, true)
                        end

                        f.player._zoneId = bahamut.zone.GRIDANIA
                        f:route('Flavielle', 'processEvent005')
                        assert(f.owned:getQuestFlag(0) == true,
                            'the last soul should record her own flag')
                        assert(f.rec.transitions[1] ~= nil and
                            f.rec.transitions[1].milestone == 'objectives:complete' and
                            f.rec.transitions[1].prog.to == 1,
                            'the last soul should close the rounds')
                        assert(#f.rec.rewards == 0,
                            'closing the rounds must not pay the completion reward')
                    end,
                },
            },
        },
        {
            name = 'In Plain Sight',
            id = 110829,
            path = 'scripts/quests/side/In_Plain_Sight.lua',
            zone = bahamut.zone.GRIDANIA,
            start = 10,
            turnIn = { 'Vkorolon', 'processEvent_020' },
            reward = { exp = 500 },
            completeFrom = 10,
            completeTo = 11,
            worldMaster = true,
            zoneChanges = true,
            message = 'tuple',
            checks =
            {
                {
                    name = 'pays nothing on the Roost hand-off beat',
                    run = function(f)
                        f.player.getPos = function()
                            return { [0] = 1.5, [1] = 2.5, [2] = 3.5, [3] = 4.5 }
                        end
                        f:startAt(0)
                        f:route('Nicoliaux', 'processEvent_010')
                        assert(#f.rec.rewards == 0,
                            'the hand-off beat must not pay a reward')
                        assert(f.owned._prog == 10 and
                            f.rec.transitions[1].milestone == 'handoff:event',
                            'the hand-off beat should advance Prog to 10')
                        assert(#f.rec.zoneChanges == 1 and
                            f.rec.zoneChanges[1].zoneId == bahamut.zone.GRIDANIA and
                            f.rec.zoneChanges[1].args[4] == 1.5,
                            'the hand-off beat should re-enter the town copy on the waking spot')
                    end,
                },
            },
        },
        {
            name = 'In the Name of Science',
            id = 110762,
            path = 'scripts/quests/side/In_the_Name_of_Science.lua',
            zone = bahamut.zone.GRIDANIA_206,
            start = 1,
            turnIn = { 'Marcette', 'processEvent010' },
            reward =
            {
                exp = 300,
                gil = 2500,
                items = { { itemId = bahamut.item.DODOSKIN_HARNESS } },
            },
            worldMaster = true,
        },
        {
            name = 'Last Respects',
            id = 110665,
            path = 'scripts/quests/side/Last_Respects.lua',
            zone = bahamut.zone.NORTH_SHROUD,
            start = 1,
            turnIn = { 'Eadbert', 'processEvent005' },
            reward =
            {
                exp = 4260,
                crystals = { { itemId = bahamut.item.EARTH_CRYSTAL, quantity = 20 } },
            },
            completeFrom = 1,
            completeTo = 2,
            checks =
            {
                {
                    name = 'pays nothing from Gridania now that Eadbert stands at Hyrstmill',
                    run = function(f)
                        f.player._zoneId = bahamut.zone.GRIDANIA
                        f:turnIn()
                        assert(#f.rec.rewards == 0 and f.player._completed[f.row.id] ~= true,
                            'a Gridania turn-in must not reach Eadbert')
                    end,
                },
            },
        },
        {
            name = 'Letting Out Orions Belt',
            id = 110772,
            path = 'scripts/quests/side/Letting_Out_Orions_Belt.lua',
            zone = bahamut.zone.LIMSA_LOMINSA_230,
            start = 1,
            turnIn = { 'Ahldskyf', 'processEvent020' },
            reward =
            {
                exp = 300,
                gil = 5000,
                items = { { itemId = bahamut.item.HEMPEN_KECKS } },
            },
            worldMaster = true,
            flags = true,
            checks =
            {
                {
                    name = 'pays nothing when the last gourmand closes the rounds',
                    run = function(f)
                        f:startAt(0)
                        f.env.attentionMessage = function() end
                        for _, bit in ipairs({ 1, 2, 3 }) do
                            f.owned:setQuestFlag(bit, true)
                        end

                        f.player._zoneId = bahamut.zone.LIMSA_LOMINSA
                        f:route('Fzhumii', 'processEvent000')
                        assert(f.owned:getQuestFlag(0) == true,
                            'the last gourmand should record her own flag')
                        assert(f.rec.transitions[1] ~= nil and
                            f.rec.transitions[1].milestone == 'objectives:complete' and
                            f.rec.transitions[1].prog.to == 1,
                            'the last gourmand should close the rounds')
                        assert(#f.rec.rewards == 0,
                            'closing the rounds must not pay the completion reward')
                    end,
                },
            },
        },
        {
            name = 'Monster of Maw Most Massive',
            id = 110734,
            path = 'scripts/quests/side/Monster_of_Maw_Most_Massive.lua',
            zone = bahamut.zone.ULDAH,
            start = 1,
            turnIn = { 'Dural_Tharal', 'processEventClear' },
            reward =
            {
                exp = 5340,
                gil = 8000,
                items = { { itemId = bahamut.item.MAGICKED_PRISM_MYTHRIL_EYE, quantity = 20 } },
            },
            completeFrom = 1,
            completeTo = 2,
        },
        {
            name = 'Mysteries of the Red Moon',
            id = 110840,
            path = 'scripts/quests/side/Mysteries_of_the_Red_Moon.lua',
            zone = bahamut.zone.ULDAH_209,
            start = 0,
            reward = { exp = 1120 },
            completeFrom = 5,
            mode = 'mysteries',
            worldMaster = true,
            zoneChanges = true,
            message = 'playerTuple',
            itemPackage = 'mysteries',
            checks =
            {
                {
                    name = 'advances the dossier read without paying anything',
                    run = function(f)
                        f:route('Book_Etc5l2', 'processEvent000')
                        assert(f.owned._prog == 5 and
                            f.rec.transitions[1].milestone == 'intro:event' and
                            f.rec.transitions[1].prog.from == 0 and
                            f.rec.transitions[1].prog.to == 5,
                            'reading the dossier should advance Prog from 0 to 5')
                        assert(f.npc.graphic == 0x0,
                            'the read should clear the book marker')
                        assert(#f.rec.rewards == 0,
                            'no beat in this quest pays a reward')
                        f:route('Book_Etc5l2', 'processEvent000')
                        assert(#f.rec.transitions == 1 and #f.rec.rewards == 0,
                            'a replayed read must not advance again or pay anything')
                    end,
                },
                {
                    name = 'keeps the Kopuru Fupuru line reachable at both phases',
                    run = function(f)
                        assert(bahamut.questDispatch.findActiveRoute(
                                f.player, 'Kopuru_Fupuru') ~= nil,
                            'Kopuru Fupuru should answer before the dossier is read')
                        f.player._charVars['Quest[' .. f.row.id .. ']Prog'] = 5
                        assert(bahamut.questDispatch.findActiveRoute(
                                f.player, 'Kopuru_Fupuru') ~= nil,
                            'Kopuru Fupuru should answer after the dossier is read')
                    end,
                },
                {
                    name = 'offers the inn-exit shortcut warp at both SEQ_000 and SEQ_005',
                    run = function(f)
                        for _, prog in ipairs({ 0, 5 }) do
                            f:startAt(prog, bahamut.zone.LIMSA_LOMINSA)
                            f.env._zoneChanges = {}
                            f.player.getEventResult = function() return 1 end
                            f:route('Inn_Exit_Etc5l2', 'processEventExit')
                            assert(#f.env._zoneChanges == 1 and
                                f.env._zoneChanges[1].zoneId == 209,
                                'a yes answer at prog ' .. prog .. ' should warp to zone 209')

                            f:startAt(prog, bahamut.zone.LIMSA_LOMINSA)
                            f.player.getEventResult = function() return 0 end
                            f:route('Inn_Exit_Etc5l2', 'processEventExit')
                            assert(#f.env._zoneChanges == 0,
                                'a no answer at prog ' .. prog .. ' should not warp')
                        end
                    end,
                },
                {
                    name = 'reports the dossier and turns in at the Limsa cutscene push',
                    run = function(f)
                        f:startAt(5, bahamut.zone.LIMSA_LOMINSA)
                        f:route('Cutscene_Push_Trigger_Etc5l2', 'processEvent005_NQ')
                        assert(f.owned._prog == 6 and
                            f.rec.transitions[1].milestone == 'completion:event',
                            'the cutscene push should apply the completion milestone')
                        assert(#f.rec.rewards == 1 and f.rec.rewards[1].exp == 1120 and
                            f.rec.rewards[1].gil == nil and
                            f.rec.rewards[1].seal_amount == nil,
                            'the cutscene push should pay its declared reward once')
                        assert(#f.player._itemsAdded == 1 and
                            f.player._itemsAdded[1].id == 10011252,
                            'the cutscene push should grant the dossier key item')
                        assert(f.player._completed[f.row.id] == true and
                            f.npc.graphic == 0x0,
                            'the cutscene push should complete the quest and clear the marker')
                        f:route('Cutscene_Push_Trigger_Etc5l2', 'processEvent005_NQ')
                        assert(#f.rec.rewards == 1,
                            'a replayed push must not pay the reward again')
                    end,
                },
                {
                    name = 'refuses the Limsa cutscene push when the key item package is full',
                    run = function(f)
                        withPackage(f, bahamut.item.PODLING,
                            function(bag)
                                -- The case above pins the payout; this one reads the package.
                                bahamut.questReward =
                                {
                                    check = bahamut.questReward.check,
                                    grant = function(_player, rewards)
                                        f.rec.rewards[#f.rec.rewards + 1] = rewards
                                        return bahamut.invError.SUCCESS
                                    end,
                                }
                                f:startAt(5, bahamut.zone.LIMSA_LOMINSA)
                                f:route('Cutscene_Push_Trigger_Etc5l2', 'processEvent005_NQ')
                                assert(f.owned._prog == 5 and #f.rec.rewards == 0 and #bag.added == 0 and
                                    f.player._completed[f.row.id] ~= true,
                                    'a full package must keep the phase, the reward and the quest')

                                bag.stacks = {}
                                f:route('Cutscene_Push_Trigger_Etc5l2', 'processEvent005_NQ')
                                assert(f.owned._prog == 6 and #bag.added == 1 and
                                    bag.added[1] == 10011252 and f.player._completed[f.row.id] == true,
                                    'a later push with room must grant the memorandum and complete')
                            end)
                    end,
                },
            },
        },
        {
            name = 'Of Archons and Muses',
            id = 110753,
            path = 'scripts/quests/side/Of_Archons_and_Muses.lua',
            zone = bahamut.zone.ULDAH_209,
            start = 1,
            turnIn = { 'Tyago_Moui', 'processEvent020' },
            reward =
            {
                exp = 300,
                items = { { itemId = bahamut.item.DODOSKIN_WRISTGUARDS } },
            },
            worldMaster = true,
            checks =
            {
                {
                    name = 'pays nothing at the Lyngwaek handoff',
                    run = function(f)
                        f:startAt(0, bahamut.zone.ULDAH_209)
                        f:route('Lyngwaek', 'processEvent010')
                        assert(f.rec.transitions[1] ~= nil and
                            f.rec.transitions[1].milestone == 'handoff:event' and
                            f.rec.transitions[1].prog.to == 1,
                            'the Lyngwaek talk should carry the tale forward')
                        assert(#f.rec.rewards == 0,
                            'only the completion milestone carries a declared reward')
                    end,
                },
            },
        },
        {
            name = 'Ore for an Ore',
            id = 110687,
            path = 'scripts/quests/side/Ore_for_an_Ore.lua',
            zone = bahamut.zone.ULDAH_209,
            start = 1,
            turnIn = { 'Pahja_Zhwan', 'processEvent010' },
            reward =
            {
                exp = 2970,
                items = { { itemId = bahamut.item.IRON_SLEDGEHAMMER } },
            },
            completeFrom = 1,
            completeTo = 2,
            checks =
            {
                {
                    name = 'pays once through the second town copy as well',
                    run = function(f)
                        f.player._zoneId = bahamut.zone.ULDAH
                        f:turnIn()
                        assert(#f.rec.rewards == 1 and f.player._completed[f.row.id] == true,
                            'the Uldah zone 175 turn-in should pay the declared reward once')
                        f:turnIn()
                        assert(#f.rec.rewards == 1,
                            'a replayed zone 175 turn-in must not pay the reward again')
                    end,
                },
            },
        },
        {
            name = 'Prophecy Inspection',
            id = 110841,
            path = 'scripts/quests/side/Prophecy_Inspection.lua',
            zone = bahamut.zone.WESTERN_THANALAN,
            start = 10,
            turnIn = { 'Etc5l3_Alret', 'processEvent_020' },
            reward =
            {
                exp = 1120,
                items = { { itemId = bahamut.item.MANDERVILLE_EARRING } },
            },
            worldMaster = true,
            flags = true,
            completeFrom = 10,
            completeTo = 11,
            checks =
            {
                {
                    name = 'pays nothing when the tavern push opens the field',
                    run = function(f)
                        f:startAt(0)
                        f.env.attentionMessage = function() end
                        f:route('Coffer_Coffin_Push_Etc5l3', 'processEvent_005')
                        assert(f.rec.transitions[1] ~= nil and
                            f.rec.transitions[1].milestone == 'scene:event' and
                            f.rec.transitions[1].prog.to == 5,
                            'the tavern push should open the pumpkin patch scene')
                        assert(#f.rec.rewards == 0,
                            'only the completion milestone carries a declared reward')
                    end,
                },
            },
        },
        {
            name = 'Revenge on the Reavers',
            id = 110636,
            path = 'scripts/quests/side/Revenge_on_the_Reavers.lua',
            zone = bahamut.zone.LIMSA_LOMINSA_230,
            start = 1,
            turnIn = { 'Chaunollet', 'processEvent010Chaunollet' },
            reward =
            {
                exp = 5340,
                items = { { itemId = bahamut.item.FELT_TROUSERS } },
            },
            worldMaster = true,
            flags = true,
            checks =
            {
                {
                    name = 'pays nothing while the cull is still running',
                    run = function(f)
                        f:startAt(0)
                        f:turnIn()
                        assert(#f.rec.rewards == 0,
                            'the cull phase must not reach the completion reward')
                    end,
                },
            },
        },
        {
            name = 'Ring of Deceit',
            id = 110848,
            path = 'scripts/quests/side/Ring_of_Deceit.lua',
            zone = bahamut.zone.ULDAH,
            start = 1,
            turnIn = { 'Otopa_Pottopa', 'processEvent_020' },
            reward = { exp = 200 },
            worldMaster = true,
            flags = 'readonly',
            checks =
            {
                {
                    name = 'pays nothing at the Judithe handoff',
                    run = function(f)
                        f:startAt(0)
                        f:route('Judithe', 'processEvent_010')
                        assert(f.rec.transitions[1] ~= nil and
                            f.rec.transitions[1].milestone == 'handoff:event',
                            'the Judithe beat should apply the handoff milestone')
                        assert(#f.rec.rewards == 0,
                            'only the completion milestone carries a declared reward')
                    end,
                },
            },
        },
        {
            name = 'Rustproof',
            id = 110756,
            path = 'scripts/quests/side/Rustproof.lua',
            zone = bahamut.zone.EASTERN_THANALAN,
            start = 1,
            turnIn = { 'Papala', 'processEvent_010' },
            reward = { exp = 1980, gil = 13000 },
            worldMaster = true,
            counter = true,
            checks =
            {
                {
                    name = 'pays nothing for the objective kill that ends the cull',
                    run = function(f)
                        f:startAt(0)
                        f.owned._counter = f.quest.OBJECTIVE_AMOUNT - 1
                        local result = f.quest.onKillBNpc(f.player, f.owned,
                            bahamut.bnpcClass.AMALJAA_DRUDGE)
                        assert(result == 'applied',
                            'the sixth drudge should apply the objective transition')
                        assert(#f.rec.rewards == 0,
                            'the counter-gated objective beat must not pay a declared reward')
                        assert(f.owned._prog == 1 and
                            f.owned._counter == f.quest.OBJECTIVE_AMOUNT,
                            'the objective transition should project the full journal count')
                    end,
                },
            },
        },
        {
            name = 'Sanguine Studies',
            id = 110754,
            path = 'scripts/quests/side/Sanguine_Studies.lua',
            zone = bahamut.zone.EASTERN_THANALAN,
            start = 1,
            turnIn = { 'Papala', 'processEvent010' },
            reward =
            {
                exp = 2170,
                items = { { itemId = bahamut.item.BLOOD_CURRANT_TART, quantity = 12 } },
            },
            worldMaster = true,
            counter = true,
            checks =
            {
                {
                    name = 'pays nothing for the objective kill that ends the cull',
                    run = function(f)
                        f:startAt(0)
                        f.owned._counter = f.quest.OBJECTIVE_AMOUNT - 1
                        local result = f.quest.onKillBNpc(f.player, f.owned,
                            bahamut.bnpcClass.AMALJAA_GRUNT)
                        assert(result == 'applied',
                            'the third grunt should apply the objective transition')
                        assert(#f.rec.rewards == 0,
                            'the counter-gated objective beat must not pay a declared reward')
                        assert(f.owned._prog == 1 and
                            f.owned._counter == f.quest.OBJECTIVE_AMOUNT,
                            'the objective transition should project the full journal count')
                    end,
                },
            },
        },
        {
            name = 'Say it with Wolf Tails',
            id = 110662,
            path = 'scripts/quests/side/Say_it_with_Wolf_Tails.lua',
            zone = bahamut.zone.LIMSA_LOMINSA_230,
            start = 2,
            turnIn = { 'Imania', 'processEventImania' },
            reward =
            {
                exp = 3040,
                items = { { itemId = bahamut.item.LINEN_COWL } },
            },
            worldMaster = true,
            flags = true,
            checks =
            {
                {
                    name = 'pays nothing while the cull is still running',
                    run = function(f)
                        f:startAt(0)
                        f:turnIn()
                        assert(#f.rec.rewards == 0,
                            'the cull phase must not reach the completion reward')
                    end,
                },
                {
                    name = 'pays nothing for the report back to Francis',
                    run = function(f)
                        f:startAt(1)
                        f.player._zoneId = bahamut.zone.GRIDANIA_206
                        f:route('Francis', 'processEventFrancisAfter')
                        assert(#f.rec.rewards == 0,
                            'the Francis report must not pay a reward')
                        assert(f.rec.transitions[1] ~= nil and
                            f.rec.transitions[1].milestone == 'phase:afterFrancis',
                            'the Francis report should still advance the journal')
                    end,
                },
            },
        },
        {
            name = 'Secrets Unearthed',
            id = 110755,
            path = 'scripts/quests/side/Secrets_Unearthed.lua',
            zone = bahamut.zone.ULDAH_209,
            start = 1,
            turnIn = { 'Mumukiya', 'processEvent_020' },
            reward =
            {
                exp = 960,
                items = { { itemId = bahamut.item.LEATHER_MITTS } },
            },
            worldMaster = true,
            checks =
            {
                {
                    name = 'uses canonical public keys for world marker lookups',
                    run = function(f)
                        f.quest.onAbandonQuest(f.player)
                        assert(f.rec.worldLookups[1] == 'Mumukiya' and
                            f.rec.worldLookups[2] == 'Abelard',
                            'Secrets Unearthed marker lookups should use the SQL keys Mumukiya and Abelard')
                        assert(f.rec.worldActors.Abelard.graphic == bahamut.questGraphic.NONE,
                            'Abelard marker should be cleared through the canonical actor')
                    end,
                },
                {
                    name = 'pays nothing at the Abelard handoff',
                    run = function(f)
                        f:startAt(0, bahamut.zone.WESTERN_THANALAN)
                        f:route('Abelard', 'processEvent_010')
                        assert(f.rec.transitions[1] ~= nil and
                            f.rec.transitions[1].milestone == 'handoff:event' and
                            f.rec.transitions[1].prog.to == 1,
                            'the Abelard talk should carry the findings forward')
                        assert(#f.rec.rewards == 0,
                            'only the completion milestone carries a declared reward')
                    end,
                },
            },
        },
        {
            name = 'Seeing the Seers',
            id = 110674,
            path = 'scripts/quests/side/Seeing_the_Seers.lua',
            zone = bahamut.zone.GRIDANIA_206,
            start = 243,
            turnIn = { 'Kinnison', 'processEventClear' },
            reward =
            {
                exp = 200,
                items = { { itemId = bahamut.item.SHEEPSKIN_MITTS } },
            },
            worldMaster = true,
            flags = true,
            checks =
            {
                {
                    name = 'pays nothing while the rounds are still running',
                    run = function(f)
                        f:startAt(0)
                        f:turnIn()
                        assert(#f.rec.rewards == 0,
                            'the rounds phase must not reach the completion reward')
                    end,
                },
                {
                    name = 'pays nothing when the last seer closes the rounds',
                    run = function(f)
                        f:startAt(0)
                        for _, bit in ipairs({ 0, 1, 2, 4 }) do
                            f.owned:setQuestFlag(bit, true)
                        end

                        f:route('Lefwyne', 'processEventLefwyneSpeak')
                        assert(f.owned:getQuestFlag(8) == true,
                            'the last seer should record his own flag')
                        assert(f.rec.transitions[1] ~= nil and
                            f.rec.transitions[1].milestone == 'objectives:complete' and
                            f.rec.transitions[1].prog.to == 243,
                            'the last seer should close the rounds')
                        assert(#f.rec.rewards == 0,
                            'closing the rounds must not pay the completion reward')
                    end,
                },
            },
        },
        {
            name = 'Sleepless in Eorzea',
            id = 110676,
            path = 'scripts/quests/side/Sleepless_in_Eorzea.lua',
            zone = bahamut.zone.ULDAH_209,
            start = 1,
            turnIn = { 'Kukusi', 'processEvent000_2' },
            reward =
            {
                exp = 300,
                items = { { itemId = bahamut.item.COTTON_SHEPHERDS_TUNIC } },
            },
            worldMaster = true,
            flags = true,
            checks =
            {
                {
                    name = 'pays nothing while the cull is still running',
                    run = function(f)
                        f:startAt(0)
                        f:turnIn()
                        assert(#f.rec.rewards == 0,
                            'the cull phase must not reach the completion reward')
                    end,
                },
            },
        },
        {
            name = 'Sniffing Out a Profit',
            id = 110774,
            path = 'scripts/quests/side/Sniffing_Out_a_Profit.lua',
            zone = bahamut.zone.LIMSA_LOMINSA_230,
            start = 1,
            turnIn = { 'Ahldskyf', 'processEvent010' },
            reward =
            {
                exp = 3100,
                items = { { itemId = bahamut.item.GRADE_4_DARK_MATTER, quantity = 2 } },
            },
            worldMaster = true,
            checks =
            {
                {
                    name = 'pays nothing at the Faine handoff',
                    run = function(f)
                        f:startAt(0, bahamut.zone.WESTERN_LA_NOSCEA)
                        f:route('Faine', 'processEvent005')
                        assert(f.rec.transitions[1] ~= nil and
                            f.rec.transitions[1].milestone == 'handoff:event' and
                            f.rec.transitions[1].prog.to == 1,
                            'the Faine talk should carry the task forward')
                        assert(#f.rec.rewards == 0,
                            'only the completion milestone carries a declared reward')
                    end,
                },
            },
        },
        {
            name = 'Sour Grapes',
            id = 110773,
            path = 'scripts/quests/side/Sour_Grapes.lua',
            zone = bahamut.zone.EASTERN_LA_NOSCEA,
            start = 1,
            turnIn = { 'Q_Syzfrusk', 'processEventClear' },
            reward =
            {
                exp = 841,
                items = { { itemId = bahamut.item.LEATHER_POT_HELM } },
            },
            worldMaster = true,
            checks =
            {
                {
                    name = 'pays nothing at the Lolojo handoff',
                    run = function(f)
                        f:startAt(0)
                        f:route('Lolojo', 'processlolojoEvent')
                        assert(f.rec.transitions[1] ~= nil and
                            f.rec.transitions[1].milestone == 'handoff:event' and
                            f.rec.transitions[1].prog.to == 1,
                            'the Lolojo talk should carry the news forward')
                        assert(#f.rec.rewards == 0,
                            'only the completion milestone carries a declared reward')
                    end,
                },
            },
        },
        {
            name = 'Spores on the Brain',
            id = 110765,
            path = 'scripts/quests/side/Spores_on_the_Brain.lua',
            zone = bahamut.zone.GRIDANIA_206,
            start = 1,
            turnIn = { 'Marcette', 'processEvent010' },
            reward =
            {
                exp = 500,
                gil = 5000,
                items = { { itemId = bahamut.item.COTTON_SCARF } },
            },
            worldMaster = true,
        },
        {
            name = 'Stone Deaf',
            id = 110666,
            path = 'scripts/quests/side/Stone_Deaf.lua',
            zone = bahamut.zone.GRIDANIA,
            start = 1,
            turnIn = { 'Kinborow', 'processEventClear' },
            reward =
            {
                exp = 1170,
                gil = 10000,
                items = { { itemId = bahamut.item.COTTON_ACTON } },
            },
            worldMaster = true,
            flags = true,
            checks =
            {
                {
                    name = 'pays nothing while the cull is still running',
                    run = function(f)
                        f:startAt(0)
                        f:turnIn()
                        assert(#f.rec.rewards == 0,
                            'the cull phase must not reach the completion reward')
                    end,
                },
                {
                    name = 'pays the same single reward from the Gridania 206 copy',
                    run = function(f)
                        f.player._zoneId = bahamut.zone.GRIDANIA_206
                        f:turnIn()
                        assert(#f.rec.rewards == 1 and f.rec.rewards[1].exp == 1170,
                            'the zone 206 turn-in should pay the declared reward once')
                        assert(f.player._completed[f.row.id] == true,
                            'the zone 206 turn-in should complete the quest')
                        f:turnIn()
                        assert(#f.rec.rewards == 1,
                            'a replayed zone 206 turn-in must not pay the reward again')
                    end,
                },
            },
        },
        {
            name = 'The Customer Comes First',
            id = 110679,
            path = 'scripts/quests/side/The_Customer_Comes_First.lua',
            zone = bahamut.zone.LIMSA_LOMINSA_230,
            start = 2,
            turnIn = { 'Haldberk', 'processEvent010_1' },
            reward =
            {
                exp = 2661,
                items = { { itemId = bahamut.item.MYTHRIL_SPECTACLES } },
            },
            completeFrom = 2,
            completeTo = 3,
            worldMaster = true,
            flags = 'readonly',
            counter = true,
            checks =
            {
                {
                    name = 'pays nothing at the order handoff or the final cull',
                    run = function(f)
                        f:startAt(0)
                        f:route('Haldberk', 'processEvent005_1')
                        assert(f.rec.transitions[1] ~= nil and
                            f.rec.transitions[1].milestone == 'phase:handoff',
                            'the Haldberk handoff should apply the handoff milestone')
                        f.owned._counter = f.quest.OBJECTIVE_AMOUNT - 1
                        f.quest.onKillBNpc(f.player, f.owned,
                            bahamut.bnpcClass.STORMCRY_BOATSWAIN)
                        assert(f.rec.transitions[2] ~= nil and
                            f.rec.transitions[2].milestone == 'objectives:complete' and
                            f.rec.transitions[2].cause == 'immediate',
                            'the last cull should apply the objectives milestone')
                        assert(#f.rec.rewards == 0,
                            'only the completion milestone carries a declared reward')
                    end,
                },
            },
        },
        {
            name = 'The Ink Thief',
            id = 110838,
            path = 'scripts/quests/side/The_Ink_Thief.lua',
            zone = bahamut.zone.LIMSA_LOMINSA,
            start = 1,
            turnIn = { 'Mytesyn', 'processEvent_020' },
            reward = { exp = 200 },
            worldMaster = true,
            flags = 'readonly',
            message = 'scalar',
            checks =
            {
                {
                    name = 'hands over the inkwell as the item milestone reward',
                    run = function(f)
                        f:startAt(0)
                        f:route('Sweetnix', 'processEvent_010')
                        assert(f.rec.transitions[1] ~= nil and
                            f.rec.transitions[1].milestone == 'phase:item',
                            'the Sweetnix beat should apply the item milestone')
                        assert(#f.rec.rewards == 1 and #f.rec.rewards[1].items == 1 and
                            f.rec.rewards[1].items[1].itemId == bahamut.item.INKWELL and
                            f.rec.rewards[1].exp == nil,
                            'the Sweetnix beat should pay only the inkwell')
                    end,
                },
                {
                    name = 'refuses the handover with a full bag and hands over the inkwell later',
                    run = function(f)
                        withPackage(f, bahamut.item.POTION,
                            function(bag, messages)
                                f:startAt(0)
                                f:route('Sweetnix', 'processEvent_010')
                                assert(f.owned._prog == 0 and #bag.added == 0 and f.npc.graphic == nil,
                                    'a full bag must keep the phase, the inkwell and the marker')
                                assert(#messages == 1 and messages[1] == bahamut.gameMessage.INVENTORY_FULL,
                                    'a refused handover must say the bag is full')

                                bag.stacks = {}
                                f:route('Sweetnix', 'processEvent_010')
                                assert(f.owned._prog == 1 and #bag.added == 1 and
                                    bag.added[1] == bahamut.item.INKWELL and #messages == 2 and
                                    messages[2] == bahamut.gameMessage.OBTAIN_ITEM and f.npc.graphic == 0x0,
                                    'a later handover with room must give the inkwell once')
                            end)
                    end,
                },
            },
        },
        {
            name = 'The Penultimate Prank',
            id = 110658,
            path = 'scripts/quests/side/The_Penultimate_Prank.lua',
            zone = bahamut.zone.GRIDANIA,
            start = 1,
            turnIn = { 'Nicoliaux', 'processEvent020' },
            reward =
            {
                exp = 2661,
                items = { { itemId = bahamut.item.BOARSKIN_CRAKOWS } },
            },
            worldMaster = true,
            counter = true,
            checks =
            {
                {
                    name = 'pays nothing for the objective kill that ends the cull',
                    run = function(f)
                        f:startAt(0)
                        f.owned._counter = f.quest.OBJECTIVE_AMOUNT - 1
                        local result = f.quest.onKillBNpc(f.player, f.owned,
                            bahamut.bnpcClass.AURORA_ANGLER)
                        assert(result == 'applied',
                            'the eighth angler should apply the objective transition')
                        assert(#f.rec.rewards == 0,
                            'the counter-gated objective beat must not pay a declared reward')
                        assert(f.owned._prog == 1 and
                            f.owned._counter == f.quest.OBJECTIVE_AMOUNT,
                            'the objective transition should project the full journal count')
                    end,
                },
            },
        },
        {
            name = 'The Search for Sicksa',
            id = 110659,
            path = 'scripts/quests/side/The_Search_for_Sicksa.lua',
            zone = bahamut.zone.GRIDANIA_206,
            start = 1,
            turnIn = { 'Beli', 'processEventAfter' },
            reward =
            {
                exp = 300,
                items = { { itemId = bahamut.item.DODOSKIN_SUBLIGAR } },
            },
            worldMaster = true,
            flags = 'readonly',
            counter = true,
            checks =
            {
                {
                    name = 'pays nothing at the final marmot cull',
                    run = function(f)
                        f:startAt(0)
                        f.owned._counter = f.quest.OBJECTIVE_AMOUNT - 1
                        f.quest.onKillBNpc(f.player, f.owned,
                            bahamut.bnpcClass.BRISTLETAIL_MARMOT)
                        assert(f.rec.transitions[1] ~= nil and
                            f.rec.transitions[1].milestone == 'objectives:complete' and
                            f.rec.transitions[1].cause == 'immediate' and
                            f.rec.transitions[1].journal.counters[0] ==
                            f.quest.OBJECTIVE_AMOUNT,
                            'the last cull should apply the objectives milestone with the full count')
                        assert(#f.rec.rewards == 0,
                            'only the completion milestone carries a declared reward')
                    end,
                },
            },
        },
        {
            name = 'The Tug of the Whorl',
            id = 110653,
            path = 'scripts/quests/side/The_Tug_of_the_Whorl.lua',
            zone = bahamut.zone.LIMSA_LOMINSA_230,
            start = 1,
            turnIn = { 'Ginnade', 'processEvent060' },
            reward =
            {
                exp = 200,
                items = { { itemId = bahamut.item.DODOSKIN_POT_HELM } },
            },
            worldMaster = true,
            flags = true,
            checks =
            {
                {
                    name = 'holds its Ferdillaix beats at the default tier',
                    run = function(f)
                        f:startAt(0)
                        local pinned = 0
                        for _, section in ipairs(f.quest.sections) do
                            local npcs = section[bahamut.zone.LIMSA_LOMINSA_230]
                            if npcs ~= nil and npcs.Ferdillaix ~= nil then
                                assert(section.priority == bahamut.questPriority.DEFAULT,
                                    'Ferdillaix beats must stay below the Food for Thought tier')
                                pinned = pinned + 1
                            end
                        end

                        assert(pinned == 2,
                            'both Ferdillaix sections should be pinned, saw ' .. tostring(pinned))
                    end,
                },
                {
                    name = 'pays nothing when the last informant closes the objective',
                    run = function(f)
                        f:startAt(0)
                        for bit = 0, 3 do
                            f.owned._flags[bit] = true
                        end

                        f:route('Arnegis', 'processEvent050')
                        assert(f.owned._flags[4] == true,
                            'the Arnegis beat should record its own flag')
                        assert(f.rec.transitions[1] ~= nil and
                            f.rec.transitions[1].milestone == 'objectives:complete',
                            'the last informant should apply the objectives milestone')
                        assert(#f.rec.rewards == 0,
                            'only the completion milestone carries a declared reward')
                    end,
                },
            },
        },
        {
            name = 'The Ultimate Prank',
            id = 110660,
            path = 'scripts/quests/side/The_Ultimate_Prank.lua',
            zone = bahamut.zone.GRIDANIA,
            start = 3,
            turnIn = { 'Nicoliaux', 'processEvent020' },
            reward =
            {
                exp = 3360,
                items = { { itemId = bahamut.item.LINEN_TROUSERS } },
            },
            worldMaster = true,
            counter = true,
            checks =
            {
                {
                    name = 'pays nothing on the Sylbyrt beats that only move the journal',
                    run = function(f)
                        f:startAt(0)
                        f:route('Sylbyrt', 'processEvent000')
                        assert(f.rec.transitions[1].milestone == 'phase:prank' and
                            f.owned._prog == 1,
                            'the Sylbyrt beat should open the wight cull')
                        assert(#f.rec.rewards == 0,
                            'a beat with no declared reward must not pay one')
                        f.owned._prog = 2
                        f.player._charVars['Quest[' .. f.row.id .. ']Prog'] = 2
                        f:route('Sylbyrt', 'processEvent010')
                        assert(f.rec.transitions[2].milestone == 'phase:final' and
                            f.owned._prog == 3,
                            'reporting the cull should send the player back to Nicoliaux')
                        assert(#f.rec.rewards == 0,
                            'the cull report must not pay the turn-in reward')
                    end,
                },
            },
        },
        {
            name = 'The Usual Suspect',
            id = 110849,
            path = 'scripts/quests/side/The_Usual_Suspect.lua',
            zone = bahamut.zone.ULDAH,
            start = 1,
            turnIn = { 'Otopa_Pottopa', 'processEvent_020' },
            reward = { exp = 500 },
            flags = 'readonly',
            message = 'scalar',
            itemPackage = 'noop',
            worldMaster = true,
            checks =
            {
                {
                    name = 'pays nothing at the Gauwyn lead',
                    run = function(f)
                        f:startAt(0)
                        f:route('Gauwyn_The_Gannet', 'processEvent_010')
                        assert(f.rec.transitions[1] ~= nil and
                            f.rec.transitions[1].milestone == 'phase:clue',
                            'the Gauwyn beat should apply the clue milestone')
                        assert(#f.rec.rewards == 0,
                            'only the completion milestone carries a declared reward')
                    end,
                },
                {
                    name = 'keeps its inline notice message only when the turn-in applies',
                    run = function(f)
                        f:turnIn()
                        assert(f.rec.messages[1] == 51148,
                            'the turn-in should keep its inline notice message')
                        f:startAt(f.row.start)
                        f.owned._prog = 9
                        f:turnIn()
                        assert(#f.rec.messages == 0,
                            'a rejected completion must not send the notice')
                    end,
                },
            },
        },
        {
            name = 'Till Death Do Us Part',
            id = 110638,
            path = 'scripts/quests/side/Till_Death_Do_Us_Part.lua',
            zone = bahamut.zone.LIMSA_LOMINSA_230,
            start = 1,
            turnIn = { 'Hlahono', 'processEventAfter' },
            reward =
            {
                exp = 1440,
                items = { { itemId = bahamut.item.DODOSKIN_WRISTBANDS } },
            },
            worldMaster = true,
            counter = true,
            checks =
            {
                {
                    name = 'pays nothing for the objective kill that ends the cull',
                    run = function(f)
                        f:startAt(0)
                        f.owned._counter = f.quest.OBJECTIVE_AMOUNT - 1
                        local result = f.quest.onKillBNpc(f.player, f.owned,
                            bahamut.bnpcClass.MUSK_ROSELING)
                        assert(result == 'applied',
                            'the eighth roseling should apply the objective transition')
                        assert(#f.rec.rewards == 0,
                            'the counter-gated objective beat must not pay a declared reward')
                        assert(f.owned._prog == 1 and
                            f.owned._counter == f.quest.OBJECTIVE_AMOUNT,
                            'the objective transition should project the full journal count')
                    end,
                },
            },
        },
        {
            name = 'Trading Tongueflaps',
            id = 110771,
            path = 'scripts/quests/side/Trading_Tongueflaps.lua',
            zone = bahamut.zone.LIMSA_LOMINSA,
            start = 1,
            turnIn = { 'Sweetnix_Rosycheeks', 'processEvent020' },
            reward =
            {
                exp = 200,
                gil = 2500,
                items = { { itemId = bahamut.item.HEMPEN_ACTON } },
            },
            worldMaster = true,
            checks =
            {
                {
                    name = 'pays nothing at the Ryssfloh handoff',
                    run = function(f)
                        f:startAt(0, bahamut.zone.LOWER_LA_NOSCEA)
                        f:route('Ryssfloh', 'processEvent010')
                        assert(f.rec.transitions[1] ~= nil and
                            f.rec.transitions[1].milestone == 'handoff:event' and
                            f.rec.transitions[1].prog.to == 1,
                            'the Ryssfloh talk should carry the gossip forward')
                        assert(#f.rec.rewards == 0,
                            'only the completion milestone carries a declared reward')
                    end,
                },
            },
        },
        {
            name = 'Waste Not Want Not',
            id = 110828,
            path = 'scripts/quests/side/Waste_Not_Want_Not.lua',
            zone = bahamut.zone.GRIDANIA,
            start = 1,
            turnIn = { 'Vkorolon', 'processEvent_020' },
            reward = { exp = 200 },
            worldMaster = true,
            flags = true,
            message = 'varargs',
            packets = true,
            attention = true,
            checks =
            {
                {
                    name = 'uses canonical public keys for world marker lookups',
                    run = function(f)
                        f.quest.onAbandonQuest(f.player)
                        assert(f.rec.worldLookups[1] == 'Vkorolon' and
                            f.rec.worldLookups[2] == 'Pfarahr',
                            'Waste Not Want Not marker lookups should use the SQL keys Vkorolon and Pfarahr')
                        assert(f.rec.worldActors.Pfarahr.graphic == bahamut.questGraphic.NONE,
                            'Pfarahr marker should be cleared through the canonical actor')
                    end,
                },
                {
                    name = 'announces the Pfarahr delivery without paying the turn-in reward',
                    run = function(f)
                        f:startAt(0)
                        f:route('Pfarahr', 'processEvent_010')
                        assert(f.rec.transitions[1].milestone == 'phase:report' and
                            f.owned._prog == 1,
                            'the Pfarahr beat should send the player back to Vkorolon')
                        assert(#f.rec.rewards == 0,
                            'the delivery beat must not pay the turn-in reward')
                        -- xivl-captures:derived/payload_samples.json, 0x0167 war_quest_update2.pcapng
                        local line = f.rec.messages[1]
                        assert(#f.rec.messages == 1 and line[1] == 4 and line[3] == 25225 and
                            line[4] == 32 and line[5] == 110828,
                            'the delivery beat should announce the journal update')
                        assert(#f.rec.packets == 1 and f.rec.packets[1] == 'attention',
                            'the delivery beat should send the attention packet')
                        assert(f.npc.graphic == 0x0,
                            'the delivery beat should clear the Pfarahr marker')
                    end,
                },
                {
                    name = 'announces nothing when the delivery transition does not apply',
                    run = function(f)
                        f:startAt(0)
                        f.owned._prog = 9
                        f:route('Pfarahr', 'processEvent_010')
                        assert(#f.rec.transitions == 0 and #f.rec.messages == 0 and
                            #f.rec.packets == 0,
                            'a delivery that did not apply must not announce a journal update')
                    end,
                },
            },
        },
        {
            name = 'What a Pirate Wants',
            id = 110746,
            path = 'scripts/quests/side/What_a_Pirate_Wants.lua',
            zone = bahamut.zone.LIMSA_LOMINSA_230,
            start = 1,
            turnIn = { 'Hasthwab', 'processEvent_010' },
            reward =
            {
                exp = 500,
                items = { { itemId = bahamut.item.COTTON_TABARD } },
            },
            worldMaster = true,
            message = 'scalar',
            itemPackage = 'pirate',
            checks =
            {
                {
                    name = 'uses canonical public keys for world marker lookups',
                    run = function(f)
                        f.quest.onAbandonQuest(f.player)
                        assert(f.rec.worldLookups[1] == 'Baderon' and
                            f.rec.worldLookups[2] == 'Tefh_Moshroca' and
                            f.rec.worldLookups[3] == 'Hasthwab',
                            'What a Pirate Wants marker lookups should use the SQL keys Baderon, Tefh_Moshroca, and Hasthwab')
                        assert(f.rec.worldActors.Hasthwab.graphic == bahamut.questGraphic.NONE,
                            'Hasthwab marker should be cleared through the canonical actor')
                    end,
                },
                {
                    name = 'hands over the rum inline without paying the turn-in reward',
                    run = function(f)
                        f:startAt(0)
                        f:route('Tefh_Moshroca', 'processEvent_005')
                        assert(f.rec.transitions[1].milestone == 'phase:rum' and
                            f.owned._prog == 1,
                            'the Tefh Moshroca beat should open the delivery')
                        assert(#f.rec.rewards == 0,
                            'the rum beat must not pay the turn-in reward')
                        assert(#f.rec.items == 1 and
                            f.rec.items[1].itemId == bahamut.item.RADZ_AT_HAN_RESERVE and
                            f.rec.items[1].count == 1 and
                            f.rec.items[1].container == bahamut.inventoryLocation.NORMAL,
                            'the rum beat should hand over exactly one bottle')
                        assert(#f.rec.messages == 1 and f.rec.messages[1] == 25117,
                            'the rum beat should announce the obtained item')
                        assert(f.npc.graphic == 0x0,
                            'the rum beat should clear the Tefh Moshroca marker')
                    end,
                },
                {
                    name = 'refuses the collection with a full bag and hands over the rum later',
                    run = function(f)
                        withPackage(f, bahamut.item.POTION,
                            function(bag, messages)
                                f:startAt(0)
                                f:route('Tefh_Moshroca', 'processEvent_005')
                                assert(f.owned._prog == 0 and #f.rec.transitions == 0 and #bag.added == 0 and
                                    f.npc.graphic == nil, 'a full bag must keep the phase, the rum and the marker')
                                assert(#messages == 1 and messages[1] == bahamut.gameMessage.INVENTORY_FULL,
                                    'a refused collection must say the bag is full')

                                bag.stacks = {}
                                f:route('Tefh_Moshroca', 'processEvent_005')
                                assert(f.owned._prog == 1 and #bag.added == 1 and
                                    bag.added[1] == bahamut.item.RADZ_AT_HAN_RESERVE and #messages == 2 and
                                    messages[2] == bahamut.gameMessage.OBTAIN_KEY_ITEM and f.npc.graphic == 0x0,
                                    'a later collection with room must give one bottle with its key item line')
                            end)
                    end,
                },
                {
                    name = 'hands over no rum when the collection transition does not apply',
                    run = function(f)
                        f:startAt(0)
                        f.owned._prog = 9
                        f:route('Tefh_Moshroca', 'processEvent_005')
                        assert(#f.rec.transitions == 0 and #f.rec.items == 0 and
                            #f.rec.messages == 0,
                            'a collection that did not apply must not hand over a bottle')
                    end,
                },
            },
        },
    }

    local function makeEnv(row, rec)
        local env = { _G = nil }
        env._G = env
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'math', 'print', 'assert',
                'setmetatable', 'getmetatable', 'unpack', 'coroutine',
            }) do
            env[name] = _G[name]
        end

        env.bahamut = bahamut
        env.Quest = Quest
        env.getStaticActor = function(actorName)
            return { _actor = actorName }
        end
        env.getWorldManager = function()
            return
            {
                getActorInWorldByUniqueId = function(_self, actorName)
                    rec.worldLookups[#rec.worldLookups + 1] = actorName
                    return rec.worldActors[actorName]
                end,
                warpToPrivateArea = function() end,
                warpToPublicArea = function() end,
                changeZone = function(_self, _player, area, level, spawnType, x, y, z, rotation, zoneId)
                    if row.zoneChanges then
                        env._zoneChanges[#env._zoneChanges + 1] =
                        {
                            zoneId = zoneId, args = { area, level, spawnType, x, y, z, rotation },
                        }
                    end
                end,
            }
        end
        if row.zoneChanges then
            env._zoneChanges = rec.zoneChanges
        end

        if row.worldMaster then
            env.getWorldMaster = function() return {} end
        end

        env.callClientFunction = function(player, functionName, ...)
            if row.mode == 'dodo' then
                rec.events[#rec.events + 1] =
                {
                    name = functionName, args = { ... },
                }
                return coroutine.yield('_WAIT_EVENT', player)
            end

            if row.mode == 'food' then
                local args = { ... }
                local label = tostring(functionName)
                if functionName == 'delegateEvent' and args[3] then
                    label = label .. ':' .. tostring(args[3])
                end

                rec.calls[#rec.calls + 1] = label
            end

            return 1
        end
        if row.attention then
            -- Only the real attentionMessage; events.lua also defines client-call verbs.
            local scratch = setmetatable({}, { __index = env })
            local chunk = assert(loadfile('scripts/globals/events.lua'))
            setfenv(chunk, scratch)
            chunk()
            env.attentionMessage = rawget(scratch, 'attentionMessage')
        end

        if row.mode == 'food' then
            env.attentionMessage = function(_player, textId, ...)
                rec.calls[#rec.calls + 1] = 'attentionMessage:' .. tostring(textId)
            end
        end

        return env
    end

    local function makeOwnedQuest(row, rec)
        local owned =
        {
            _prog = 0,
            _phase = 0,
        }
        if row.counter then
            owned._counter = 0
        end

        if row.flags == true or row.flags == 'readonly' then
            owned._flags = {}
        end

        if row.markers then
            owned._markers = {}
            owned._transition = nil
        end

        if row.mode == 'food' then
            owned._flags = {}
            owned._charVars = {}
            owned._counterBase = {}
            owned._counterInc = {}
        end

        function owned:getPhase()
            return self._phase
        end
        function owned:saveData()
            if row.mode == 'food' then
                for counter, amount in pairs(self._counterInc) do
                    self._counterBase[counter] =
                        (self._counterBase[counter] or 0) + amount
                end

                self._counterInc = {}
            end
        end
        function owned:updateENpcs() end
        if row.flags == true then
            function owned:getQuestFlag(bit)
                return self._flags ~= nil and self._flags[bit] == true
            end
            function owned:setQuestFlag(bit, value)
                self._flags = self._flags or {}
                self._flags[bit] = value
            end
        elseif row.flags == 'readonly' then
            function owned:getQuestFlag()
                return false
            end
        end

        if row.mode == 'food' then
            function owned:getQuestFlag()
                return false
            end
            function owned:getCharVar(name)
                return self._charVars[name] or 0
            end
            function owned:setCharVar(name, value)
                self._charVars[name] = value
            end
            function owned:incrementCharVar(name, delta)
                self:setCharVar(name, self:getCharVar(name) + delta)
            end
        end

        if row.counter then
            function owned:getCounter(counter)
                if row.counterGuard then
                    assert(counter == 0, 'Dodo should use counter 0')
                end

                if row.mode == 'food' then
                    return self._counterBase[counter] or 0
                end

                return self._counter
            end
            function owned:incrementCounter(counter, amount)
                if row.counterGuard then
                    assert(counter == 0 and amount == 1,
                        'Dodo should increment counter 0 by one')
                end

                if row.mode == 'food' then
                    self._counterInc[counter] =
                        (self._counterInc[counter] or 0) + amount
                else
                    self._counter = self._counter + amount
                end
            end
        end

        function owned:transition(spec)
            if row.markers then
                self._transition = spec
                if self._markers[spec.milestone] then
                    return 'alreadyApplied'
                end
            end

            if self._prog ~= spec.prog.from then
                return 'preconditionFailed'
            end

            if row.mode == 'food' and self._phase ~= spec.prog.from then
                return 'preconditionFailed'
            end

            self._prog = spec.prog.to
            self._phase = spec.journal and spec.journal.phase or self._phase
            if spec.journal and spec.journal.counters then
                local count = spec.journal.counters[0]
                if count ~= nil and self._counter ~= nil then
                    self._counter = count
                end

                if row.mode == 'food' then
                    for counter, value in pairs(spec.journal.counters) do
                        self._counterBase[counter] = value
                    end
                end
            end

            if row.markers then
                self._markers[spec.milestone] = true
            end

            if self._player then
                self._player._charVars['Quest[' .. row.id .. ']Prog'] = self._prog
            end

            rec.transitions[#rec.transitions + 1] = spec
            return 'applied'
        end
        return owned
    end

    local function makePlayer(row, owned, rec)
        local player =
        {
            _charVars = {},
            _completed = {},
            _zoneId = row.zone,
        }
        if row.mode == 'dodo' then
            player._quests = {}
            player._eventName = nil
        end

        if row.mode == 'food' then
            player._eventName = 'emoteDefault1'
            player._completed = {}
        end

        function player:getZoneId()
            return self._zoneId
        end
        function player:getEventType()
            if row.mode == 'food' then return 3 end

            if row.mode == 'dodo' then return 1 end

            return nil
        end
        function player:getEventName()
            return self._eventName
        end
        function player:getEventResult()
            return nil
        end
        function player:hasQuest(questId)
            if row.mode == 'dodo' then
                return self._quests[questId] ~= nil
            end

            if row.mode == 'food' then
                return questId == row.id
            end

            return questId == row.id and self._completed[questId] ~= true
        end
        function player:getQuest(questId)
            if row.mode == 'dodo' then
                return self._quests[questId]
            end

            if row.mode == 'food' and questId ~= nil then
                owned._questId = questId
            end

            return owned
        end
        function player:addQuest(questId)
            assert(row.mode == 'dodo' or row.mode == 'food')
            self._quests = self._quests or {}
            self._quests[questId] = owned
            owned._player = self
        end
        function player:completeQuest(questId)
            self._completed[questId] = true
            if self._quests ~= nil then
                self._quests[questId] = nil
            end
        end
        function player:hasCompletedQuest(questId)
            return self._completed[questId] == true
        end
        function player:getCharVar(name)
            return self._charVars[name] or 0
        end
        function player:setCharVar(name, value)
            self._charVars[name] = value
        end
        if row.mode == 'food' then
            function player:getClassLevel()
                return 20
            end
        elseif row.mode == 'dodo' then
            function player:getClassLevel()
                return 20
            end
            function player:isDiscipleOfWar()
                return true
            end
            function player:isDiscipleOfMagic()
                return false
            end
        end

        if row.message == 'tuple' then
            function player:sendGameMessage(_master, messageId, ...)
                rec.messages[#rec.messages + 1] =
                {
                    id = messageId, args = { ... },
                }
            end
        elseif row.message == 'scalar' then
            function player:sendGameMessage(_master, messageId)
                rec.messages[#rec.messages + 1] = messageId
            end
        elseif row.message == 'varargs' then
            function player:sendGameMessage(...)
                rec.messages[#rec.messages + 1] = { select('#', ...), ... }
            end
        elseif row.message == 'playerTuple' then
            player._messages = {}
            function player:sendGameMessage(_master, messageId, _logType, ...)
                self._messages[#self._messages + 1] =
                {
                    id = messageId, args = { ... },
                }
            end
        end

        if row.packets then
            function player:sendUserData(kind)
                rec.packets[#rec.packets + 1] = kind
            end
        end

        if row.itemPackage == 'pirate' then
            function player:getItemPackage(container)
                return
                {
                    addItem = function(_self, itemId, count)
                        rec.items[#rec.items + 1] =
                        {
                            container = container, itemId = itemId, count = count,
                        }
                    end,
                }
            end
        elseif row.itemPackage == 'mysteries' then
            player._itemsAdded = {}
            function player:getItemPackage()
                return
                {
                    addItem = function(_self, itemId, count, quality)
                        self._itemsAdded[#self._itemsAdded + 1] =
                        {
                            id = itemId, count = count, quality = quality,
                        }
                    end,
                }
            end
        elseif row.itemPackage == 'noop' then
            function player:getItemPackage()
                return
                {
                    hasItem = function() return false end,
                    addItem = function() end,
                }
            end
        end

        if row.mode == 'dodo' then
            function player:runEventFunction(functionName, ...)
                rec.events[#rec.events + 1] =
                {
                    name = functionName, args = { ... },
                }
            end
        end

        owned._player = player
        return player
    end

    local function makeNpc()
        return
        {
            setQuestGraphic = function(self, _player, graphic)
                self.graphic = graphic
            end,
        }
    end

    local function makeFixture(row, prog, zoneId)
        bahamut.questDispatch.reset()
        bahamut.quest._byQuestId = {}
        local rec =
        {
            transitions = {},
            rewards = {},
            messages = {},
            items = {},
            packets = {},
            zoneChanges = {},
            calls = {},
            events = {},
            worldActors = {},
            worldLookups = {},
        }
        for _, actorName in ipairs(
            {
                'Abelard', 'Baderon', 'Hasthwab', 'Mumukiya', 'Pfarahr',
                'Tefh_Moshroca', 'Vkorolon',
            }) do
            local name = actorName
            rec.worldActors[name] =
            {
                actorName = name,
                setQuestGraphic = function(self, _player, graphic)
                    self.graphic = graphic
                end,
            }
        end

        bahamut.questReward =
        {
            check = function() return bahamut.invError.SUCCESS end,
            grant = function(_player, reward)
                rec.rewards[#rec.rewards + 1] = reward
            end,
        }
        local env = makeEnv(row, rec)
        local chunk, err = loadfile(row.path)
        assert(chunk, 'failed to load ' .. row.path .. ': ' .. tostring(err))
        setfenv(chunk, env)
        bahamut.test.questScene.load(env)
        local quest = chunk()
        assert(type(quest) == 'table', row.name .. ' must return a quest table')
        local owned = makeOwnedQuest(row, rec)
        local player = makePlayer(row, owned, rec)
        if row.mode == 'dodo' then
            player._charVars['Quest[' .. row.id .. ']Prog'] = prog or 0
        else
            owned._prog = prog or 0
            owned._phase = prog or 0
            player._charVars['Quest[' .. row.id .. ']Prog'] = prog or 0
        end

        if zoneId ~= nil then
            player._zoneId = zoneId
        end

        local npc = makeNpc()
        local fixture =
        {
            row = row,
            env = env,
            quest = quest,
            player = player,
            owned = owned,
            npc = npc,
            rec = rec,
        }
        function fixture:route(actor, eventName)
            return bahamut.questDispatch.tryRouteEventFinish(
                self.player, self.npc, actor, eventName)
        end
        function fixture:turnIn()
            return self:route(self.row.turnIn[1], self.row.turnIn[2])
        end
        function fixture:startAt(nextProg, nextZone)
            self.rec.transitions = {}
            self.rec.rewards = {}
            self.rec.messages = {}
            self.rec.items = {}
            self.rec.packets = {}
            self.rec.zoneChanges = {}
            self.rec.calls = {}
            self.rec.events = {}
            self.owned._prog = nextProg or 0
            self.owned._phase = nextProg or 0
            self.owned._counter = self.owned._counter or 0
            self.player._charVars['Quest[' .. self.row.id .. ']Prog'] = nextProg or 0
            self.player._completed = {}
            if self.player._quests ~= nil then
                self.player._quests = {}
            end

            self.player._zoneId = nextZone or self.row.zone
            if self.env._zoneChanges then
                self.env._zoneChanges = self.rec.zoneChanges
            end
        end
        return fixture
    end

    local function runCompletion(row)
        local fixture = makeFixture(row, row.start)
        fixture:turnIn()
        assert(#fixture.rec.rewards == 1,
            row.name .. ' turn-in should pay its declared reward once, paid ' ..
            tostring(#fixture.rec.rewards) .. ' times')
        local reward = fixture.rec.rewards[1]
        assert(reward.exp == row.reward.exp and reward.gil == row.reward.gil and
            reward.seal_company == row.reward.seal_company and
            reward.seal_amount == row.reward.seal_amount,
            row.name .. ' should keep its retail reward amounts')
        if row.reward.items ~= nil then
            assert(reward.items ~= nil and #reward.items == #row.reward.items,
                row.name .. ' should declare its retail item rewards')
            for index, item in ipairs(row.reward.items) do
                assert(reward.items[index].itemId == item.itemId,
                    row.name .. ' should keep its retail item reward ids')
            end
        else
            assert(reward.items == nil,
                row.name .. ' declares item rewards its census row does not list')
        end

        assert(fixture.rec.transitions[1].milestone == 'completion:event' and
            fixture.rec.transitions[1].cause == 'eventFinish',
            row.name .. ' turn-in should apply the completion milestone')
        local expectedFrom = row.completeFrom or row.start
        local expectedTo = row.completeTo or (expectedFrom + 1)
        assert(fixture.rec.transitions[1].prog.from == expectedFrom and
            fixture.rec.transitions[1].prog.to == expectedTo,
            row.name .. ' turn-in should preserve its completion phase transition')
        assert(fixture.player._completed[row.id] == true and
            fixture.npc.graphic == 0x0,
            row.name .. ' turn-in should complete the quest and clear the marker')
        if row.message == 'tuple' then
            assert(#fixture.rec.messages == 1 and fixture.rec.messages[1].id == 51148 and
                fixture.rec.messages[1].args[3] == 1070,
                'In Plain Sight turn-in should keep its aetheryte message after the reward')
        end

        fixture:turnIn()
        assert(#fixture.rec.rewards == 1,
            row.name .. ' replayed turn-in must not pay the reward again')
        return fixture
    end

    local function runRejectedCompletion(row)
        local fixture = makeFixture(row, row.start)
        fixture.owned._prog = 9
        fixture:turnIn()
        assert(#fixture.rec.rewards == 0,
            row.name .. ' rejected completion must not pay the reward')
        assert(fixture.player._completed[row.id] ~= true and
            fixture.npc.graphic == nil,
            row.name .. ' rejected completion must not close the quest')
    end

    local function runFood(row)
        local informants =
        {
            'Aergwynt', 'Ferdillaix', 'Buburoon', 'Rbaharra', 'Fufuna',
        }
        local function psych(fixture, npcName, eventName)
            fixture.player._eventName = eventName or 'emoteDefault1'
            return bahamut.questDispatch.tryRouteEvent(
                fixture.player, fixture.npc, npcName)
        end

        it('Food for Thought: a /psych at an informant records that informant', function()
            local fixture = makeFixture(row)
            assert(psych(fixture, 'Aergwynt') == true,
                'psych at Aergwynt should route')
            assert(fixture.owned:getCharVar('Quest[' .. row.id .. ']PsychedAergwynt') == 1,
                'Aergwynt flag should be set as a named CharVar')
            local sawResult = false
            for _, call in ipairs(fixture.rec.calls) do
                if call == 'delegateEvent:processEventAergwynt' then
                    sawResult = true
                end
            end

            assert(sawResult, 'psych should play the Aergwynt result event')
        end)

        it('Food for Thought: uses the class-scoped level getter for eligibility', function()
            local fixture = makeFixture(row)
            local classLevelCalls = 0
            local player =
            {
                hasQuest = function() return false end,
                hasCompletedQuest = function() return false end,
                getClassLevel = function()
                    classLevelCalls = classLevelCalls + 1
                    return 20
                end,
            }
            assert(fixture.quest.canAcceptQuest(player) == true,
                'level 20 should satisfy Food for Thought eligibility')
            assert(classLevelCalls == 1,
                'Food for Thought eligibility should call getClassLevel')
        end)

        it('Food for Thought: a repeat /psych at the same informant is a no-op', function()
            local fixture = makeFixture(row)
            psych(fixture, 'Aergwynt')
            fixture.owned:saveData()
            local before = fixture.owned:getCounter(0)
            assert(psych(fixture, 'Aergwynt') == false,
                'repeat psych should not route to an onEmote')
            fixture.owned:saveData()
            assert(fixture.owned:getCounter(0) == before,
                'repeat psych must not increment the counter again')
        end)

        it('Food for Thought: psyching all five informants advances to the return phase', function()
            local fixture = makeFixture(row)
            for i, name in ipairs(informants) do
                assert(psych(fixture, name) == true,
                    'psych at ' .. name .. ' should route')
                fixture.owned:saveData()
                if i < #informants then
                    assert(fixture.owned:getPhase() == 0,
                        'should still be collecting after ' .. i .. ' of 5')
                end
            end

            assert(fixture.owned:getPhase() == 1,
                'all five psyched should advance to phase 1 (return to Dympna)')
            assert(fixture.rec.transitions[1] ~= nil and
                fixture.rec.transitions[1].cause == 'coroutineComplete',
                'the fifth psych resumes on the delegateEvent coroutine')
        end)

        it('Food for Thought: a non-psych emote does not count an informant', function()
            local fixture = makeFixture(row)
            assert(psych(fixture, 'Aergwynt', 'emoteDefault2') == true,
                'a kind-3 emote still routes to onEmote')
            assert(fixture.owned:getCharVar('Quest[' .. row.id .. ']PsychedAergwynt') == 0,
                'a non-psych emote must not record the informant')
        end)

        it('Food for Thought: the Dympna turn-in pays the declared reward exactly once', function()
            local fixture = makeFixture(row, 1)
            fixture.owned._phase = 1
            fixture.owned._prog = 1
            fixture.player._charVars['Quest[' .. row.id .. ']Prog'] = 1
            fixture.player._eventName = 'processEventClear'
            fixture:route('Dympna', 'processEventClear')
            assert(#fixture.rec.rewards == 1,
                'the turn-in should pay the declared reward once')
            local reward = fixture.rec.rewards[1]
            assert(reward.exp == row.reward.exp and reward.gil == row.reward.gil and
                reward.seal_company == row.reward.seal_company and
                reward.seal_amount == row.reward.seal_amount,
                'the turn-in should pay the declared Food for Thought amounts')
            assert(fixture.player._completed[row.id] == true and
                fixture.owned:getPhase() == 2,
                'the turn-in should complete the quest and advance to phase 2')
            fixture.player._completed[row.id] = nil
            fixture.player._charVars['Quest[' .. row.id .. ']Prog'] = 1
            fixture:route('Dympna', 'processEventClear')
            assert(#fixture.rec.rewards == 1,
                'a replayed turn-in must not pay the reward again')
        end)
    end

    local function runDodo(row)
        local dodoClass = bahamut.bnpcClass.STUFFED_DODO
        local function resumeEvent(fixture, eventName, answer)
            local outcome
            fixture.player._eventName = eventName
            local co = coroutine.create(function()
                outcome = bahamut.questDispatch.tryRouteEvent(
                    fixture.player, fixture.npc, 'Ubokhn')
            end)
            local parked, waitKind = coroutine.resume(co)
            assert(parked and waitKind == '_WAIT_EVENT',
                'Dodo event should park on the event wait')
            local resumed = coroutine.resume(co, answer or 1)
            assert(resumed, 'Dodo event coroutine should resume')
            return outcome
        end

        it('An Inconvenient Dodo: accepts only after the yielded offer event', function()
            local fixture = makeFixture(row, 0)
            local outcome
            local co = coroutine.create(function()
                outcome = bahamut.questDispatch.tryRouteEvent(
                    fixture.player, fixture.npc, 'Ubokhn')
            end)
            local parked, waitKind = coroutine.resume(co)
            assert(parked and waitKind == '_WAIT_EVENT',
                'Dodo offer should yield its start event')
            assert(not fixture.player:hasQuest(row.id),
                'Dodo offer must not accept before the event completes')
            local resumed = coroutine.resume(co, 1)
            assert(resumed and outcome == true,
                'Dodo offer should route successfully')
            assert(fixture.player:hasQuest(row.id) and
                fixture.owned._player == fixture.player,
                'Dodo offer should add the quest after event completion')
            assert(fixture.rec.events[1].name == 'delegateEvent' and
                fixture.rec.events[1].args[3] == 'processEventUbokhnStart',
                'Dodo offer should delegate processEventUbokhnStart')
            assert(fixture.npc.graphic == 0x0,
                'Dodo offer should clear the quest graphic')
            assert(#fixture.rec.transitions == 0,
                'Dodo offer acceptance should not advance Prog or journal state')
            assert(fixture.quest.canAcceptQuest(fixture.player) == false,
                'accepted Dodo should no longer be eligible')
        end)

        it('An Inconvenient Dodo: leaves a declined offer unaccepted', function()
            local fixture = makeFixture(row, 0)
            local co = coroutine.create(function()
                bahamut.questDispatch.tryRouteEvent(
                    fixture.player, fixture.npc, 'Ubokhn')
            end)
            local parked, waitKind = coroutine.resume(co)
            assert(parked and waitKind == '_WAIT_EVENT',
                'Dodo offer should yield its start event')
            local resumed = coroutine.resume(co, 0)
            assert(resumed, 'a declined offer should still complete the route')
            assert(not fixture.player:hasQuest(row.id),
                'a declined offer must not add the quest')
            assert(fixture.npc.graphic ~= 0x0,
                'a declined offer must keep the offer graphic')
        end)

        it('An Inconvenient Dodo: uses one immediate transition for the eighth stuffed dodo', function()
            local fixture = makeFixture(row, 0)
            fixture.player:addQuest(row.id)
            fixture.owned._counter = 6
            fixture.quest.onKillBNpc(fixture.player, fixture.owned, dodoClass)
            assert(fixture.owned._counter == 7 and #fixture.rec.transitions == 0,
                'sub-threshold dodo kills should only increment the counter')
            fixture.owned._counter = 7
            local result = fixture.quest.onKillBNpc(
                fixture.player, fixture.owned, dodoClass)
            assert(result == 'applied',
                'the eighth stuffed dodo should apply the objective transition')
            assert(fixture.owned._prog == 1 and fixture.owned._phase == 1 and
                fixture.owned._counter == 8,
                'objective transition should update Prog, journal phase, and counter')
            assert(fixture.quest.canCompleteQuest(fixture.player, fixture.owned),
                'objective polling should read the namespaced Prog state')
            assert(fixture.quest:transition(
                    fixture.player, fixture.owned._transition) == 'alreadyApplied',
                'replaying the objective milestone should report alreadyApplied')
            fixture.owned._markers[fixture.owned._transition.milestone] = nil
            fixture.owned._prog = 7
            fixture.owned._phase = 0
            fixture.owned._counter = 7
            fixture.player._charVars['Quest[' .. row.id .. ']Prog'] = 0
            assert(fixture.quest.onKillBNpc(
                    fixture.player, fixture.owned, dodoClass) == 'preconditionFailed',
                'objective transition with stale Prog should report preconditionFailed')
        end)

        it('An Inconvenient Dodo: completes only from the phase-1 shared completion handler', function()
            local fixture = makeFixture(row, 0)
            fixture.player:addQuest(row.id)
            fixture.owned._prog = 1
            fixture.owned._phase = 1
            fixture.owned._counter = 8
            fixture.player._charVars['Quest[' .. row.id .. ']Prog'] = 1
            local route = bahamut.questDispatch.findActiveRoute(
                fixture.player, 'Ubokhn')
            assert(route and route.entry.quest.questId == row.id,
                'phase-1 Dodo should expose its active route')
            assert(route.entry.zone.onFinish and
                route.entry.zone.onFinish.processEvent010,
                'phase-1 Dodo should use the zone-level shared completion table')
            local outcome = resumeEvent(fixture, 'processEvent010', 1)
            assert(outcome == true and fixture.player._completed[row.id] == true,
                'Dodo completion should finish after the completion event coroutine')
            assert(fixture.rec.transitions[1].milestone == 'completion:event' and
                fixture.rec.transitions[1].cause == 'coroutineComplete' and
                fixture.rec.transitions[1].prog.from == 1 and
                fixture.rec.transitions[1].prog.to == 2,
                'Dodo completion should use the fixed coroutineComplete transition')
            assert(#fixture.rec.rewards == 1 and
                fixture.rec.rewards[1].exp == row.reward.exp and
                fixture.rec.rewards[1].gil == row.reward.gil and
                fixture.rec.rewards[1].seal_company == row.reward.seal_company and
                fixture.rec.rewards[1].seal_amount == row.reward.seal_amount,
                'Dodo completion should pay its declared retail reward once')
            assert(fixture.npc.graphic == 0x0,
                'Dodo completion should clear the quest graphic')
            fixture.player._quests[row.id] = fixture.owned
            fixture.player._charVars['Quest[' .. row.id .. ']Prog'] = 1
            fixture.owned._prog = 1
            resumeEvent(fixture, 'processEvent010', 1)
            assert(#fixture.rec.rewards == 1,
                'a replayed Dodo completion must not pay the reward again')
        end)
    end

    -- Quests with no turn-in row above.
    it('declares the client offer rewards for the other cull quests', function()
        local offers =
        {
            { file = 'Besmitten_and_Besmirched', exp = 500,  itemId = bahamut.item.COTTON_TABARD },
            { file = 'Bridging_the_Gap',         exp = 300,  itemId = bahamut.item.COTTON_SCARF },
            { file = 'Counting_Sheep',           exp = 1620, itemId = bahamut.item.GRILLED_DODO, quantity = 12 },
        }
        for _, offer in ipairs(offers) do
            local env = setmetatable({}, { __index = _G })
            bahamut.test.questScene.load(env)
            local chunk = assert(loadfile('scripts/quests/side/' .. offer.file .. '.lua'))
            setfenv(chunk, env)
            local reward = chunk().rewards['completion:event']
            assert(reward.exp == offer.exp and #reward.items == 1 and
                reward.items[1].itemId == offer.itemId and reward.items[1].quantity == offer.quantity,
                offer.file .. ' must declare its offered EXP and item')
        end
    end)

    it('every row declares a quest id', function()
        for _, row in ipairs(rows) do
            assert(row.id ~= nil, row.name .. ' must declare a quest id')
        end
    end)

    for _, row in ipairs(rows) do
        if row.mode == 'food' then
            runFood(row)
        elseif row.mode == 'dodo' then
            runDodo(row)
        else
            if row.mode ~= 'mysteries' then
                it(row.name .. ': pays the declared reward exactly once at the turn-in', function()
                    runCompletion(row)
                end)
                it(row.name .. ': pays nothing when the completion transition does not apply', function()
                    runRejectedCompletion(row)
                end)
            end

            for _, check in ipairs(row.checks or {}) do
                it(row.name .. ': ' .. check.name, function()
                    local fixture = makeFixture(row, row.start)
                    check.run(fixture)
                end)
            end
        end
    end
end)
