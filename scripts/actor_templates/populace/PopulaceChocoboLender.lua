-----------------------------------
-- Template: Populace Chocobo Lender
-----------------------------------

-- The client lender text states both figures, so they change only together with it.
local rentalPrice = 800
local rentalMinutes = 10
local rentalLevel = 10
local gcIssuances =
{
    [bahamut.enpcClass.ISLEEN] = bahamut.item.STORM_CHOCOBO_ISSUANCE,
    [bahamut.enpcClass.FRUHDHEM] = bahamut.item.SERPENT_CHOCOBO_ISSUANCE,
    [bahamut.enpcClass.RURURAJI] = bahamut.item.FLAME_CHOCOBO_ISSUANCE,
}

local startAppearances =
{
    [bahamut.enpcClass.ISLEEN] = bahamut.chocobo.LIMSA1,
    [bahamut.enpcClass.FRUHDHEM] = bahamut.chocobo.GRIDANIA1,
    [bahamut.enpcClass.RURURAJI] = bahamut.chocobo.ULDAH1,
}

-- The client's barding codes per company: the base code is no barding, and
-- base + n wears the nth key item. Without a company it offers the Lominsan set.
local bardings =
{
    [bahamut.grandCompany.MAELSTROM] =
    {
        base = bahamut.chocobo.LIMSA1,
        items =
        {
            bahamut.item.LOMINSAN_HALF_BARDING,
            bahamut.item.LOMINSAN_BARDING,
            bahamut.item.LOMINSAN_CRESTED_BARDING,
        },
    },
    [bahamut.grandCompany.TWIN_ADDER] =
    {
        base = bahamut.chocobo.GRIDANIA1,
        items =
        {
            bahamut.item.GRIDANIAN_HALF_BARDING,
            bahamut.item.GRIDANIAN_BARDING,
            bahamut.item.GRIDANIAN_CRESTED_BARDING,
        },
    },
    [bahamut.grandCompany.IMMORTAL_FLAMES] =
    {
        base = bahamut.chocobo.ULDAH1,
        items =
        {
            bahamut.item.ULDAHN_HALF_BARDING,
            bahamut.item.ULDAHN_BARDING,
            bahamut.item.ULDAHN_CRESTED_BARDING,
        },
    },
}

local function bardingSet(player)
    return bardings[player.gcCurrent] or bardings[bahamut.grandCompany.MAELSTROM]
end

-- The client preselects its barding menu at code - base + 1 without a range
-- check, and a code below base crashed it. Codes outside the set go as base.
local function menuAppearance(player)
    local set = bardingSet(player)
    local code = player:getChocoboAppearance()
    if code < set.base or code > set.base + #set.items then
        return set.base
    end

    return code
end

local function ownsBarding(player, code)
    local set = bardingSet(player)
    if code == set.base then
        return true
    end

    for index, itemId in ipairs(set.items) do
        if code == set.base + index then
            return player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):hasItem(itemId)
        end
    end

    return false
end

local cityExits =
{
    [bahamut.enpcClass.ISLEEN] = bahamut.teleport.id.CHOCO_LIMSA,
    [bahamut.enpcClass.FRUHDHEM] = bahamut.teleport.id.CHOCO_GRIDANIA,
    [bahamut.enpcClass.RURURAJI] = bahamut.teleport.id.CHOCO_ULDAH,
}

