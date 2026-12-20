-----------------------------------
-- Template: Populace Retainer Manager
-----------------------------------

local entity = {}

-- The name widget returns a string, '' or a negative number on cancel.
local function isTypedName(value)
    return type(value) == 'string' and value ~= ''
end

-- One native call validates the candidate, the name and the count and writes the
-- rows in one transaction. Returns true only when the hire was saved.
local function hire(player, managerClassId, candidateClassId, retainerName)
    local hired = player:hireRetainer(managerClassId, candidateClassId, retainerName)
    return type(hired) == 'table' and hired.applied == true
end

-- Plays the client's finish step after a saved hire, its break step otherwise.
local function finishHire(player, managerClassId, candidateClassId, retainerName)
    if hire(player, managerClassId, candidateClassId, retainerName) then
        callClientFunction(player, 'eventTalkStepFinish')
    else
        callClientFunction(player, 'eventTalkStepBreak')
    end
end

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    local npcActorClass = npc:getActorClassId()
    local retainerIndex = 3001100
    local cutscene = 'rtn0l010'

    if npcActorClass == bahamut.enpcClass.URSULIE then
        cutscene = 'rtn0l010'
        retainerIndex = 3001101
    elseif npcActorClass == bahamut.enpcClass.THAISIE then
        cutscene = 'rtn0u010'
        retainerIndex = 3002101
    elseif npcActorClass == bahamut.enpcClass.GYLES then
        cutscene = 'rtn0g010'
        retainerIndex = 3003101
    else
        return
    end

    -- Refuses a hire at the retainer cap before the dialog opens. The client method
    -- is listed for this class in xivl-client-scripts:lua/registry.json. PROVISIONAL:
    -- mode 1 is the cap refusal; its client text is not yet bound by a tracked record.
    -- The check is advisory; the hire recheck under the row lock still refuses.
    if not player:canHireRetainer() then
        callClientFunction(player, 'eventTalkStepError', 1)
        player:endEvent()
        return
    end

    local introChoice = callClientFunction(player, 'newEventTalkStep1', false)

    if introChoice == 1 then
        local raceChoice = callClientFunction(player, 'eventTalkStep2')

        local retainerChoice
        while true do
            if retainerChoice == 0 then
                raceChoice = callClientFunction(player, 'eventTalkStep22')
            end

            if raceChoice == 0 then
                local randomRetainer = math.random(retainerIndex, (retainerIndex + 74))

                local retainerName = callClientFunction(player, 'eventTalkStep4', randomRetainer)

                if isTypedName(retainerName) then
                    local confirmChoice = callClientFunction(player, 'eventTalkStepFinalAnswer', randomRetainer)

                    if confirmChoice == 1 then
                        finishHire(player, npcActorClass, randomRetainer, retainerName)
                        player:endEvent()
                        return
                    elseif confirmChoice == 3 then
                        raceChoice = 0
                    else
                        player:endEvent()
                        return
                    end
                else
                    callClientFunction(player, 'eventTalkStepBreak')
                    raceChoice = -1
                end
            elseif (raceChoice > 0) and (raceChoice < 16) then
                local retainerRace = ((retainerIndex) + (5 * (raceChoice - 1)))
                local retainerRaceChoices = { retainerRace, retainerRace + 1, retainerRace + 2, retainerRace + 3, retainerRace + 4 }

                entity.shuffle(retainerRaceChoices)

                retainerChoice = callClientFunction(player, 'eventTaklSelectCutSeane', cutscene, retainerRaceChoices[1], retainerRaceChoices[2], retainerRaceChoices[3], retainerRaceChoices[4],
                    retainerRaceChoices[5])

                if retainerChoice == -1 then
                    player:endEvent()
                    return
                elseif retainerChoice > 0 then
                    local retainerName = callClientFunction(player, 'eventTalkStep4', retainerRaceChoices[retainerChoice])

                    if isTypedName(retainerName) then
                        local confirmChoice = callClientFunction(player, 'eventTalkStepFinalAnswer', retainerRaceChoices[retainerChoice])

                        if confirmChoice == 1 then
                            finishHire(player, npcActorClass, retainerRaceChoices[retainerChoice], retainerName)
                            player:endEvent()
                            return
                        elseif confirmChoice == 3 then
                            retainerChoice = 0
                        else
                            player:endEvent()
                            return
                        end
                    else
                        callClientFunction(player, 'eventTalkStepBreak')
                        raceChoice = -1
                    end
                end
            else
                break
            end
        end
    end

    player:endEvent()
end



entity.shuffle = function(tbl)
    for i = #tbl, 2, -1 do
        local j = math.random(i)
        tbl[i], tbl[j] = tbl[j], tbl[i]
    end

    return tbl
end

return entity
