-----------------------------------
-- Mob Modifiers
-- GENERATED from data/enums/mob_modifier.yaml; names pinned in data/enums/mob_modifier.yaml. Do not edit.
-----------------------------------

bahamut = bahamut or {}

---@enum bahamut.mobModifier
bahamut.mobModifier =
{
    NONE               = 0,
    SPAWN_LEASH        = 1, -- how far can i move before i deaggro target
    SIGHT_RANGE        = 2, -- how close does target need to be for me to detect by sight
    SOUND_RANGE        = 3, -- how close does target need to be for me to detect by sound
    BUFF_CHANCE        = 4,
    HEAL_CHANCE        = 5,
    SKILL_USE_CHANCE   = 6,
    LINK_RADIUS        = 7,
    MAGIC_DELAY        = 8,
    SPECIAL_DELAY      = 9,
    EXP_BONUS          = 10,
    IGNORE_SPAWN_LEASH = 11, -- pursue target forever
    DRAW_IN            = 12, -- do i suck people in around me
    HP_SCALE           = 13,
    ASSIST             = 14, -- gotta call the bois
    NO_MOVE            = 15, -- cant move
    SHARE_TARGET       = 16, -- use this actor's id as target id
    ATTACK_SCRIPT      = 17, -- call my script's onAttack whenever i attack
    DEFEND_SCRIPT      = 18, -- call my script's onDamageTaken whenever i take damage
    SPELL_SCRIPT       = 19, -- call my script's onSpellCast whenever i finish casting
    WEAPONSKILL_SCRIPT = 20, -- call my script's onWeaponSkill whenever i finish using a weaponskill
    ABILITY_SCRIPT     = 21, -- call my script's onAbility whenever i finish using an ability
    CALL_FOR_HELP      = 22, -- actor with this id outside of target's party with this can attack me
    FREE_FOR_ALL       = 23, -- any actor can attack me
    ROAMS              = 24,
    ROAM_DELAY         = 25, -- What is the delay between roam ticks
    NO_EXP             = 26, -- Suppress native kill EXP when nonzero
    NO_AUTO_ATTACK     = 27, -- Hold an engaged mob's auto-attack when nonzero
    NO_LINK            = 28, -- Never call for help or answer a call when nonzero
    DEATH_DELAY        = 29, -- Milliseconds the death state waits after the killing blow (0 rides the blow)
    KEEP_CORPSE        = 30, -- Keep the corpse until a script despawns it, instead of the corpse timer, when nonzero
    DEATH_STATE        = 31, -- 0x0134 main state a delayed death sends (0 = normal dead)
    NO_CAST            = 32, -- Hold a caster's spells when nonzero; it still chases and holds its ring
    STANDBACK_RANGE    = 33, -- Caster stand-off ring in yalms (0 = default)
    DEATH_FADE         = 34, -- 0x00DA animation played on the corpse with the death state (0 = none)
    CORPSE_MS          = 35, -- Milliseconds from the death state to the corpse's removal (0 = default)
    DEATH_FADE_DELAY   = 36, -- Milliseconds from the death state to the DEATH_FADE animation (0 = with it)
    RETAIL_KO          = 37, -- Nonzero sends retail's KO and corpse removal packet for packet (docs/gameplay/mob-population.md, Retail KO); DEATH_DELAY is ignored
    DEATH_STATUS_LOSS  = 38, -- Status id a RETAIL_KO kill shows as lost on the corpse (0 = none)
    DEATH_TEXT         = 39, -- worldMaster text a RETAIL_KO kill sends from the corpse (0 = none)
    ALLY_ASSIST        = 40, -- Nonzero makes a player-side content NPC assist its instance's fighting players and strike only foes that hate them
}
