-- Loads the production interaction globals from the repository root so the
-- interface probe routes through the real quest_dispatch rather than a stand-in.
-- ctest runs from the repo root, which is what these relative paths resolve to.

package.path = 'scripts/?.lua;' .. package.path

local kInteractionGlobals =
{
    'scripts/globals/events.lua',
    'scripts/globals/interaction/actor_base.lua',
    'scripts/globals/interaction/director.lua',
    'scripts/globals/interaction/quest.lua',
    'scripts/globals/interaction/quest_dispatch.lua',
    'scripts/globals/interaction/quest_transition.lua',
    'scripts/globals/npc_registry.lua',
    'scripts/globals/grand_company.lua',
    'scripts/globals/interaction/quest_rewards.lua',
}

for _, path in ipairs(kInteractionGlobals) do
    dofile(path)
end

-- The interface section: its completion handler records the trailing result the
-- dispatcher threads in, which is what the interface probe asserts on.
bahamut.questDispatch.registerSection(
    { questId = 110001 },
    {
        priority = bahamut.questPriority.DEFAULT,
        onFinish = function(_, _, _, _, _, eventResult)
            EVENT_RESULT_INTERFACE_HANDLER = eventResult
            return NoAction:new()
        end,
    },
    23001,
    'event_result_interface',
    {})

function onZoneIn(player, zone)
end

function onBeginLogin(player)
end
