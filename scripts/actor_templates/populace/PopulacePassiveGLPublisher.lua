-----------------------------------
-- Template: Populace Passive GL Publisher
-----------------------------------

---@type BahamutActorScript
local entity = {}

-- worldMaster rows sent around an accept: 50152 names the leve, 50141 the remaining allowance.
local MSG_LEVE_ACCEPTED = 50152
local MSG_LEVE_ALLOWANCE_REMAINING = 50141

local function callPublisher(player, method, ...)
    local result, detail = player[method](player, ...)
    if detail ~= nil then
        error(detail)
    end

    return result
end

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc)
    local visit = callPublisher(player, 'visitLocalGuildlevePublisher')
    if visit == nil or visit.enabled ~= true then
        callClientFunction(player, 'talkOfferWelcome', player, visit and visit.allowance or 0)
        callClientFunction(player, 'talkOfferMaxOver', nil)
    else
        callClientFunction(player, 'talkOfferWelcome', player, visit.allowance)
        while true do
            -- xivl-client-scripts:docs/local-guildleve-publisher-contract.md, pack positions 1-8.
            local classes =
            {
                bahamut.classId.CRP,
                bahamut.classId.BSM,
                bahamut.classId.ARM,
                bahamut.classId.GSM,
                bahamut.classId.LTW,
                bahamut.classId.WVR,
                bahamut.classId.ALC,
                bahamut.classId.CUL,
            }
            local pack = callClientFunction(player, 'askOfferPack', player)
            if pack == nil then
                break
            end

            local classId = classes[pack]
            if classId ~= nil then
                visit = callPublisher(player, 'visitLocalGuildlevePublisher', classId)
                if visit == nil or visit.enabled ~= true or visit.refused then
                    callClientFunction(player, 'talkOfferMaxOver', nil)
                else
                    while true do
                        local rank = callClientFunction(player, 'askOfferRank', player)
                        if rank == nil then
                            break
                        end

                        local cards = visit.bands[rank]
                        if cards ~= nil then
                            while true do
                                local ids = {}
                                for slot = 1, 8 do
                                    ids[slot] = cards[slot] and cards[slot].guildleveId or 0
                                end

                                -- Argument 2 is unused; positive results retain the original eight-slot index.
                                local slot = callClientFunction(player, 'askOfferQuest', player, 2, unpack(ids))
                                if slot == nil then
                                    break
                                end

                                local offer = cards[slot]
                                if offer ~= nil then
                                    if offer.refused or visit.allowance == 0 then
                                        callClientFunction(player, 'talkOfferMaxOver', nil)
                                    else
                                        local confirmed = true
                                        if offer.retry then
                                            confirmed = callClientFunction(player, 'askRetryRegionalleve',
                                                offer.guildleveId, visit.allowance) == 1
                                        end

                                        if confirmed then
                                            local accepted = callPublisher(player, 'acceptLocalGuildlevePublisherOffer',
                                                offer.packId, offer.position, offer.guildleveId, offer.generation,
                                                offer.attemptGeneration, true, offer.retry)
                                            if accepted ~= nil then
                                                visit.allowance = accepted.allowance
                                                cards[slot] = nil
                                                player:sendGameMessage(getWorldMaster(), MSG_LEVE_ACCEPTED,
                                                    bahamut.messageType.SYSTEM, offer.guildleveId)
                                                callClientFunction(player, 'talkOfferDecide', nil)
                                                player:sendGameMessage(getWorldMaster(),
                                                    MSG_LEVE_ALLOWANCE_REMAINING, bahamut.messageType.SYSTEM,
                                                    accepted.allowance)
                                            else
                                                callClientFunction(player, 'talkOfferMaxOver', nil)
                                            end
                                        end
                                    end
                                end
                            end
                        end
                    end
                end
            end
        end
    end

    callClientFunction(player, 'finishTalkTurn', nil)
    player:endEvent()
end

entity.onEventUpdate = function(player, npc, step, menuOptionSelected, lsName, lsCrest)

end

return entity
