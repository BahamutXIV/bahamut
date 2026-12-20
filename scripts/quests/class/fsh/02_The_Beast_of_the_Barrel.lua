-----------------------------------
-- Quest: The Beast of the Barrel
-- Quest ID: 110501
-- Quest Actor: Fsh300
-- Wiki: https://bahamut.miraheze.org/wiki/The_Beast_of_the_Barrel
-- Seq 0: Sisipu hands over the Barrel Feed
-- Seq 5: Rerenasu's ferry to the Barrel
-- Seq 10: feed the Barrel
-- Seq 15: Rorojaru's subligar trade in Ul'dah
-- Seq 20: Rerenasu's ferry back to the Barrel
-- Seq 22: four rounds of emotes at the Barrel
-- Seq 25: fish a fresh catch out of the Barrel waters
-- Seq 30: Sisipu's first talk
-- Seq 35: Sisipu's second talk
-- Seq 40: Sisipu's Echo
-- Seq 45: N'nmulika's reward
-----------------------------------

local quest = Quest:new(bahamut.quest.class.fisher.THE_BEAST_OF_THE_BARREL)

-- The catch baselines hold the count of one Barrel species owned when the
-- emote rounds end, so only fish gained afterwards credit the objective.
quest.counters =
{
    emoteRounds = 0,
    saberSardineBaseline = 1,
    tigerCodBaseline = 2,
    coralButterflyBaseline = 3,
}

