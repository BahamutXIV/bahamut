-----------------------------------
-- Command: Teleport
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

local teleportMenuToAetheryte =
{
    [1] =
    {
        [1] = bahamut.aetheryte.LIMSA_LOMINSA,
        [2] = bahamut.aetheryte.CAMP_BEARDED_ROCK,
        [3] = bahamut.aetheryte.CAMP_SKULL_VALLEY,
        [4] = bahamut.aetheryte.CAMP_BALD_KNOLL,
        [5] = bahamut.aetheryte.CAMP_BLOODSHORE,
        [6] = bahamut.aetheryte.CAMP_IRON_LAKE,
    },
    [2] =
    {
        [1] = bahamut.aetheryte.CAMP_DRAGONHEAD,
        [2] = bahamut.aetheryte.CAMP_CROOKED_FORK,
        [3] = bahamut.aetheryte.CAMP_GLORY,
        [4] = bahamut.aetheryte.CAMP_EVER_LAKES,
        [5] = bahamut.aetheryte.CAMP_RIVERSMEET,
    },
    [3] =
    {
        [1] = bahamut.aetheryte.GRIDANIA,
        [2] = bahamut.aetheryte.CAMP_BENTBRANCH,
        [3] = bahamut.aetheryte.CAMP_NINE_IVIES,
        [4] = bahamut.aetheryte.CAMP_EMERALD_MOSS,
        [5] = bahamut.aetheryte.CAMP_CRIMSON_BARK,
        [6] = bahamut.aetheryte.CAMP_TRANQUIL,
    },
    [4] =
    {
        [1] = bahamut.aetheryte.ULDAH,
        [2] = bahamut.aetheryte.CAMP_BLACK_BRUSH,
        [3] = bahamut.aetheryte.CAMP_DRYBONE,
        [4] = bahamut.aetheryte.CAMP_HORIZON,
        [5] = bahamut.aetheryte.CAMP_BLUEFOG,
        [6] = bahamut.aetheryte.CAMP_BROKEN_WATER,
    },
    [5] =
    {
        [1] = bahamut.aetheryte.CAMP_BRITTLEBARK,
        [2] = bahamut.aetheryte.CAMP_REVENANTS_TOLL,
    },
}

-- eventAetheryte hides a row whose cost is numeric zero and maps the visible
-- pick back to its original slot, so zero omits an unattuned or unused slot
-- (xivl-client-scripts:docs/aetheryte-list-widget-contract.md:47).
-- An attuned destination the host prices at zero keeps its legacy slot cost.
local fallbackSlotCosts = { 2, 2, 2, 4, 4, 4 }

local function destinationCosts(player, regionDestinations)
    local costs = {}
    for slot = 1, 6 do
        local cost = 0
        local aetheryteId = regionDestinations[slot]
        if aetheryteId ~= nil and player:hasAetheryteNodeUnlocked(aetheryteId) then
            if player.aetheryteTravelCosts ~= nil then
                cost = player.aetheryteTravelCosts[aetheryteId] or 0
            end

            if cost <= 0 then
                cost = fallbackSlotCosts[slot]
            end
        end

        costs[slot] = cost
    end

    return costs
end

function commandObject.onEventStarted(player, actor, triggerName, isTeleport)
    local worldMaster = getWorldMaster()

    if isTeleport == 0 then
        while true do
            local regionChoice = callClientFunction(player, 'delegateCommand', actor, 'eventRegion', player:getAnima())

            if type(regionChoice) ~= 'number' or regionChoice % 1 ~= 0 then break end

            local regionDestinations = teleportMenuToAetheryte[regionChoice]
            if regionDestinations == nil then break end

            local costs = destinationCosts(player, regionDestinations)
            while true do
                local aetheryteChoice = callClientFunction(player, 'delegateCommand', actor, 'eventAetheryte', regionChoice,
                    costs[1], costs[2], costs[3], costs[4], costs[5], costs[6])

                if type(aetheryteChoice) ~= 'number' or aetheryteChoice % 1 ~= 0 then break end

                local destinationAetheryteId = regionDestinations[aetheryteChoice]
                if destinationAetheryteId == nil then break end

                -- Unattuned rows are hidden, but a stale or forged pick is still
                -- refused here and the list offered again.
                if not player:hasAetheryteNodeUnlocked(destinationAetheryteId) then
                    player:sendMessage(bahamut.messageType.SYSTEM, '', 'You are not attuned to that aetheryte.')
                else
                    player:playAnimation(bahamut.animation.TELEPORT_PREPARE)
                    local animaCost = 0
                    if player.aetheryteTravelCosts ~= nil then
                        animaCost = player.aetheryteTravelCosts[destinationAetheryteId] or 0
                    end

                    -- The message reads "Anima cost: <cost> of <anima>".
                    player:sendGameMessage(worldMaster, bahamut.gameMessage.TELEPORT_CONFIRM, bahamut.messageType.SYSTEM, 2, destinationAetheryteId, animaCost, player:getAnima())
                    local confirmChoice = callClientFunction(player, 'delegateCommand', actor, 'eventConfirm', false, false, 1, 138824, false)
                    if confirmChoice == 1 then
                        player:playAnimation(bahamut.animation.TELEPORT_DEPART)
                        player:sendGameMessage(worldMaster, bahamut.gameMessage.TELEPORTING, bahamut.messageType.SYSTEM)
                        getWorldManager():warpToAetheryte(player, destinationAetheryteId)
                    end

                    player:endEvent()
                    return
                end
            end
        end
    else
        player:playAnimation(bahamut.animation.TELEPORT_PREPARE)
        local choice, isInn = callClientFunction(player, 'delegateCommand', actor, 'eventConfirm', true, false, player:getHomePointInn(), player:getHomePoint(), false)
        if choice == 1 then
            player:playAnimation(bahamut.animation.TELEPORT_DEPART)
            player:sendGameMessage(worldMaster, bahamut.gameMessage.RETURNING, bahamut.messageType.SYSTEM)

            if isInn then
                getWorldManager():warpToAetheryte(player, player:getHomePoint(), true)
            elseif choice == 1 and not isInn then
                -- A home point is set by touching its aetheryte, so Return is
                -- not gated on the attunement record.
                local destinationAetheryteId = player:getHomePoint()
                if destinationAetheryteId ~= nil then
                    getWorldManager():warpToAetheryte(player, destinationAetheryteId, false)
                end
            end
        end
    end

    player:endEvent()
end

return commandObject
