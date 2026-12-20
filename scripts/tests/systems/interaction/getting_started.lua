-----------------------------------
-- Spec: Getting Started guide menus
-----------------------------------

describe('getting started menus', function()
    local function drive(npcName, choice)
        local calls = {}
        local env =
        {
            bahamut = {},
            getStaticActor = function(actorName)
                return { _actor = actorName }
            end,
            callClientFunction = function(_player, _functionName, _target, guide, eventName)
                calls[#calls + 1] = { actor = guide._actor, event = eventName }
                return choice
            end,
        }
        for _, path in ipairs({ 'scripts/data/city_guides.lua', 'scripts/globals/city_guides.lua' }) do
            local chunk = assert(loadfile(path))
            setfenv(chunk, env)
            chunk()
        end

        local routed = env.bahamut.cityGuides.talk({}, npcName)
        return routed, calls
    end

    local guides =
    {
        {
            npc = 'Baderon',
            actor = 'Trl0l1',
            start = 'processEventBaderonStart',
            topics = { 'processEvent640', 'processEvent650' },
        },
        {
            npc = 'Miounne',
            actor = 'Trl0g1',
            start = 'processEventMiounneStart',
            topics = { 'processEvent225', 'processEvent230' },
        },
        {
            npc = 'Momodi',
            actor = 'Trl0u1',
            start = 'processEventMomodiStart',
            topics = { 'processEvent235', 'processEvent240' },
        },
    }

    for _, guide in ipairs(guides) do
        it(guide.npc .. ' plays each chosen explainer on its own guide actor', function()
            for choice, topic in ipairs(guide.topics) do
                local routed, calls = drive(guide.npc, choice)
                assert(routed == true, guide.npc .. ' should answer the menu')
                assert(#calls == 2 and calls[1].actor == guide.actor and
                    calls[1].event == guide.start,
                    guide.npc .. ' should open its own menu event')
                assert(calls[2].actor == guide.actor and calls[2].event == topic,
                    guide.npc .. ' choice ' .. choice .. ' should play ' .. topic)
            end
        end)

        it(guide.npc .. ' plays nothing more when the menu is dismissed', function()
            local routed, calls = drive(guide.npc, 0)
            assert(routed == true and #calls == 1,
                guide.npc .. ' should end quietly on a dismissed menu')
        end)
    end

    it('answers no menu for an unlisted NPC', function()
        local routed, calls = drive('Isaudorel', 1)
        assert(routed == false and #calls == 0,
            'only the three city guides own a Getting Started menu')
    end)
end)
