-----------------------------------
-- Tutorial
-- Opening flow and tutorial login setup.
-----------------------------------

bahamut = bahamut or {}
bahamut.tutorial = bahamut.tutorial or {}

function bahamut.tutorial.runOpening(player, actor, options)
    local activeQuest = options.getQuest(player)

    -- Every wait can outlive the handle it was entered with, so each guard
    -- re-resolves; a quest that went away ends the tutorial where it stands.
    local function refreshActiveQuest()
        activeQuest = options.getQuest(player)
        return activeQuest ~= nil
    end

    if activeQuest == nil then
        return nil
    end

    local battleComplete = false

    local function runStage(stage, eventName)
        options.delegate(player, activeQuest, eventName, stage)
    end

    if options.minimumHpLock ~= nil then
        player:setMod(bahamut.modifier.MINIMUM_HP_LOCK, options.minimumHpLock)
    end

    bahamut.widgets.startTutorial(player)

    local isMagic = false
    local isWar = false
    local isCraft = player:isDiscipleOfHand() or player:isDiscipleOfLand()
    local tutorialBranch = nil
    if options.flow == 'uldah' then
        isWar = player:isDiscipleOfWar()
        if isWar then
            tutorialBranch = 'war'
        else
            isMagic = player:isDiscipleOfMagic()
        end
    else
        isMagic = player:isDiscipleOfMagic()
        if not isMagic and not isCraft and options.flow == 'all' then
            tutorialBranch = 'all'
        end
    end

    if not isMagic or options.flow == 'grid' then
        runStage('battle', options.battleEvent)
        player:endEvent()
        battleComplete = waitForSignalOr('playerActive', 'battleComplete') == 'battleComplete'
        if not refreshActiveQuest() then
            return nil
        end

        if not battleComplete then
            wait(1)
            if not refreshActiveQuest() then
                return nil
            end

            kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
            if not refreshActiveQuest() then
                return nil
            end

            runStage('followup', options.followupEvent)
            -- Gridania's magic branch closes this notice before its combat wait.
            if not isMagic then
                player:endEvent()
            end

            -- Disciples of the Hand and Land get the action lesson and no weaponskill steps.
            if isCraft then
                tutorialBranch = 'craft'
                battleComplete = waitForSignalOr('abilityUsed', 'battleComplete') == 'battleComplete'
                if not refreshActiveQuest() then
                    return nil
                end

                if not battleComplete and options.engageBeforeTp ~= nil then
                    options.engageBeforeTp(player)
                end
            elseif options.flow ~= 'grid' or player:isDiscipleOfWar() then
                if options.flow == 'grid' then
                    tutorialBranch = 'war'
                end

                battleComplete = waitForSignalOr('playerAttack', 'battleComplete') == 'battleComplete'
                if not refreshActiveQuest() then
                    return nil
                end
            end
        end

        if not battleComplete and (tutorialBranch == 'all' or tutorialBranch == 'war') then
            if options.engageBeforeTp ~= nil then
                options.engageBeforeTp(player)
            end

            bahamut.widgets.closeTutorial(player)
            bahamut.widgets.showTutorialSuccess(player, bahamut.uiText.ATTACK_SUCCESS)
            bahamut.widgets.openTutorial(player, bahamut.controller.KEYBOARD, bahamut.tutorialId.TP)
            battleComplete = waitForSignalOr('tpOver1000', 'battleComplete') == 'battleComplete'
            if not refreshActiveQuest() then
                return nil
            end
        end

        if not battleComplete and (tutorialBranch == 'all' or tutorialBranch == 'war') then
            player:setMod(bahamut.modifier.MINIMUM_TP_LOCK, 1000)
            bahamut.widgets.closeTutorial(player)
            bahamut.widgets.openTutorial(player, bahamut.controller.KEYBOARD, bahamut.tutorialId.WEAPONSKILLS)
            battleComplete = waitForSignalOr('weaponskillUsed', 'battleComplete') == 'battleComplete'
            if not refreshActiveQuest() then
                return nil
            end

            player:setMod(bahamut.modifier.MINIMUM_TP_LOCK, 0)
            if not battleComplete then
                bahamut.widgets.closeTutorial(player)
                bahamut.widgets.showTutorialSuccess(player, bahamut.uiText.WEAPONSKILL_SUCCESS)
            end
        end
    end

    if isMagic and not battleComplete then
        -- Gridania's target delegate already opens the class lesson.
        -- Its standalone magic intro restarts the MAN0G010 entry scene.
        if options.flow ~= 'grid' then
            runStage('magic', options.magicEvent)
        end

        player:endEvent()
        wait(1)
        if not refreshActiveQuest() then
            return nil
        end

        if options.firstSpellMessage ~= nil then
            battleComplete = waitForSignalOr('spellUsed', 'battleComplete') == 'battleComplete'
            if not refreshActiveQuest() then
                return nil
            end

            if not battleComplete then
                player:sendGameMessageLocalizedDisplayName(activeQuest,
                    options.firstSpellMessage.text, bahamut.messageType.SAY,
                    options.firstSpellMessage.sender)
            end
        end

        -- Widgets need no event context. Reopening the notice here can
        -- overlap the client's spell command cleanup and block casting.
        if not battleComplete then
            bahamut.widgets.closeTutorial(player)
            bahamut.widgets.openTutorial(player, bahamut.controller.KEYBOARD, bahamut.tutorialId.DEFEATENEMY)
            if options.engageMagic ~= nil then
                options.engageMagic(player)
            end
        end

        if options.magicWaitInBranch and not battleComplete then
            waitForSignal('battleComplete')
            if not refreshActiveQuest() then
                return nil
            end

            wait(3)
            if not refreshActiveQuest() then
                return nil
            end

            bahamut.widgets.closeTutorial(player)
            bahamut.widgets.showTutorialSuccess(player, bahamut.uiText.SPELL_SUCCESS)
            kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
            player:endEvent()
        end
    end

    local magicFinished = isMagic and options.magicWaitInBranch and not battleComplete
    if not magicFinished then
        if not battleComplete then
            waitForSignal('battleComplete')
            if not refreshActiveQuest() then
                return nil
            end
        end

        wait(3)
        if not refreshActiveQuest() then
            return nil
        end

        bahamut.widgets.closeTutorial(player)
        if isMagic then
            bahamut.widgets.showTutorialSuccess(player, bahamut.uiText.SPELL_SUCCESS)
            kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
            player:endEvent()
        end
    end

    local worldMaster = getWorldMaster()
    player:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 0)
    -- The scripted-loss lock holds regen off, so the duty's end restores the
    -- pool for every city opener sharing this stage machine; guarded since
    -- not every host surface models HP.
    if type(player.setHP) == 'function' and type(player.getMaxHP) == 'function' then
        player:setHP(player:getMaxHP())
    end

    player:sendUserData('attention', worldMaster, '', bahamut.gameMessage.GUILDLEVE_ENEMY_DEFEATED, options.attentionValue)
    wait(2)
    if not refreshActiveQuest() then
        return nil
    end

    player:changeMusic(bahamut.musicSong.STREAMLESS_7)
    player:changeState(0)
    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    if not refreshActiveQuest() then
        return nil
    end

    runStage('final', options.finalEvent)
    if not refreshActiveQuest() then
        return nil
    end

    bahamut.quest.armCompletion(player, activeQuest, 'coroutineComplete')
    return activeQuest
