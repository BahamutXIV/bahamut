-----------------------------------
-- Spec: Director Helper Surface
-----------------------------------

describe('starter director helper surface', function()
    setup(function()
        dofile('scripts/enum/music.lua')
        dofile('scripts/globals/events.lua')
        dofile('scripts/globals/tutorial.lua')
        dofile('scripts/globals/widgets.lua')
        dofile('scripts/enum/controller.lua')
        dofile('scripts/enum/tutorial.lua')
        dofile('scripts/enum/modifier.lua')
        dofile('scripts/enum/quest.lua')
    end)

    describe('coroutine + event-flow helpers (globals/events.lua)', function()
        it('dismissNowLoadingVeil emits the questBaseRewardSeting delegate', function()
            local recorded = {}
            local player =
            {
                runEventFunction = function(self, name, ...)
                    recorded[#recorded + 1] = { name = name, args = { ... } }
                end,
            }
            local quest = { tag = 'quest-actor' }

            local co = coroutine.create(dismissNowLoadingVeil)
            local ok, waitKind, waitArg = coroutine.resume(co, player, quest)

            assert(ok, 'dismissNowLoadingVeil coroutine should resume without error')
            assert(#recorded == 1,
                'dismissNowLoadingVeil should emit exactly one runEventFunction, got '
                .. #recorded)
            assert(recorded[1].name == 'delegateEvent',
                'dismissNowLoadingVeil should delegate via delegateEvent, got '
                .. tostring(recorded[1].name))
            assert(recorded[1].args[1] == player,
                'delegate arg 1 should be the player')
            assert(recorded[1].args[2] == quest,
                'delegate arg 2 should be the quest owner actor')
            assert(recorded[1].args[3] == 'questBaseRewardSeting',
                'delegate should target questBaseRewardSeting (the slot-66 fade), got '
                .. tostring(recorded[1].args[3]))
            assert(waitKind == '_WAIT_EVENT',
                'dismissNowLoadingVeil should park on _WAIT_EVENT, got '
                .. tostring(waitKind))
            assert(waitArg == player,
                'the _WAIT_EVENT yield should carry the player')
        end)
    end)

    describe('tutorial widget helpers (globals/widgets.lua)', function()
        it('startTutorialMode is a function', function()
            assert(type(bahamut.widgets.startTutorial) == 'function',
                'startTutorialMode should be a function, got '
                .. type(bahamut.widgets.startTutorial))
        end)

        it('endTutorialMode is a function', function()
            assert(type(bahamut.widgets.endTutorial) == 'function',
                'endTutorialMode should be a function, got '
                .. type(bahamut.widgets.endTutorial))
        end)

        it('openTutorialWidget is a function', function()
            assert(type(bahamut.widgets.openTutorial) == 'function',
                'openTutorialWidget should be a function, got '
                .. type(bahamut.widgets.openTutorial))
        end)

        it('closeTutorialWidget is a function', function()
            assert(type(bahamut.widgets.closeTutorial) == 'function',
                'closeTutorialWidget should be a function, got '
                .. type(bahamut.widgets.closeTutorial))
        end)

        it('showTutorialSuccessWidget is a function', function()
            assert(type(bahamut.widgets.showTutorialSuccess) == 'function',
                'showTutorialSuccessWidget should be a function, got '
                .. type(bahamut.widgets.showTutorialSuccess))
        end)
    end)

    describe('bahamut.controller enum (enum/controller.lua)', function()
        it('bahamut.controller table exists', function()
            assert(type(bahamut.controller) == 'table',
                'bahamut.controller should be a table, got '
                .. type(bahamut.controller))
        end)

        it('KEYBOARD is defined', function()
            assert(bahamut.controller.KEYBOARD ~= nil,
                'bahamut.controller.KEYBOARD should be defined')
        end)

        it('GAMEPAD is defined', function()
            assert(bahamut.controller.GAMEPAD ~= nil,
                'bahamut.controller.GAMEPAD should be defined')
        end)
    end)

    describe('bahamut.tutorialId enum (enum/tutorial.lua)', function()
        it('bahamut.tutorialId table exists', function()
            assert(type(bahamut.tutorialId) == 'table',
                'bahamut.tutorialId should be a table, got '
                .. type(bahamut.tutorialId))
        end)

        it('TP widget id is defined', function()
            assert(bahamut.tutorialId.TP ~= nil,
                'bahamut.tutorialId.TP should be defined')
        end)

        it('WEAPONSKILLS widget id is defined', function()
            assert(bahamut.tutorialId.WEAPONSKILLS ~= nil,
                'bahamut.tutorialId.WEAPONSKILLS should be defined')
        end)

        it('CASTING widget id is defined', function()
            assert(bahamut.tutorialId.CASTING ~= nil,
                'bahamut.tutorialId.CASTING should be defined')
        end)
    end)

    describe('shared opening tutorial quest handles', function()
        -- The fight reports won at the first wait, so a Disciple of Hand runs the
        -- battle stage and then the tail.
        local function runCrafterTail(getQuest)
            local env = { bahamut = {} }
            for name, value in pairs(bahamut) do
                env.bahamut[name] = value
            end

            env.bahamut.widgets = {}
            env.bahamut.tutorial = {}
            for _, name in ipairs(
                {
                    'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                    'select', 'string', 'table', 'math', 'coroutine', 'assert',
                    'setmetatable', 'getmetatable', 'unpack',
                }) do
                env[name] = _G[name]
            end

            env.Director = { new = function() return {} end }
            env._G = env
            env.bahamut.widgets.startTutorial = function() end
            env.bahamut.widgets.closeTutorial = function() end
            env.wait = function() coroutine.yield('_WAIT_TIME') end
            env.kickEventContinue = function() coroutine.yield('_WAIT_EVENT') end
            env.waitForSignalOr = function() return 'battleComplete' end
            env.getWorldMaster = function() return {} end
            local chunk, err = loadfile('scripts/globals/tutorial.lua')
            assert(chunk, err)
            setfenv(chunk, env)
            chunk()

            local delegates = 0
            local music
            local player =
            {
                isDiscipleOfWar = function() return false end,
                isDiscipleOfMagic = function() return false end,
                isDiscipleOfHand = function() return true end,
                isDiscipleOfLand = function() return false end,
                setMod = function() end,
                sendUserData = function() end,
                changeMusic = function(_self, song) music = song end,
                changeState = function() end,
                endEvent = function() end,
            }
            local options =
            {
                getQuest = getQuest,
                flow = 'uldah',
                magicEvent = 'magic',
                battleEvent = 'battle',
                followupEvent = 'followup',
                finalEvent = 'final',
                attentionValue = 3,
                magicWaitInBranch = true,
                delegate = function() delegates = delegates + 1 end,
            }

            local result
            local co = coroutine.create(function()
                result = env.bahamut.tutorial.runOpening(
                    player, {}, options)
            end)
            local ok, resumeErr = coroutine.resume(co)
            assert(ok, resumeErr)
            while coroutine.status(co) ~= 'dead' do
                ok, resumeErr = coroutine.resume(co)
                assert(ok, resumeErr)
            end

            return result, delegates, music
        end

        it('re-resolves the owned quest at every guard', function()
            local lookups = 0
            local handles = {}
            local result, _, music = runCrafterTail(function()
                lookups = lookups + 1
                handles[lookups] = { lookup = lookups }
                return handles[lookups]
            end)
            assert(lookups > 1,
                'a handle held across a wait must be re-resolved, got '
                .. tostring(lookups) .. ' lookups')
            assert(result == handles[lookups],
                'the tutorial must return its most recent handle')
            assert(music == 7, 'the opening tutorial tail should keep song 7')
        end)

        it('ends the tutorial when the quest goes away mid-wait', function()
            local lookups = 0
            local result, delegates = runCrafterTail(function()
                lookups = lookups + 1
                return lookups == 1 and {} or nil
            end)
            assert(result == nil,
                'a vanished quest must end the tutorial')
            assert(delegates == 1,
                'a vanished quest must not reach past the battle delegate')
        end)
    end)

    describe('bahamut.modifier constants used by Sundered_Skies', function()
        it('MINIMUM_TP_LOCK is defined', function()
            assert(bahamut.modifier.MINIMUM_TP_LOCK ~= nil,
                'bahamut.modifier.MINIMUM_TP_LOCK should be defined')
        end)
    end)
end)