local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    -- Rururaji doubles as Calamity Cometh's coach departure while that quest
    -- rides its opening phases; the quest file owns the beat.
    if npc:getActorClassId() == bahamut.enpcClass.RURURAJI and player:hasQuest(bahamut.quest.mainScenario.CALAMITY_COMETH) then
        local calamity = Quest.getByQuestId(bahamut.quest.mainScenario.CALAMITY_COMETH)
        if calamity ~= nil and calamity.onCoachDeparture ~= nil and
            calamity.onCoachDeparture(player, player:getQuest(bahamut.quest.mainScenario.CALAMITY_COMETH)) then
            return
        end
    end

    -- A quest section or offer keyed on the keeper's name owns the talk ahead
    -- of the stable menu, as PopulaceStandard routes it.
    if bahamut.questDispatch
        and bahamut.questDispatch.tryRouteEvent(player, npc, npc.actorName) then
        player:endEvent()
        return
    end

    local highestLevel = Quest.highestClassLevel(player)
    local classId = npc:getActorClassId()
    local hasChocobo = player.hasChocobo
    -- Each lender accepts only its own company's issuance.
    local issuance = gcIssuances[classId]
    local hasIssuance = issuance ~= nil and hasChocobo ~= true and
        player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):hasItem(issuance)

    local hasFunds = (player:getItemPackage(bahamut.inventoryLocation.CURRENCY):getItemCount(bahamut.item.GIL) >= rentalPrice)

    callClientFunction(player, 'eventTalkWelcome', player)

    local menuChoice, bardingCode = callClientFunction(player, 'eventAskMainMenu', player, highestLevel, hasFunds,
        hasIssuance, hasChocobo, hasChocobo, menuAppearance(player))

    if menuChoice == 1 then -- Issuance option
        if not hasIssuance then
            callClientFunction(player, 'eventTalkStepBreak', player)
            player:endEvent()
            return
        end

        callClientFunction(player, 'eventTalkMyChocobo', player)
        local nameResponse = callClientFunction(player, 'eventSetChocoboName', true)

        -- The widget returns '' when closed and nil when it fails.
        if nameResponse == nil or nameResponse == '' then
            callClientFunction(player, 'eventCancelChocoboName', player)
            callClientFunction(player, 'eventTalkStepBreak', player)
            player:endEvent()
            return
        end

        -- One native outcome consumes the issuance, grants the whistle and
        -- records ownership; the name and issuance are revalidated there.
        local issued = nil
        if type(nameResponse) == 'string' then
            issued = player:claimChocoboIssuance(issuance, startAppearances[classId], nameResponse)
        end

        if issued == nil or issued.applied ~= true then
            callClientFunction(player, 'eventTalkStepBreak', player)
            player:endEvent()
            return
        end

        callClientFunction(player, 'eventAfterChocoboName', player)

        entity.mountChocobo(player)
        bahamut.teleport.to(player, cityExits[classId], bahamut.spawn.CHOCOBO_GET)
    elseif menuChoice == 2 then -- Summon Bird
        if hasChocobo ~= true then
            player:endEvent()
            return
        end

        entity.mountChocobo(player)
        bahamut.teleport.to(player, cityExits[npc:getActorClassId()], bahamut.spawn.NO_ANIM)
    elseif menuChoice == 3 then -- Change Barding
        if hasChocobo == true and ownsBarding(player, bardingCode) then
            player:setChocoboAppearance(bardingCode)

            -- A grade packet alone did not visibly change a rider's mount on a
            -- live client, so it is sent between leaving and re-entering the state.
            if player:getMountState() == 1 then
                player:changeState(bahamut.actorState.PASSIVE)
                player:setMountState(1)
                player:changeState(bahamut.actorState.MOUNTED)
            end
        end

        callClientFunction(player, 'eventTalkStepBreak', player)
    elseif menuChoice == 5 then -- Rent Bird
        if hasFunds and highestLevel >= rentalLevel then
            local exit = cityExits[npc:getActorClassId()]
            local pos = player:getPos()
            -- Queue the rental directly before the fee. The actions apply in
            -- order and stop at the first failure, so a failed rental save
            -- never charges; a failed charge leaves the rental running.
            player:startChocoboRental(rentalMinutes)
            player:getItemPackage(bahamut.inventoryLocation.CURRENCY):removeItem(bahamut.item.GIL, rentalPrice)
            entity.mountChocobo(player, true)
            -- The client has raised its loading screen, so every rental needs an arrival.
            if exit then
                bahamut.teleport.to(player, exit, bahamut.spawn.CHOCOBO_RENTAL)
            else
                -- CALIBRATION: a stop without a city exit reloads where the player stands.
                getWorldManager():changeZone(player, nil, 0, bahamut.spawn.CHOCOBO_RENTAL,
                    pos[0], pos[1], pos[2], pos[3], pos[4])
            end
        end
    else
        callClientFunction(player, 'eventTalkStepBreak', player)
    end

    player:endEvent()
end

entity.onEventUpdate = function(player, npc)
    if bahamut.questDispatch then
        bahamut.questDispatch.tryRouteEventFinish(
            player, npc, npc.actorName, player:getEventName())
    end

    player:endEvent()
end

entity.mountChocobo = function(player, isRental)
    if isRental then
        player:changeMusic(bahamut.musicMode.FADE_IN, bahamut.musicSong.BO_DOWN)
    else
        player:changeMusic(bahamut.musicMode.FADE_IN, bahamut.musicSong.EORZEA_DE_CHOCOBO)
    end

    player:setMountState(1)
    player:changeSpeed(0.0, 5.0, 10.0, 10.0)
    player:changeState(bahamut.actorState.MOUNTED)
end

return entity
