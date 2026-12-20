-----------------------------------
-- Spec: Command Park Beats
-----------------------------------

describe('command press over a background director park (step DSL)', function()
    local SUNDERED_SKIES = bahamut.quest.mainScenario.SUNDERED_SKIES
    local OP_KICK_EVENT = 0x012F
    local ACTIVATE_COMMAND_ACTOR = 0xA0F05209

    it('presses a command over the opener park, then ticks and drains the resume', function()
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = 166,
                mainSkill = 3,
                quests = { { id = SUNDERED_SKIES, phase = 5 } },
            })
        local directorId = p:seedDirector('Quest/QuestDirectorMan0g001')
        local playerActor = p.player.sessionId

        p:steps(
            {
                {
                    step = 'opener delegates the active-mode tutorial and yields',
                    trigger = { actor = directorId, event = 'noticeEvent', kind = 5 },
                    expect =
                    {
                        { 'expectSucceeded' },
                        { 'expectDelegatedEvent', 'processTtrBtl001' },
                    },
                },

                {
                    step = 'resume runs endEvent and parks on waitForSignal(playerActive)',
                    advanceEvent = {},
                    expect =
                    {
                        { 'expectEnd' },
                        { 'assertWaitSignal', 'playerActive' },
                    },
                },

                {
                    step = 'command press ends its own event and re-parks the opener on wait(1)',
                    trigger =
                    {
                        actor = playerActor,
                        event = 'commandForced',
                        kind = 2,
                        owner = ACTIVATE_COMMAND_ACTOR,
                    },
                    expect =
                    {
                        { 'expectSucceeded' },
                        { 'expectEnd' },
                        { 'assertWaitTime', 1 },
                    },
                },

                {
                    step = 'first tick stamps the wait(1) park without resuming it',
                    tick = { ms = 1000 },
                    expect =
                    {
                        { 'assertWaitTime', 1 },
                    },
                },

                {
                    step = 'second tick elapses wait(1) and resumes the opener',
                    tick = { ms = 1100 },
                    expect =
                    {
                        { 'assertHasPendingSends' },
                    },
                },

                {
                    step = 'drain yields the kickEventContinue re-arm',
                    drain = {},
                    expect =
                    {
                        { 'expectOpcode', OP_KICK_EVENT },
                    },
                },
            })
    end)
end)