end

local function ensureStarterQuest(player, questId)
    if player:hasQuest(questId) == false and player:hasCompletedQuest(questId) == false then
        player:addQuest(questId)
        return true
    end

    return false
end

function bahamut.tutorial.onLogin(player, firstLogin)
    local initialTown = player:getInitialTown()
    local zoneId = player:getZoneId()
    local townProfile = bahamut.starterProfile.towns[initialTown]

    local pendingOpenerQuest = 0
    if townProfile ~= nil and
        (firstLogin or zoneId == townProfile.zoneId) and
        ensureStarterQuest(player, townProfile.questId) then
        pendingOpenerQuest = townProfile.questId
    end

    -- The home city's aetheryte is the default home point, so Return works
    -- before the player has touched one. Opener creation or recovery never
    -- replaces a saved home point; only a missing one is filled in.
    if townProfile ~= nil and player:getHomePoint() == 0 then
        player:setHomePoint(townProfile.homepoint)
    end

    local directorTown = bahamut.starterProfile.townByZone[zoneId]
    local directorProfile = bahamut.starterProfile.towns[directorTown]
    local opener = directorProfile ~= nil and player:getQuest(directorProfile.questId) or nil
    local canReplay = directorProfile ~= nil and player:hasQuest(directorProfile.questId) and
        opener ~= nil and opener:getPhase() <= 5 and
        player:getCharVar('Quest[' .. directorProfile.questId .. ']Prog') <= 5
    if directorProfile ~= nil and
        (canReplay or pendingOpenerQuest == directorProfile.questId) then
        local director = player:getZone():createDirector('OpeningDirector', false)
        player:addDirector(director)
        director:startDirector(directorProfile.startImmediately)
        player:setLoginDirector(director)
        player:kickEvent(director, 'noticeEvent', true)

        player.positionX = directorProfile.position.x
        player.positionY = directorProfile.position.y
        player.positionZ = directorProfile.position.z
        player.rotation = directorProfile.position.rotation
        -- The definition wrapper also clears CharVars left stale by the native calls.
        Quest.getByQuestId(directorProfile.questId):clearQuestData(player)
        player:getQuest(directorProfile.questId):clearQuestFlags()
    end
end

local openingDirector = Director:new('OpeningDirector')

function openingDirector.onEventStarted(player, actor, triggerName)
    local noticeQuest = nil
    if player:hasQuest(bahamut.quest.mainScenario.SHAPELESS_MELODY) == true then
        noticeQuest = player:getQuest(bahamut.quest.mainScenario.SHAPELESS_MELODY)
    elseif player:hasQuest(bahamut.quest.mainScenario.SUNDERED_SKIES) == true then
        noticeQuest = player:getQuest(bahamut.quest.mainScenario.SUNDERED_SKIES)
    elseif player:hasQuest(bahamut.quest.mainScenario.FLOWERS_FOR_ALL) == true then
        noticeQuest = player:getQuest(bahamut.quest.mainScenario.FLOWERS_FOR_ALL)
    end

    -- The intro delegate must replay after a mid-opening relog to avoid a black screen.
    if noticeQuest ~= nil then
        callClientFunction(player, 'delegateEvent', player, noticeQuest, 'processTtrNomal001withHQ')
    end

    player:endEvent()

    if noticeQuest ~= nil then
        noticeQuest:updateENpcs()
    end
end


function openingDirector.onEventUpdate(player, npc)
end

return bahamut.tutorial
