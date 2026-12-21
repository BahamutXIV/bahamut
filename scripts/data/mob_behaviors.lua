-----------------------------------
-- Mob Behaviors
-- Which mob cohorts run a class command set, and the conditions each command
-- runs under. The native evaluator reads this once at startup; a change needs
-- a map restart. Which commands a mob may pick stays in
-- sql/mob_skill_lists.sql and sql/mob_spell_lists.sql, and each id here must
-- appear in the list its cohort names.
--
-- cohort: exact pool, class, job, skill list, zone and level range. Notorious
--   and content-owned mobs never match. Optional spellList and caster narrow
--   the cohort further.
-- selection: how often the ordinary command check runs (checkMs), the TP it
--   needs (minTp) and the draw it must pass (chance); a behavior may override the
--   ordinary one.
-- commands: the commands only this cohort may run, with their behavior.
-- statusResistance: statuses whose chance reads the target's resistance
--   modifier (and optionally the caster's infliction modifier).
-- preventedBy: 'commandType' lets a live control flag for the command's type
--   stop every behavior command; 'ability' lets the ability flag stop behavior abilities.
-----------------------------------

bahamut = bahamut or {}

local action = bahamut.action
local modifier = bahamut.modifier

local blindResistance =
{
    status = bahamut.statusEffect.BLIND,
    resistance = modifier.BLIND_RESISTANCE,
    infliction = modifier.CHANCE_TO_INFLICT_BLIND,
}

local stunResistance =
{
    status = bahamut.statusEffect.STUN,
    resistance = modifier.STUN_RESISTANCE,
}

local heavyResistance =
{
    status = bahamut.statusEffect.HEAVY,
    resistance = modifier.HEAVY_RESISTANCE,
}

bahamut.mobBehaviors =
{
    ordinarySelection =
    {
        checkMs = 1000,
        minTp = 1000,
        chance = 0.35,
    },

    -- Further behaviors register from scripts/globals/mobs/.
    behaviors =
    {
        -- Amalj'aa Scout, Western Thanalan.
        pugilist =
        {
            cohort = { pool = 101043, class = 2162022, job = 2, skillList = 86, zone = 172, levels = { 27, 29 } },
            hitDirection = true,
            statusResistance = { blindResistance, stunResistance },
            commands =
            {
                { id = action.PUMMEL },
                { id = action.CONCUSSIVE_BLOW },
                { id = action.POUNCE },
                { id = action.HAYMAKER },
            },
        },

        -- Fallen Pikeman, Northern Thanalan.
        lancer =
        {
            cohort = { pool = 101310, class = 2101805, job = 8, skillList = 88, zone = 173, levels = { 39, 41 } },
            hitDirection = true,
            statusResistance = { blindResistance, stunResistance },
            commands =
            {
                { id = action.TRUE_THRUST },
                { id = action.HEAVY_THRUST },
                { id = action.IMPULSE_DRIVE },
                { id = action.FEINT },
            },
        },

        -- Black Crow Cleaver, Western La Noscea.
        marauder =
        {
            cohort = { pool = 101066, class = 2180217, job = 4, skillList = 90, zone = 129, levels = { 43, 46 } },
            hitDirection = true,
            statusResistance = { heavyResistance },
            commands =
            {
                { id = action.HEAVY_SWING },
                { id = action.SKULL_SUNDER },
                { id = action.BRUTAL_SWING },
                { id = action.MAIM },
                { id = action.PATH_OF_THE_STORM },
                { id = action.FRACTURE },
                { id = action.OVERPOWER,        area = { shape = 'catalogCone' } },
            },
        },

        -- Black Crow Swashbuckler, Western La Noscea.
        gladiator =
        {
            cohort = { pool = 101067, class = 2180214, job = 3, skillList = 91, zone = 129, levels = { 40, 42 } },
            hitDirection = true,
            exposesStatuses = true,
            preventedBy = 'commandType',
            statusResistance = { blindResistance, stunResistance },
            commands =
            {
                { id = action.FLASH,       leaf = 'gladiatorStatus', reportsOutcome = true },
                { id = action.FAST_BLADE },
                { id = action.FLAT_BLADE },
                { id = action.SAVAGE_BLADE },
                { id = action.RIOT_BLADE },
                { id = action.SHIELD_BASH },
                { id = action.PHALANX },
            },
        },

        -- Amalj'aa Ranger, Western Thanalan. Each landed Light Shot raises the
        -- Raging Strike tier.
        archer =
        {
            cohort = { pool = 101044, class = 2162004, job = 7, skillList = 87, zone = 172, levels = { 27, 29 } },
            exposesStatuses = true,
            tierStatus =
            {
                command = action.LIGHT_SHOT,
                script = 'actions/abilities/light_shot',
                status = bahamut.statusEffect.RAGING_STRIKE2,
                effectScript = 'effects/raging_strike2',
                maxTier = 3,
            },
            commands =
            {
                { id = action.RAGING_STRIKE,  faceTarget = true },
                { id = action.HEAVY_SHOT,     faceTarget = true },
                { id = action.PIERCING_ARROW, faceTarget = true },
                { id = action.LIGHT_SHOT,     faceTarget = true },
            },
        },

        -- Zaharak Illuminator, Southern Thanalan. Casts Fire and Thunder from
        -- its spell list on its own clock beside the ordinary command check.
        thaumaturge =
        {
            cohort = { pool = 139804, class = 2162056, job = 22, skillList = 89, spellList = 2, caster = true, zone = 174, levels = { 55, 55 } },
            preventedBy = 'ability',
            casting =
            {
                intervalMs = 8000,
                chance = 0.40,
                abilityDelayMs = 8000,
                rangeBoost = { status = bahamut.statusEffect.RESONANCE2, scale = 1.25 },
            },
            spells = { action.FIRE, action.THUNDER },
            commands =
            {
                { id = action.DARK_SEAL, recastReduction = { trait = bahamut.trait.SWIFT_DARK_SEAL, ms = 30000 } },
                { id = action.RESONANCE },
            },
        },

        -- Emerald Bee Swarm, North Shroud. Its list entries are ordinary
        -- commands; the cohort only turns on the ordinary command check.
        bee =
        {
            cohort = { pool = 101119, class = 2105313, job = 2, skillList = 93, zone = 152, levels = { 47, 49 } },
            commands = {},
        },
    },

    -- Path companion presets carry their weapon in actor_class_graphic.main_hand.
    -- The weapon family (graphic >> 20) names the class: every item of one
    -- family carries the same item.main_skill. Ally action lists are the
    -- mob_skill_lists and mob_spell_lists rows keyed listBase + class id.
    companions =
    {
        listBase = 7000,
        presets =
        {
            { weaponFamily = 56,  class = 2 },
            { weaponFamily = 76,  class = 3 },
            { weaponFamily = 201, class = 7 },
            { weaponFamily = 161, class = 8 },
            { weaponFamily = 281, class = 22, caster = true },
            { weaponFamily = 316, class = 23, caster = true },
        },
    },
}
