-----------------------------------
-- Gigantoad Behavior
-- The placed Upper La Noscea Gigantoads and their six commands. The skill
-- effects live in actions/mobskills/gigantoad.lua; the native evaluator reads
-- this declaration once at startup, so a change needs a map restart.
--
-- Every command rides the caster's pose as its area origin, faces the live
-- target (except the self buff), and reports its landed, no-damage and hit
-- fields to the result rows. Area radii are in yalms. Sticky Tongue's first
-- landed hit draws its target in unless the target resists knockback.
-----------------------------------

bahamut = bahamut or {}
bahamut.mobBehaviors = bahamut.mobBehaviors or {}
bahamut.mobBehaviors.behaviors = bahamut.mobBehaviors.behaviors or {}

local action = bahamut.action

local function command(id, fields)
    local row =
    {
        id = id,
        script = 'actions/mobskills/gigantoad',
        queuedOrigin = true,
        leaf = 'gigantoadBehavior',
        reportsOutcome = true,
        actionHitNumber = true,
        faceTarget = true,
    }
    for key, value in pairs(fields or {}) do
        row[key] = value
    end

    return row
end

bahamut.mobBehaviors.behaviors.gigantoad =
{
    cohort = { pool = 139008, class = 2103103, job = 2, skillList = 5027, zone = 135, levels = { 41, 44 } },
    drawInImmunity = bahamut.modifier.KNOCKBACK_IMMUNE,
    commands =
    {
        command(action.STICKY_TONGUE, { drawIn = true }),
        command(action.RANINE_STARE, { area = { shape = 'radialCone', radius = 10 } }),
        command(action.SLIMY_SECRETION, { target = 'self', faceTarget = false }),
        command(action.LIVID_LAP, { area = { shape = 'radialCone', radius = 12 } }),
        command(action.GUT_PRESS, { area = { shape = 'targetCircle', radius = 8 } }),
        command(action.RANINE_GLARE, { area = { shape = 'radialCone', radius = 12 } }),
    },
}
