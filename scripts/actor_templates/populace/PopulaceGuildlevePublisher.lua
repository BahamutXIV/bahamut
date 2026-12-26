-----------------------------------
-- Template: Populace Guildleve Publisher
-----------------------------------

---@type BahamutActorScript
local entity = {}

-- worldMaster rows sent around a paid accept: 50152 names the leve, 50141 the remaining allowance.
local MSG_LEVE_ACCEPTED = 50152
local MSG_LEVE_ALLOWANCE_REMAINING = 50141

-- populaceGuildlevePublisher rows spoken while browsing.
local SAY_CARDS = 13
local SAY_DETAIL = 14
local SAY_FAREWELL = 20
local SAY_NO_MORE_CARDS = 21
local SPEAKER =
{
    [1000457] = bahamut.displayName.GONTRANT,
    [1001371] = bahamut.displayName.TOTONAWA,
    [1500001] = bahamut.displayName.PIRALNAUT,
}

-- eventTalkType results the publisher handles. 7 (Information) and 8 (Quit)
-- end the event: the client presents the information pages itself.
local MENU_REGIONAL = 1
local MENU_EVALUATE_HISTORY = { [4] = true, [5] = true }
local MENU_TUTORIAL = 6
-- The Miner, Botanist and Fisher counters map to the visit's fieldcraft pack ranges.
local MENU_FIELDCRAFT = { [0x15] = 1, [0x16] = 2, [0x17] = 3 }
-- The Broken Blade, Azeyma's Shields and Horn and Hand counters map to the visit's faction pack ranges.
local MENU_FACTION = { [0x29] = 1, [0x2A] = 2, [0x2B] = 3 }
-- The faction submenu returns its level choice second. Without one the lowest rank is shown.
local DEFAULT_FACTION_LEVEL = 20
-- The faction submenu's special results 44-52 and the cards each one shows. 47, 51 and 52
-- are shared by the three factions, so each faction's cards follow in turn.
local MENU_FACTION_SPECIAL =
{
    [44] = { [1] = { 1011, 1012, 1013 } },
    [45] = { [2] = { 1111, 1112, 1113 } },
    [46] = { [3] = { 1211, 1212, 1213 } },
    [47] = { [1] = { 1014, 1015, 1016 }, [2] = { 1114, 1115, 1116, 1117 }, [3] = { 1214 } },
    [48] = { [1] = { 1017, 1018, 1019 } },
    [49] = { [2] = { 1118, 1119 } },
    [50] = { [3] = { 1214 } },
    [51] = { [1] = { 1020 }, [2] = { 1118, 1119 }, [3] = { 1214 } },
    [52] = { [1] = { 1020 }, [2] = { 1118, 1119 }, [3] = { 1214 } },
}

-- Returns true when plates were removed, which invalidates the visit's offers.
local function evaluateHistory(player)
    -- Six to eight history entries trade for one bonus leve. Declining it keeps the history.
    local bonus = player:getGuildleveHistoryBonus()
    if bonus ~= nil then
        local confirmation = callClientFunction(player, 'eventGLChangeDetail', 0, bonus.guildleveId, bonus.bonus,
            bonus.rewardItem1, bonus.rewardQuantity1, bonus.rewardItem2, bonus.rewardQuantity2, bonus.faction,
            bonus.previouslyCompleted)
        if confirmation ~= true then
            return false
        end

        local outcome = player:acceptGuildleveHistoryBonus(bonus.guildleveId)
        if outcome ~= nil and outcome.refusal == 'noAllowance' then
            player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.M50_HAVE_RUN_OUT_LEVE_ALLOWANCES,
                bahamut.messageType.SYSTEM)
            return false
        elseif outcome == nil or outcome.refusal ~= nil then
            player:sendMessage(bahamut.messageType.SYSTEM, '', 'The guildleve offer could not be accepted.')
            return false
        end

        callClientFunction(player, 'eventTalkAfterOffer')
        player:sendGameMessage(getWorldMaster(), MSG_LEVE_ALLOWANCE_REMAINING, bahamut.messageType.SYSTEM,
            outcome.allowance)
        return true
    end

    -- No offer: the history is kept until it can be traded.
    callClientFunction(player, 'eventHistoryleveCannot')
    return false
end

local function say(player, npc, row)
    local speaker = SPEAKER[npc:getActorClassId()]
    if speaker ~= nil then
        player:sendGameMessageLocalizedDisplayName(npc, row, bahamut.messageType.NPC_DIALOGUE, speaker)
    end
