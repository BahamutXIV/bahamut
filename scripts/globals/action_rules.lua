-----------------------------------
-- Action Rules
-- Ordered extension points the action adapter (globals/actions.lua) consults
-- for rules that belong to one class or job. The owning module declares all
-- of its rules as one set when it loads:
--
--   local registration = bahamut.actionRules.begin('globals/class_utils/archer')
--   registration.add(stage, order, name, rule)
--   registration.commit()
--
-- The source is the module's name. Committing replaces everything that source
-- registered before, so a reload drops removed rules and renames cleanly; a
-- load that fails before the commit, or a commit that is refused, leaves the
-- previous set in place. Orders in a stage are unique across sources and run
-- ascending. The adapter walks bahamut.actionRules.stages[stage]; an empty
-- stage costs one length check. docs/gameplay/combat-commands.md lists each
-- stage's arguments.
-----------------------------------

bahamut = bahamut or {}
bahamut.actionRules = bahamut.actionRules or {}

local rules = bahamut.actionRules
local npcActorIdFloor = 0x40000000

-- A stage's rule is a function, or a table of the named functions.
local stageRules =
{
    sourceView = 'function',
    commandStart = 'function',
    playerCommandStart = 'function',
    physicalAttackScale = 'function',
    forcedCrit = 'function',
    physicalMiss = 'function',
    physicalHit = 'function',
    enmity = 'function',
    autoAttackEnmity = 'function',
    magicBaseScale = 'function',
    magicAttackPower = 'function',
    healAmount = 'function',
    spellDamage = 'function',
    critRamp = { 'read', 'spend' },
    statusAccuracy = 'function',
    statusChanceBonus = 'function',
    statusMarker = 'function',
}

rules.stages = rules.stages or {}
for stage in pairs(stageRules) do
    rules.stages[stage] = rules.stages[stage] or {}
end

-- The modules that registered a set, by module name.
rules.sources = rules.sources or {}

local function checkRule(stage, order, name, rule)
    assert(rules.stages[stage] ~= nil and stageRules[stage] ~= nil, 'unknown action rule stage ' .. tostring(stage))
    assert(type(order) == 'number' and order == math.floor(order),
        'action rule ' .. tostring(name) .. ' needs a whole-number order')
    assert(type(name) == 'string' and name ~= '', 'an action rule needs a name')

    local shape = stageRules[stage]
    if shape == 'function' then
        assert(type(rule) == 'function', 'action rule ' .. name .. ' must be a function')
    else
        assert(type(rule) == 'table', 'action rule ' .. name .. ' must be a table')
        for _, member in ipairs(shape) do
            assert(type(rule[member]) == 'function', 'action rule ' .. name .. ' needs a ' .. member .. ' function')
        end
    end
end

function rules.begin(source)
    assert(type(source) == 'string' and source ~= '', 'an action rule set needs a module name')

    local pending = {}
    local registration = {}

    function registration.add(stage, order, name, rule)
        checkRule(stage, order, name, rule)
        pending[#pending + 1] = { stage = stage, order = order, name = name, rule = rule }
    end

    -- Every check runs before the first change, so a refused set changes nothing.
    function registration.commit()
        local claimed = {}
        for _, item in ipairs(pending) do
            local seen = claimed[item.stage] or { orders = {}, names = {} }
            claimed[item.stage] = seen
            assert(seen.orders[item.order] == nil, 'action rule stage ' .. item.stage .. ' order ' ..
                item.order .. ' is taken by ' .. tostring(seen.orders[item.order]))
            assert(not seen.names[item.name], 'action rule ' .. item.name .. ' is listed twice in stage ' .. item.stage)
            seen.orders[item.order] = item.name
            seen.names[item.name] = true

            for _, entry in ipairs(rules.stages[item.stage]) do
                if entry.source ~= source then
                    assert(entry.order ~= item.order, 'action rule stage ' .. item.stage .. ' order ' ..
                        item.order .. ' is taken by ' .. entry.name)
                    assert(entry.name ~= item.name, 'action rule ' .. item.name .. ' is already registered by ' ..
                        tostring(entry.source))
                end
            end
        end

        for _, list in pairs(rules.stages) do
            for index = #list, 1, -1 do
                if list[index].source == source then
                    table.remove(list, index)
                end
            end
        end

        for _, item in ipairs(pending) do
            local list = rules.stages[item.stage]
            list[#list + 1] = { order = item.order, name = item.name, rule = item.rule, source = source }
        end

        for stage in pairs(claimed) do
            table.sort(rules.stages[stage], function(left, right) return left.order < right.order end)
        end

        rules.sources[source] = true
        pending = {}
    end

    return registration
end

-- A reload of the adapter or of this file re-runs every module that registered
-- rules, because reloadglobal reaches only files directly under globals/. The
-- caller's own module must already be loaded, so the first load of a server or
-- a sandbox never runs it. A failed owner keeps its previous set and stops the
-- reload with its error.
function rules.reloadOwners(caller)
    if type(package) ~= 'table' or type(package.loaded) ~= 'table' or type(require) ~= 'function' or
        type(pcall) ~= 'function' then
        return
    end

    if package.loaded[caller] == nil or rules.reloadingOwners then
        return
    end

    local names = {}
    for source in pairs(rules.sources) do
        if package.loaded[source] ~= nil then
            names[#names + 1] = source
        end
    end

    table.sort(names)
    rules.reloadingOwners = true
    for _, source in ipairs(names) do
        local previous = package.loaded[source]
        package.loaded[source] = nil
        local loaded, err = pcall(require, source)
        if package.loaded[source] == nil then
            package.loaded[source] = previous
        end

        if not loaded then
            rules.reloadingOwners = false
            assert(false, err)
        end
    end

    rules.reloadingOwners = false
end

function rules.num(value, fallback)
    local asNumber = tonumber(value)
    if asNumber == nil then
        return fallback
    end

    return asNumber
end

function rules.isMobActor(actor)
    return rules.num(actor.actorId, 0) >= npcActorIdFloor
end

function rules.heldStatus(actor, statusId)
    local effects = actor.statusEffects
    if statusId == nil or effects == nil or effects.getStatusEffect == nil then
        return nil
    end

    return effects.getStatusEffect(statusId)
end

function rules.isPhysicalCommand(command)
    local actionType = rules.num(command.actionType, 0)
    return rules.num(command.commandType, 0) ~= bahamut.commandType.SPELL and
        actionType ~= bahamut.actionType.MAGIC and actionType ~= bahamut.actionType.HEAL
end

-- Ends a held status with the wear-off text.
function rules.expire(actor, effect, container)
    actor.statusEffects.removeStatusEffect(effect, container, bahamut.gameMessage.EFFECT_WORN_OFF)
end

rules.reloadOwners('globals/action_rules')

return rules
