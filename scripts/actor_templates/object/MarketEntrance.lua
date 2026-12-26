-----------------------------------
-- Template: Market Entrance
-----------------------------------

-- Client event contracts: docs/scripting/client-event-functions.md

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end


local cityInfo =
{                               -- wardPlaceName, exitPlaceName, gcHQPlaceName, questAreaName
    { 1093, 1087, 1512, 1091 }, -- Limsa
    { 2099, 2091, 2526, 2095 }, -- Gridania
    { 3098, 3091, 3514, 3095 }, -- Ul'dah
}

local gcEntrance =
{
    [1512] = bahamut.zone.MAELSTROM_COMMAND,
    [2526] = bahamut.zone.ADDERS_NEST,
    [3514] = bahamut.zone.HALL_OF_FLAMES,
}

local city =
{
    [bahamut.enpcClass.LIMSA_MARKET_WARD_ENTRANCE] = 1,
    [bahamut.enpcClass.GRIDANIA_MARKET_WARD_ENTRANCE] = 2,
    [bahamut.enpcClass.MARKET_ENTRANCE] = 3,
    [bahamut.enpcClass.MSEPTHA] = 1,
    [bahamut.enpcClass.TORSEFERS] = 2,
    [bahamut.enpcClass.EDINE] = 3,
}

-- The ward exit classes are shared by all three cities, so a ward zone names
-- its city before the actor class does.
local cityByZone =
{
    [bahamut.zone.MARKET_WARDS] = 1,
    [bahamut.zone.MARKET_WARDS_160] = 2,
    [bahamut.zone.MARKET_WARDS_180] = 3,
}

-- Quest area options per city (the cityInfo row): the quest whose hooks own
-- the option, the zone the archway stands in, and the hooks it calls by name.
-- Limsa has no quest area route. A route with no fallback warp is owned whole
-- by its entry hook.
local questAreaRoutes =
{
    [2] =
    {
        questId = bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN,
        zoneId = bahamut.zone.GRIDANIA_206,
        isOffered = 'isPeasantsWardOffered',
        onEntry = 'onPeasantsWardEntry',
    },
    [3] =
    {
        questId = bahamut.quest.mainScenario.FADE_TO_WHITE,
        zoneId = bahamut.zone.ULDAH,
        isOffered = 'isMerchantWardsOffered',
        onEntry = 'onMerchantWardsEntry',
        fallbackWarp = bahamut.teleport.id.MERCHANTS_WARD,
    },
}



entity.onEventStarted = function(player, npc, triggerName)
    if bahamut and bahamut.questDispatch
        and bahamut.questDispatch.tryRouteEvent(player, npc, npc.actorName) then
        player:endEvent()
        return
    end

    local pos = player:getPos()
    local currZone = pos[4]
    local npcCity = cityByZone[currZone] or city[npc:getActorClassId()] or 1
    local wardPlaceName = cityInfo[npcCity][1] -- Market Wards category name. Identical in all languages except Japanese
    local exitPlaceName = cityInfo[npcCity][2] -- Central Limsa Lominsa / Heartstream / The Fronds
    local gcHQPlaceName = cityInfo[npcCity][3] -- Maelstrom Command / Adders' Nest / Hall of Flames
    local questAreaName = 0                    -- Sailors Ward / Peasants Ward / Merchants Ward
    local route = questAreaRoutes[npcCity]
    local routeQuest = nil
    if route ~= nil and currZone == route.zoneId then
        local definition = Quest.getByQuestId(route.questId)
        local isOffered = definition ~= nil and definition[route.isOffered] or nil
        if isOffered ~= nil and isOffered(player) then
            questAreaName = cityInfo[npcCity][4]
            routeQuest = definition
        end
    end

    local district = bahamut.market.cities[npcCity]
    local wardListStart = district.firstPlaceKey
    local wardListCount = bahamut.market.districtCount
    local showItemSearchCounter = true
    local worldMaster = getWorldMaster()

    if currZone == bahamut.zone.LIMSA_LOMINSA or currZone == bahamut.zone.LIMSA_LOMINSA_230 or currZone == bahamut.zone.GRIDANIA or currZone == bahamut.zone.GRIDANIA_206 or currZone == bahamut.zone.ULDAH or currZone == bahamut.zone.ULDAH_209 then
        exitPlaceName = 0 -- If in city, hide city menu option
    elseif currZone == bahamut.zone.MAELSTROM_COMMAND or currZone == bahamut.zone.ADDERS_NEST or currZone == bahamut.zone.HALL_OF_FLAMES then
        gcHQPlaceName = 0 -- If in GC Office, hide office menu option
    end

    -- The map answers item search requests only in the zone that opened the search.
    player:setLocalVar('itemSearchZone', currZone)

    local choice = callClientFunction(player, 'eventPushChoiceAreaOrQuest', exitPlaceName, wardPlaceName, gcHQPlaceName, questAreaName, showItemSearchCounter, bahamut.item.BADERONS_RECOMMENDATION)

    while true do
        if choice == wardPlaceName then -- Market Wards
            local wardSelect = callClientFunction(player, 'eventPushStepPrvMarket', wardListStart, wardListCount, 0)

            if bahamut.market.getCityForDistrict(district.region, wardSelect) == npcCity then
                player:sendGameMessage(player, worldMaster, bahamut.gameMessage.MOVING_TO_PLACE, bahamut.messageType.SYSTEM, wardSelect)
                local playerRot = math.randomFloat(-3.14, 3.14)
                wait(1)
                -- Item search shows a seller under this district.
                player:setCharVar('marketDistrict', wardSelect - wardListStart + 1)
                bahamut.teleport.toMarketWard(player, npcCity, playerRot)
                player:sendUserData('attention', worldMaster, '', bahamut.gameMessage.ID_60003, wardSelect)

                break
            end
        elseif choice == 1519 or choice == 2534 or choice == 3533 then -- Mercantile Houses
            -- The client contract supplies no destination; the menu is shown again.
        elseif choice == 1512 or choice == 2526 or choice == 3514 then -- GC Office
            player:sendGameMessage(player, worldMaster, bahamut.gameMessage.MOVING_TO_PLACE, bahamut.messageType.SYSTEM, choice)
            wait(1)
            bahamut.teleport.toCompanyHeadquarters(player, gcEntrance[choice])
            break
        elseif choice == 1087 or choice == 2091 or choice == 3091 then -- Exiting to City
            player:sendGameMessage(player, worldMaster, bahamut.gameMessage.MOVING_TO_PLACE, bahamut.messageType.SYSTEM, choice)
            wait(1)
            bahamut.teleport.exitMarketWard(player, npcCity)
            break
        elseif choice == questAreaName and questAreaName ~= 0 then -- the city's quest area
            local onEntry = routeQuest[route.onEntry]
            if (onEntry == nil or not onEntry(player)) and route.fallbackWarp ~= nil then
                bahamut.teleport.to(player, route.fallbackWarp, bahamut.spawn.NO_ANIM)
            end

            break
        elseif choice == nil or choice == 0 or choice == -3 then -- Menu Closed
            break
        end

        choice = callClientFunction(player, 'eventPushChoiceAreaOrQuest', exitPlaceName, wardPlaceName, gcHQPlaceName, questAreaName, showItemSearchCounter, bahamut.item.BADERONS_RECOMMENDATION)
    end

    player:endEvent()
end

return entity