quest.rewards =
{
    ['feed:received'] = { keyItems = { bahamut.item.BARREL_FEED } },
    ['barrel:fed'] = { keyItems = { bahamut.item.WAWALAGO_MESSAGE } },
    ['subligar:traded'] = { items = { { itemId = bahamut.item.STAR_SPANGLED_SUBLIGAR } } },
    ['completion:event'] = { exp = 3420, gil = 30000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.class.fisher.TO_FIGHT_A_FISHBACK)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 45
end

local emoteRoundCount = 4

-- Each round answers one group of four emote slots, in slot order.
local emotesPerRound = 4

local barrelTriggers =
{
    'Fsh300_Barrel_Trigger_A',
    'Fsh300_Barrel_Trigger_B',
    'Fsh300_Barrel_Trigger_C',
    'Fsh300_Barrel_Trigger_D',
}

-- One trigger row per barrel alias, so the barrels never arm another quest's trigger.
local function barrelRows(emote)
    local rows = {}
    for _, name in ipairs(barrelTriggers) do
        rows[#rows + 1] =
        {
            enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER,
            icon = bahamut.questIcon.HIDE,
            talk = false,
            push = true,
            emote = emote,
            uniqueId = name,
        }
    end

    return rows
end

-- The Barrel waters take the three species the Barrel was fed with.
local barrelFish =
{
    { itemId = bahamut.item.SABER_SARDINE,   baseline = quest.counters.saberSardineBaseline },
    { itemId = bahamut.item.TIGER_COD,       baseline = quest.counters.tigerCodBaseline },
    { itemId = bahamut.item.CORAL_BUTTERFLY, baseline = quest.counters.coralButterflyBaseline },
}

-- Landing spots are the public spawn rows of the actors and triggers they serve.
local barrelShore = { x = -819.000, y = 1.000, z = 864.000, rot = 0.000 }
local rerenasuDock = { x = -640.270, y = 1.000, z = 401.350, rot = 2.270 }
local sisipuWharf = { x = -620.820, y = 4.250, z = 354.550, rot = 1.110 }
local rorojaruStall = { x = 28.930, y = 192.000, z = 109.690, rot = 1.840 }

local function isRoundOpen(round)
    return function(player, prog, activeQuest)
        return activeQuest:getCounter(quest.counters.emoteRounds) == round
    end
end

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.SISIPU_EMOTE, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.theBeastOfTheBarrel.SISIPU },
    },

    [5] =
    {
        enpcs = { { enpc = bahamut.enpcClass.RERENASU, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.theBeastOfTheBarrel.RERENASU },
    },

    [10] =
    {
        enpcs = barrelRows(false),
        markers =
        {
            bahamut.journalMarker.theBeastOfTheBarrel.OBJECTIVE,
            bahamut.journalMarker.theBeastOfTheBarrel.OBJECTIVE2,
        },
    },

    [15] =
    {
        enpcs = { { enpc = bahamut.enpcClass.ROROJARU, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.theBeastOfTheBarrel.ROROJARU },
    },

    [20] =
    {
        enpcs = { { enpc = bahamut.enpcClass.RERENASU, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.theBeastOfTheBarrel.RERENASU },
    },

    -- The rounds walk the Barrel points in order, one marker each.
    [22] =
    {
        enpcs = barrelRows(true),
        markers =
        {
            { marker = bahamut.journalMarker.theBeastOfTheBarrel.OBJECTIVE,  when = isRoundOpen(0) },
            { marker = bahamut.journalMarker.theBeastOfTheBarrel.OBJECTIVE2, when = isRoundOpen(1) },
            { marker = bahamut.journalMarker.theBeastOfTheBarrel.OBJECTIVE3, when = isRoundOpen(2) },
            { marker = bahamut.journalMarker.theBeastOfTheBarrel.OBJECTIVE4, when = isRoundOpen(3) },
        },
    },

    [25] =
    {
        enpcs = barrelRows(false),
        markers =
        {
            bahamut.journalMarker.theBeastOfTheBarrel.OBJECTIVE,
            bahamut.journalMarker.theBeastOfTheBarrel.OBJECTIVE2,
            bahamut.journalMarker.theBeastOfTheBarrel.OBJECTIVE3,
            bahamut.journalMarker.theBeastOfTheBarrel.OBJECTIVE4,
        },
    },

    [30] =
    {
        enpcs = { { enpc = bahamut.enpcClass.SISIPU_EMOTE, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.theBeastOfTheBarrel.SISIPU2 },
    },

    [35] =
    {
        enpcs = { { enpc = bahamut.enpcClass.SISIPU_EMOTE, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.theBeastOfTheBarrel.SISIPU3 },
    },

    [40] =
    {
        enpcs = { { enpc = bahamut.enpcClass.SISIPU_EMOTE, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.theBeastOfTheBarrel.WAWALAGO },
    },

    [45] =
    {
        enpcs = { { enpc = bahamut.enpcClass.NNMULIKA, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.theBeastOfTheBarrel.NNMULIKA },
    },
}

local function removeKeyItem(player, itemId)
    local keyItems = player:getItemPackage(bahamut.inventoryLocation.KEYITEMS)
    if keyItems:hasItem(itemId) then
        keyItems:removeItem(itemId, 1)
    end
end

local function isFishCaught(player, activeQuest)
    for _, fish in ipairs(barrelFish) do
        if bahamut.questItems.countOwned(player, fish.itemId) > activeQuest:getCounter(fish.baseline) then
            return true
        end
    end

    return false
end

-- The journal lists the round count and the live catch, never a stored copy.
quest.getJournalInformation = function(player, activeQuest)
    local prog = quest:getProg(player)
    if prog == 22 then
        return activeQuest:getCounter(quest.counters.emoteRounds), 0, 0, 0, emoteRoundCount
    elseif prog == 25 then
        return isFishCaught(player, activeQuest) and 1 or 0, 0, 0, 0, 1
    end

    return 0, 0, 0, 0, 0
end

quest.onAbandonQuest = function(player)
    removeKeyItem(player, bahamut.item.BARREL_FEED)
    removeKeyItem(player, bahamut.item.WAWALAGO_MESSAGE)
end

local function warpTo(player, spot)
    getWorldManager():warpToPosition(player, spot.x, spot.y, spot.z, spot.rot)
end

local function changeZoneTo(player, zoneId, spot)
    getWorldManager():changeZone(player, nil, 0, 15, spot.x, spot.y, spot.z, spot.rot, zoneId)
end

local nnmulikaOfferOnTrigger = quest:acceptOffer('processEventNnmulikaStart', 'Fsh300')

local sisipuFeedOnFinish = quest:advanceHandler(quest:advance('feed:received', 5))

local function rerenasuFerryOnFinish(player, npc, activeQuest)
    player:endEvent()
    if quest:advanceHandler(quest:advance('ferry:outbound', 10))(player, npc, activeQuest) == 'applied' then
        removeKeyItem(player, bahamut.item.BARREL_FEED)
        warpTo(player, barrelShore)
    end
end

local function barrelFeedOnFinish(player, npc, activeQuest)
    player:endEvent()
    if quest:advanceHandler(quest:advance('barrel:fed', 15))(player, npc, activeQuest) == 'applied' then
        changeZoneTo(player, bahamut.zone.ULDAH, rorojaruStall)
    end
end

local function rorojaruOnTrigger(player, npc, activeQuest)
    if not player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):hasItem(bahamut.item.WAWALAGO_MESSAGE) then
        return nil
    end

    return quest:progressEvent('processEvent040')
end

local function rorojaruTradeOnFinish(player, npc, activeQuest)
    player:endEvent()
    if quest:advanceHandler(quest:advance('subligar:traded', 20))(player, npc, activeQuest) == 'applied' then
        removeKeyItem(player, bahamut.item.WAWALAGO_MESSAGE)
        changeZoneTo(player, bahamut.zone.LIMSA_LOMINSA_230, rerenasuDock)
    end
end

local function rerenasuReturnOnFinish(player, npc, activeQuest, eventName, cause, result)
    player:endEvent()
    if result ~= 1 then
        return
    end

    if quest:advanceHandler(quest:advance('ferry:return', 22, { [quest.counters.emoteRounds] = 0 }))(player, npc, activeQuest) == 'applied' then
        warpTo(player, barrelShore)
    end
end

-- A round answers only its own four slots, so a stray emote changes nothing.
local function barrelOnEmote(player, npc, activeQuest, eventName)
    local slot = tonumber(string.match(eventName or '', '^emoteDefault(%d+)$'))
    local rounds = activeQuest:getCounter(quest.counters.emoteRounds)
    if slot == nil or math.floor((slot - 1) / emotesPerRound) ~= rounds then
        player:endEvent()
        return
    end

    if rounds + 1 < emoteRoundCount then
        activeQuest:incrementCounter(quest.counters.emoteRounds, 1)
        player:endEvent()
        activeQuest:updateENpcs()
        return
    end

    local counters = { [quest.counters.emoteRounds] = emoteRoundCount }
    for _, fish in ipairs(barrelFish) do
        counters[fish.baseline] = bahamut.questItems.countOwned(player, fish.itemId)
    end

    player:endEvent()
    local result = quest:transition(player,
        {
            milestone = 'emotes:performed',
            prog = { from = 22, to = 25 },
            journal = { phase = 25, counters = counters },
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        activeQuest:updateENpcs()
    end
end

-- No catch hook exists, so the catch is read when the Barrel is approached again.
local function barrelOnPush(player, npc, activeQuest)
    if not isFishCaught(player, activeQuest) then
        return nil
    end

    player:endEvent()
    local result = quest:transition(player,
        {
            milestone = 'barrel:fished',
            prog = { from = 25, to = 30 },
            journal = { phase = 30 },
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        activeQuest:updateENpcs()
        warpTo(player, sisipuWharf)
    end
end

local function sisipuEchoOnFinish(player, npc, activeQuest, eventName, cause, result)
    if result == 1 then
        quest:advanceHandler(quest:advance('echo:watched', 45))(player, npc, activeQuest)
    end
end

local completeForNnmulika = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 45 },
        journal = { phase = 45 },
        complete = true,
    })

-- The reward answers only while the player is again a Fisher of the offer level;
-- a class change pauses the quest instead of paying the new active class.
local function nnmulikaRewardOnFinish(player, npc, activeQuest)
    if not quest:meetsLevelRequirement(player) then
        return
    end

    local progFrom = quest:getProg(player)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    -- A run replaced during the scene must not be settled.
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or not quest:meetsLevelRequirement(player) then
        return
    end

    completeForNnmulika(player, npc, activeQuest)
end

-- Every Barrel point answers alike, since the waters are one class-wide state.
local function newBarrelZone(hook, handler, onFinish)
    local zone = { onFinish = onFinish }
    for _, name in ipairs(barrelTriggers) do
        zone[name] = { [hook] = handler }
    end

    return zone
end

quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Nnmulika'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = nnmulikaOfferOnTrigger,
            },
        },
    },
}

quest.sections =
{
    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Sisipu'] = quest:progressEvent('processEvent010'),

            onFinish =
            {
                ['processEvent010'] = sisipuFeedOnFinish,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 5
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Rerenasu'] = quest:sequence(
                quest:progressEvent('processEvent010_1001'):expect(1),
                quest:progressEvent('processEvent020')),

            onFinish =
            {
                ['processEvent020'] = rerenasuFerryOnFinish,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] = newBarrelZone('onPush',
            quest:sequence(
                quest:progressEvent('processEvent025'),
                quest:progressEvent('processEvent030')),
            {
                ['processEvent030'] = barrelFeedOnFinish,
            }),
    },

    {
        check = function(player, prog)
            return prog == 15
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Rorojaru'] = { onTrigger = rorojaruOnTrigger },

            onFinish =
            {
                ['processEvent040'] = rorojaruTradeOnFinish,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Rerenasu'] = quest:progressEvent('processEvent010_1002'),

            onFinish =
            {
                ['processEvent010_1002'] = rerenasuReturnOnFinish,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 22
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] = newBarrelZone('onEmote', barrelOnEmote),
    },

    {
        check = function(player, prog)
            return prog == 25
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] = newBarrelZone('onPush', barrelOnPush),
    },

    {
        check = function(player, prog)
            return prog == 30
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Sisipu'] = quest:progressEvent('processEvent050'),

            onFinish =
            {
                ['processEvent050'] = quest:advanceOnFinish('sisipu:first', 35),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 35
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Sisipu'] = quest:progressEvent('processEvent060'),

            onFinish =
            {
                ['processEvent060'] = quest:advanceOnFinish('sisipu:second', 40),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 40
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Sisipu'] = quest:progressEvent('processEvent070'),

            onFinish =
            {
                ['processEvent070'] = sisipuEchoOnFinish,
            },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 45 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Nnmulika'] = quest:progressEvent('processEvent075'),

            onFinish =
            {
                ['processEvent075'] = nnmulikaRewardOnFinish,
            },
        },
    },
}

return quest