end

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc)
    local visit = player:visitGuildlevePublisher()
    if visit == nil then
        player:sendMessage(bahamut.messageType.SYSTEM, '', 'The guildleve allowance service is unavailable.')
        player:endEvent()
        return
    end

    local allowance = visit.allowance
    local accepted = {}
    -- Cards a paid accept took off the shelf.
    local emptied = {}
    local paidAccept = false
    local firstMenu = true
    player:sendMessage(bahamut.messageType.SYSTEM, '', string.format(
        'Guildleve allowances: %d. Next reset in %d seconds.', allowance, math.max(0, visit.nextBoundaryUtc - player:getServerTime())))
    -- The client does not label the menu's credit slots, so the balances are also reported in chat.
    local balances = visit.credits or {}
    if (balances[1] or 0) + (balances[2] or 0) + (balances[3] or 0) > 0 then
        player:sendMessage(bahamut.messageType.SYSTEM, '', string.format(
            "Faction credits: Broken Blade %d, Azeyma's Shields %d, Horn and Hand %d.",
            balances[1] or 0, balances[2] or 0, balances[3] or 0))
    end

    -- Shows one pack's cards until the client backs out. A card can be accepted once per visit.
    -- Returns true when a returned leve refreshed the visit, which ends the caller's browsing.
    -- A failed refresh leaves visit nil and the menu loop closes the event.
    local function browseCards(packId, pack)
        local saidCards = false
        local saidDetail = false
        while true do
            -- Nil holes retain their original client argument positions. The client reads 0 as no card.
            local cards = {}
            local anyCard = false
            for position = 1, 8 do
                local id = pack[position] ~= nil and pack[position].guildleveId or nil
                if id ~= nil and emptied[id] then
                    cards[position] = 0
                elseif id ~= nil then
                    cards[position] = id
                    anyCard = true
                end
            end

            if not anyCard then
                say(player, npc, SAY_NO_MORE_CARDS)
                for position = 1, 8 do
                    cards[position] = 0
                end
            elseif not saidCards then
                say(player, npc, SAY_CARDS)
                saidCards = true
            end

            local position = callClientFunction(player, 'eventTalkCard', cards[1], cards[2], cards[3], cards[4], cards[5], cards[6], cards[7], cards[8])
            if position == nil or position == -1 then
                break
            end

            local offer = pack[position]
            if offer ~= nil and not emptied[offer.guildleveId] then
                if not saidDetail then
                    say(player, npc, SAY_DETAIL)
                    saidDetail = true
                end

                -- Slot 7 is the sheet's evaluation value.
                local sheet = getGuildleveData(offer.guildleveId)
                local confirmation = callClientFunction(player, 'eventTalkDetail', offer.guildleveId, offer.faction,
                    offer.rewardItem1, offer.rewardQuantity1, offer.rewardItem2, offer.rewardQuantity2,
                    sheet and sheet.favorCount or 0, offer.previouslyCompleted, nil)
                if confirmation == true then
                    local retry = false
                    local returned = false
                    if offer.attemptState >= 2 and accepted[offer.guildleveId] ~= true then
                        local answer, abandon = callClientFunction(player, 'askRetryRegionalleve', offer.guildleveId, allowance)
                        retry = answer == 1
                        -- Declining the retry and confirming the abandon prompt returns the failed leve.
                        if answer == 2 and abandon == 1 then
                            returned = player:returnRegionalGuildleve(offer.guildleveId) == true
                            if not returned then
                                player:sendMessage(bahamut.messageType.SYSTEM, '', 'The guildleve could not be returned.')
                            end
                        end
                    end

                    -- The freed slot changes which cards can be offered, so the visit is read again.
                    if returned then
                        visit = player:visitGuildlevePublisher()
                        if visit ~= nil then
                            allowance = visit.allowance
                        else
                            player:sendMessage(bahamut.messageType.SYSTEM, '', 'The guildleve allowance service is unavailable.')
                        end

                        return true
                    end

                    if offer.attemptState < 2 or accepted[offer.guildleveId] == true or retry then
                        local outcome = player:acceptGuildlevePublisherOffer(packId, position, offer.guildleveId,
                            offer.generation, confirmation, retry)
                        if outcome ~= nil and outcome.refusal == 'noAllowance' then
                            player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.M50_HAVE_RUN_OUT_LEVE_ALLOWANCES,
                                bahamut.messageType.SYSTEM)
                        elseif outcome ~= nil and outcome.refusal == 'noCredits' then
                            player:sendMessage(bahamut.messageType.SYSTEM, '', 'You do not have enough faction credits to accept this guildleve.')
                        elseif outcome ~= nil and outcome.refusal == 'journalFull' then
                            callClientFunction(player, 'talkOfferMaxOver')
                        elseif outcome ~= nil then
                            allowance = outcome.allowance
                            accepted[offer.guildleveId] = true
                            if (outcome.creditsSpent or 0) > 0 and offer.faction ~= nil and visit.credits ~= nil then
                                local balance = visit.credits[offer.faction]
                                if balance ~= nil then
                                    visit.credits[offer.faction] = math.max(0, balance - outcome.creditsSpent)
                                end

                                player:sendMessage(bahamut.messageType.SYSTEM, '', string.format(
                                    'Faction credits spent: %d.', outcome.creditsSpent))
                            end

                            if outcome.charged then
                                emptied[offer.guildleveId] = true
                                paidAccept = true
                                player:sendGameMessage(getWorldMaster(), MSG_LEVE_ACCEPTED,
                                    bahamut.messageType.SYSTEM, offer.guildleveId)
                                callClientFunction(player, 'eventTalkAfterOffer')
                                player:sendGameMessage(getWorldMaster(), MSG_LEVE_ALLOWANCE_REMAINING,
                                    bahamut.messageType.SYSTEM, allowance)
                            else
                                callClientFunction(player, 'eventHistoryleveExist', offer.guildleveId)
                            end
                        else
                            player:sendMessage(bahamut.messageType.SYSTEM, '', 'The guildleve offer could not be accepted.')
                        end
                    end
                end
            end
        end
    end

    -- Asks the client for a pack in the range, then shows its cards, until the client backs out.
    local function browsePacks(firstPack, lastPack)
        while firstPack ~= nil and firstPack > 0 and lastPack >= firstPack do
            local packId = callClientFunction(player, 'eventTalkPack', firstPack, lastPack)
            if packId == nil then
                break
            end

            local pack = visit.packs[packId]
            if pack ~= nil and browseCards(packId, pack) then
                break
            end
        end
    end

    -- Faction cards have no client pack rows, so the chosen cards go straight to the card widget.
    -- Each pack keeps its original positions. An excluded card leaves a hole.
    local function browseFactionCards(faction, accepts)
        local range = visit.faction ~= nil and visit.faction[faction] or nil
        if range == nil or range.firstPack == nil or range.firstPack <= 0 then
            return
        end

        for packId = range.firstPack, range.lastPack or 0 do
            local pack = visit.packs[packId]
            if pack ~= nil then
                local shown = {}
                local any = false
                for position = 1, 8 do
                    if pack[position] ~= nil and accepts(pack[position]) then
                        shown[position] = pack[position]
                        any = true
                    end
                end

                if any and browseCards(packId, shown) then
                    return true
                end
            end
        end
    end

    local function listed(ids)
        local set = {}
        for _, id in ipairs(ids) do set[id] = true end

        return function(offer) return set[offer.guildleveId] == true end
    end

    while visit ~= nil do
        local showTutorial = (visit.tutorialPack or 0) ~= 0
        local credits = visit.credits or {}
        -- A1 is the player's level and A3-A5 the three faction balances.
        -- A truthy A2 plays the opening speech.
        local menuChoice, factionLevel = callClientFunction(player, 'eventTalkType', player:getLevel(), firstMenu,
            credits[1] or 0, credits[2] or 0, credits[3] or 0, showTutorial, 0, nil, allowance, 0, 0, 0)
        firstMenu = false
        if MENU_EVALUATE_HISTORY[menuChoice] then
            if evaluateHistory(player) then
                local refreshed = player:visitGuildlevePublisher()
                if refreshed ~= nil then
                    visit = refreshed
                    allowance = refreshed.allowance
                    accepted = {}
                    emptied = {}
                end
            end
        elseif menuChoice == MENU_TUTORIAL then
            -- The button is shown only with a tutorial pack, so a bare result only returns to the menu.
            if showTutorial then
                browseCards(visit.tutorialPack, visit.packs[visit.tutorialPack])
            end
        elseif menuChoice == MENU_REGIONAL then
            browsePacks(visit.firstPack, visit.lastPack)
        elseif MENU_FIELDCRAFT[menuChoice] ~= nil then
            local range = visit.fieldcraft ~= nil and visit.fieldcraft[MENU_FIELDCRAFT[menuChoice]] or nil
            if range ~= nil then
                browsePacks(range.firstPack, range.lastPack)
            end
        elseif MENU_FACTION[menuChoice] ~= nil then
            local level = tonumber(factionLevel) or DEFAULT_FACTION_LEVEL
            browseFactionCards(MENU_FACTION[menuChoice], function(offer) return offer.level == level end)
        elseif MENU_FACTION_SPECIAL[menuChoice] ~= nil then
            for faction = 1, 3 do
                local ids = MENU_FACTION_SPECIAL[menuChoice][faction]
                if ids ~= nil and browseFactionCards(faction, listed(ids)) then
                    break
                end
            end
        else
            break
        end
    end

    if paidAccept then
        say(player, npc, SAY_FAREWELL)
    end

    player:endEvent()
end

return entity
