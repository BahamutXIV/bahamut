-----------------------------------
-- Spec: NPC Linkshell Command
-----------------------------------

describe('NpcLinkshellChatCommand pending-quest index', function()
    local path = 'scripts/commands/client/NpcLinkshellChatCommand.lua'

    local function loadCommand(env)
        local chunk, err = loadfile(path)
        assert(chunk, err)
        setfenv(chunk, env)
        return chunk()
    end

    local function makeEnv(rec, definitions)
        local env =
        {
            _G = false,
            bahamut = {},
            -- Quest is a top-level framework global, so its stub
            -- sits directly on env rather than nested under env.bahamut.
            Quest =
            {
                getByQuestId = function(id) return definitions[id] end,
            },
        }
        env._G = env
        return env
    end

    local function makePlayer(rec, pending)
        return
        {
            getNpcLsQuestForIndex = function(_self, index)
                rec.indexes[#rec.indexes + 1] = index
                return pending.index or 0
            end,
            getSolePendingNpcLsQuest = function() return pending.sole or 0 end,
            getQuest = function(_self, id)
                return
                {
                    _questId = id,
                    getNpcLsFrom = function() return 1 end,
                    getNpcLsMsgStep = function() return 0 end,
                }
            end,
            endEvent = function() rec.calls[#rec.calls + 1] = 'endEvent' end,
        }
    end

    local function definition(rec, id)
        return
        {
            onNpcLS = function()
                rec.calls[#rec.calls + 1] = 'onNpcLS:' .. id
            end,
        }
    end

    it('routes the pending quest read inline', function()
        local rec = { calls = {}, indexes = {} }
        local definitions = { [110010] = definition(rec, '110010') }
        local command = loadCommand(makeEnv(rec, definitions))
        local player = makePlayer(rec, { sole = 110010 })

        command.onEventStarted(player, {}, 'commandRequest', nil)
        assert(rec.calls[1] == 'onNpcLS:110010',
            'the pending quest must receive the read')
        -- The live client answers a pearl read only with fresh event starts,
        -- so a deferred-finish transport can never fire; its absence is the
        -- contract.
        assert(command.onEventUpdate == nil,
            'the read must complete inline with no deferred finish transport')
    end)

    it('closes an unclaimed click', function()
        local rec = { calls = {}, indexes = {} }
        local command = loadCommand(makeEnv(rec, {}))
        local player = makePlayer(rec, {})

        command.onEventStarted(player, {}, 'commandRequest', 2)
        assert(rec.indexes[1] == 2, 'the zero-based index hint must be preferred')
        assert(rec.calls[1] == 'endEvent',
            'an unclaimed click must close the window')
    end)
end)
