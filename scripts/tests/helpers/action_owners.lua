-----------------------------------
-- Helper: Action Owners
-- Loads the action adapter and every module that registers rules with it, in
-- the order the startup walk loads them. A spec that runs the adapter loads
-- them all, so no rule is silently missing.
-----------------------------------

local owners =
{
    adapter = 'scripts/globals/actions.lua',
    paths =
    {
        'scripts/globals/class_utils/archer.lua',
        'scripts/globals/class_utils/conjurer.lua',
        'scripts/globals/class_utils/gladiator.lua',
        'scripts/globals/class_utils/lancer.lua',
        'scripts/globals/class_utils/marauder.lua',
        'scripts/globals/class_utils/pugilist.lua',
        'scripts/globals/class_utils/thaumaturge.lua',
        'scripts/globals/class_utils/traits.lua',
        'scripts/globals/job_utils/bard.lua',
        'scripts/globals/job_utils/black_mage.lua',
        'scripts/globals/job_utils/dragoon.lua',
        'scripts/globals/job_utils/monk.lua',
        'scripts/globals/job_utils/paladin.lua',
        'scripts/globals/job_utils/warrior.lua',
        'scripts/globals/job_utils/white_mage.lua',
    },
}

-- load(path) runs one file in the caller's environment and returns its value.
-- Returns the adapter's value.
function owners.load(load)
    local adapter = load(owners.adapter)
    for _, path in ipairs(owners.paths) do
        load(path)
    end

    return adapter
end

return owners
