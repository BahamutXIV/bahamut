-----------------------------------
-- Placed Gigantoad attack and effect behavior.
-----------------------------------

---@type BahamutMobskillScript
local mobskillObject = {}

local function chance(params, base)
    return math.max(0.10, math.min(0.95, base + (params.sourceLevel - params.targetLevel) * 0.04))
end

local function applyStatus(caster, target, params, action, container, id, duration, base, magnitude)
    local status = {}
    for key, value in pairs(params) do
        status[key] = value
    end

    status.statusId = id
    status.statusDuration = duration
    status.statusChance = base == 1 and 1 or chance(params, base)
    status.statusMagnitude = magnitude or 0
    return action.tryStatus(caster, target, status, container, true)
end

function mobskillObject.onMobWeaponSkill(caster, target, params, action, container)
    if params.id == bahamut.action.RANINE_STARE or params.id == bahamut.action.SLIMY_SECRETION or params.id == bahamut.action.RANINE_GLARE then
        action.doActionNoDamage(caster, target, params, container)
        if not action.hasLanded() then
            return
        end

        if params.id == bahamut.action.SLIMY_SECRETION then
            applyStatus(caster, caster, params, action, container, bahamut.statusEffect.EVASION_UP, 30, 1, 25)
            return
        end

        -- Facing is computed by the native current-target/area owner. Only
        -- placed monsters perform the additional magic-accuracy escape.
        if not action.targetFacingGazeSource or action.gazeAvoided() then
            return
        end

        if params.id == bahamut.action.RANINE_STARE then
            target:setTP(0)
        else
            applyStatus(caster, target, params, action, container, bahamut.statusEffect.PACIFICATION, 30, 0.75)
        end

        return
    end

    action.amount = params.basePotency
    action.doAction(caster, target, params, container)
    if params.id == bahamut.action.LIVID_LAP and action.hasLanded() then
        applyStatus(caster, target, params, action, container, bahamut.statusEffect.SLOW, 30, 0.65)
        applyStatus(caster, target, params, action, container, bahamut.statusEffect.PARALYSIS, 20, 0.55)
    end

    -- Sticky Tongue's first landed native result owns the pending draw-in;
    -- Gut Press intentionally has no secondary effect.
end

function mobskillObject.onMobBattleCommand(source, target, command)
    if command.gigantoadBehavior ~= 1 then
        return
    end

    return bahamut.actions.run(mobskillObject, source, target, command)
end

return mobskillObject
