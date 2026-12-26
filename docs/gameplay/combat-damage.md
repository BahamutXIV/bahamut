# Combat damage

This page covers what a battle command does to its target once it resolves:
hit rate, damage, healing, critical hits, defenses and damage reactions.
[Combat commands](combat-commands.md) owns how a command is queued, validated
and answered. [Status effects](status-effects.md) owns status rules.

## Auto-attack hit rate

Player and mob auto-attacks use the same physical hit-rate calculation.
The runtime supplies the attacker's physical Accuracy and the defender's
physical Evasion when it dispatches the Lua action. Missing values are an
integration error.

Before status layers, the player ratings are:

```
Attack = clamp(round(ATTACK_BASE(level)) + gear Attack, 0, 65535)
Accuracy = clamp(round(ATTACK_BASE(level)) + gear Accuracy, 0, 65535)
Evasion = clamp(round(ATTACK_BASE(level)) + gear Evasion, 0, 65535)
```

Attack's status layers follow [Actor resources](actor-resources.md#hp-and-mp).

The Lua formula (`scripts/combat/physical_hit_rate.lua`) converts those
ratings to a probability. Player swings start at 95 percent and mob swings at
87. Ratings count against expected values. Player accuracy and evasion
are measured against `ATTACK_BASE(level)`,
the piecewise curve in [Actor resources](actor-resources.md#expected-stats).
DEX counts once, through the 0.14 term below. Mobs use `18 + 4.2 * level`
accuracy and `14 + 4 * level` evasion, times the same low-level multiplier
(and truncated below Lv12), so an expected Lv1-11 mob rates against itself.

A player attacker also gains 0.14 per point of DEX above the expected DEX of
their class and level, and loses it below. Mob attackers carry no DEX term.
`bahamut.stats.expectedForLevel(classId, level)` supplies the expected DEX, and a
swing that does not pass the attacker's DEX or class id reads as expected.

```
dLVL = defender level - attacker level
level term = -1.5 * min(dLVL, 4) - 4.5 * max(dLVL - 4, 0)   (dLVL > 0)
           = -dLVL                                         (dLVL <= 0)
Hit rate = clamp(base + level term
                 + 0.25 * (Accuracy - expected attacker accuracy)
                 + 0.14 * (DEX - expected DEX)                  player attacker
                 - 0.25 * (Evasion - expected defender evasion)
                 + hit buffs + skill modifier - evasion buffs, 5, 99.9) / 100
```

Weaponskills use the same calculation with their accuracy modifier. An
auto-attack always consumes one hit roll. Damage variance and critical
rolls occur only after a hit. A miss produces zero damage and grants no
attacker TP.

The dependency directions are supported by the official
[1.20 attribute guidance](https://forum.square-enix.com/ffxiv/threads/26648-Stats-And-You%21?p=415358&viewfull=1):
DEX affects physical Accuracy and level affects physical Evasion.
The hit-rate bases, level term and rating factor were fitted to
`xivl-captures:studies/battle-result-actor-join/derived/anchor-summary.csv`
rows A01-A03.

## Auto-attack physical damage

Auto-attacks and player weaponskills derive raw damage from the weapon
(`scripts/combat/physical_damage.lua`):

```
auto   = 1.6 * W * (delay / 3)^0.55 * ratio * levelFactor
ws     = 12 * (W / delay) * (delay / 3)^0.72 * (potency / 100) * ratio * levelFactor
mob    = 1.6 * (7 + level) * combat_dmg_mult * (delay / 3)^0.55 * levelFactor
ratio  = clamp((0.8 * p + 0.68 * s + 0.38 * atk) /
               (0.8 * pExp + 0.68 * sExp + 0.38 * atkExp), 0.25, 2.5)
atk    = level base + equipment and status Attack + 2/3 * STR
levelFactor = max(0.3, 1 - 0.07 * dLVL)    defender above
levelFactor = min(1.5, 1 - 0.05 * dLVL)    otherwise
```

The stat ratio compares a player with an expected player of the same class and
level, so it reads 1 for an expected character at every level. `p` and `s` are
the class pair and `pExp`, `sExp` and `atkExp` are the expected values.
Pugilist swings with STR and INT, Gladiator with STR and MND, Marauder with
STR and VIT, Archer with PIE and DEX, Lancer with STR and PIE, and Thaumaturge
and Conjurer with MND and PIE. Other classes use STR and VIT. A job reads its
base class. A missing attribute reads as expected.

The weapon caps both stats at `p <= 318 + 6 * (DPS - 34.62)` and
`s <= 280 + 5 * (DPS - 34.62)` for weaponskills, and at 280 or the weaponskill
cap, whichever is lower, for auto-attacks. `DPS` is `W / delay`. The caps
apply to the expected values too. STR keeps adding Attack past its cap.
The weights and caps were fitted at level 50 and also apply at lower levels.

`W` is the main-hand `damage_power`, 7 when missing, and `delay` its interval
in seconds, 3 when missing. Mobs use their pool `combat_delay`, 4.2 seconds when
missing, and `combat_dmg_mult`. Their stat ratio is 1. A weaponskill's
`base_potency` is its ratio to the reference swing at 100 (see Weaponskill
potency).

Player auto-attacks emit the weapon's `frequency` base hits, at least one,
plus supplemental `HIT_COUNT` hits. Normal monsters use
`MOB_AUTO_ATTACK_MULT` and notorious monsters use `NM_AUTO_ATTACK_MULT`.
Both scale the resolved pool weapon damage.

Every physical hit then varies by a uniform factor from 0.92 to 1.08.
Heals use 0.97 to 1.03. Three more commands use the weapon
model through `action.formula`: Jump swings the auto-attack formula plus 1.2
reference weapons of flat damage, Light Shot swings the
auto-attack formula, and Shoulder Tackle uses the weaponskill formula
at potency 100. A mob weaponskill or a mob physical ability swings a
`(7 + level) * combat_dmg_mult` weapon at the mob delay through the weaponskill
formula, scaled by the row `base_potency` over 100, with the same level factor
as the mob auto-attack and a stat ratio of 1, without an ATTACK modifier term. The
scripted amount plus 0.36 per ATTACK modifier point remains only for commands
with no dispatched weapon, such as a player command whose weapon damage is
missing or a mob ability dispatched with neither a swing delay nor a
`combat_dmg_mult`.

Mob defenders cut damage by their DEF + 0.67 VIT against an expected mob of
their level, then subtract a gap term past a four-level lead:

```
expected = ((16 + 4 * level) + 0.67 * (12 + 3.2 * level)) * mobScale(level)
cut      = raw * 3 * expected / (DEF + 0.67 * VIT + 3 * expected)
gap      = 0.14 * (dLVL - 4) * (7 + l + 0.012 * l^2) * (DEF + 0.67 * VIT) / expected
Damage   = max(cut - gap, 0.2 * cut)          l = level - 1, gap past dLVL 4
```

`mobScale` is the low-level mob stat multiplier of `mobutils.cpp`
(`LevelScaledStatMultiplier`): 0.65 up to Lv5, easing back to 1 at Lv12. It
scales the DEF and the VIT terms, with the builder's truncation below Lv12, so an
expected Lv1-11 mob takes the same 25 percent cut as an expected mob from Lv12.

The model forms, the per-weaponskill ratios and the defender cut were
fitted to rows A09-A19 of
`xivl-captures:studies/battle-result-actor-join/derived/anchor-summary.csv`.

Against players, auto-attacks and Lua-bridged physical commands cut damage
the same way after the variance roll
(`bahamut.combat.physicalDamage.playerDefenderCut`). The cut is measured
against the expected Defense of a geared player of the defender's level:

```
effective = max(0, DEF) + 0.67 * VIT
expected  = expected gear DEF + 0.67 * expected VIT
Damage    = raw * 3 * expected / (effective + 3 * expected)
```

A player in the expected gear takes 25 percent less at every level. The attacker level
does not enter the player cut. The expected gear DEF rises linearly from 30 at
level 1 to 1000 at level 50. A player defender's class id is optional and
reads as the default profile.

The `DEF + 0.67 * VIT` shape is supported by contemporary FFXIV discussion of
the tested physical-damage formula, including the observed two DEF to three
VIT relationship. See the official forum's
[Paladin damage-reduction discussion](https://forum.square-enix.com/ffxiv/threads/47393-Tachi-s-Guide-to-Paladin-%28post-1.22b%29?p=718478&viewfull=1).

Equipment Defense uses the bounded live projection
(`docs/gameplay/equipment-parameter-projection.md`: worn `param_bonus`
subset, Defense to battle state and `generalParameter[18]`, Accuracy/Evasion
to `[15]`/`[16]`). VIT is populated at runtime. Unprojected bonus kinds and
unworn sources remain excluded.

Runtime VIT is populated. Broad equipment DEF aggregation is excluded. Mob
skills bridged through Lua share the calculation. Spells use their own path.

## Weaponskill potency

Fast Blade gains x1.2 potency from the front and Brutal Swing gains x1.2
from the flank. The positional multiplier applies only when the command's
position bonus matches the hit direction.

A player weaponskill's `base_potency` follows the TP scale unless the table
lists a capture fit. The scale prices a skill against the Fast Blade opener, 105
at 1000 TP:

```
base_potency = round(105 * tpMult * area * hotfix / hits)
tpMult       = 1.0 at 1000 TP, 1.1 at 1500, 1.35 at 2000, 1.8 at 3000
tpMult       = 0.8 + TP / 5000 under 1000 TP (0.85 at 250, 0.9 at 500, 0.95 at 750)
area         = 0.8 when the skill's `aoe_type` is not none, else 1
hotfix       = 1.1 for Aura Pulse, Dragon Kick, Goring Blade and Riot Blade, else 1
hits         = `num_hits`; the multiplier prices the whole action, so each hit
               of a multi-hit skill carries its share
```

The TP cost, area type and hit count come from the skill's catalog row. The
seven fitted skills sit outside the scale and were fitted
against rows A09-A19 of the anchor summary above. Ten more rows
carry a weight on top of the scale for the role their recast, proc or
combo gives them, and the table marks them weighted:

| Skill | Weight | Reason |
|---|---|---|
| Concussive Blow | 1.0 | 1500 TP combo filler; the combo hook carries the gain |
| Pounce | 1.0 | 1500 TP combo opener |
| Simian Thrash | 1.3 | 80 s recast, split across 9 hits |
| Haymaker | 0.97 | evade proc |
| Rage of Halone | 1.2 | 20 s recast, split across 5 hits |
| Dragon Kick | per hit | twofold: the 2000 TP value is split across 2 hits |
| Steel Cyclone | 1.0 | 1000 TP since 1.22a, area |
| Bloodletter | 1.3 | 80 s recast |
| Chaos Thrust | 1.2 | 80 s recast, split across 6 hits |
| Full Thrust | 0.9 | miss proc at high accuracy with a TP bonus |

| Skill | TP | Area | Hits | Hotfix | `base_potency` | Basis |
|---|---|---|---|---|---|---|
| Pummel | 1000 | no | 1 | no | 105 | TP scale |
| Concussive Blow | 1500 | no | 1 | no | 105 | Weighted TP scale |
| Simian Thrash | 2000 | no | 9 | no | 20 | Weighted TP scale |
| Aura Pulse | 1500 | yes | 1 | yes | 102 | TP scale |
| Pounce | 1500 | no | 1 | no | 105 | Weighted TP scale |
| Demolish | 1500 | no | 1 | no | 116 | TP scale |
| Howling Fist | 3000 | no | 1 | no | 189 | TP scale |
| Sucker Punch | 1000 | no | 1 | no | 105 | TP scale |
| Dragon Kick | 2000 | no | 2 | yes | 78 | Weighted TP scale |
| Haymaker | 250 | no | 1 | no | 102 | Weighted TP scale |
| Fast Blade | 1000 | no | 1 | no | 105 | Capture fit |
| Flat Blade | 1500 | no | 1 | no | 116 | TP scale |
| Savage Blade | 1000 | no | 1 | no | 105 | TP scale |
| Goring Blade | 3000 | no | 1 | yes | 208 | TP scale |
| Riot Blade | 2000 | no | 1 | yes | 156 | TP scale |
| Rage of Halone | 1500 | no | 5 | no | 28 | Weighted TP scale |
| Shield Bash | 250 | no | 1 | no | 91 | Capture fit |
| War Drum | 500 | yes | 1 | no | 76 | TP scale |
| Phalanx | 250 | no | 1 | no | 92 | Capture fit |
| Spirits Within | 3000 | no | 1 | no | 189 | TP scale |
| Heavy Swing | 1000 | no | 1 | no | 105 | TP scale |
| Skull Sunder | 1500 | no | 1 | no | 104 | Capture fit |
| Steel Cyclone | 1000 | yes | 1 | no | 84 | Weighted TP scale |
| Brutal Swing | 1500 | no | 1 | no | 91 | Capture fit |
| Maim | 1500 | no | 1 | no | 116 | TP scale |
| Godsbane | 3000 | no | 3 | no | 63 | TP scale |
| Path of the Storm | 1500 | no | 1 | no | 116 | TP scale |
| Whirlwind | 3000 | yes | 1 | no | 151 | TP scale |
| Fracture | 500 | no | 1 | no | 85 | Capture fit |
| Overpower | 250 | yes | 1 | no | 71 | TP scale |
| Heavy Shot | 1000 | no | 1 | no | 105 | TP scale |
| Leaden Arrow | 1500 | no | 1 | no | 116 | TP scale |
| Wide Volley | 2000 | yes | 1 | no | 113 | TP scale |
| Quick Nock | 1000 | yes | 1 | no | 84 | TP scale |
| Rain of Death | 3000 | yes | 1 | no | 151 | TP scale |
| Piercing Arrow | 1000 | no | 1 | no | 105 | TP scale |
| Gloom Arrow | 1000 | no | 1 | no | 105 | TP scale |
| Bloodletter | 1500 | no | 1 | no | 137 | Weighted TP scale |
| Shadowbind | 250 | no | 1 | no | 89 | TP scale |
| True Thrust | 1000 | no | 1 | no | 105 | TP scale |
| Leg Sweep | 1000 | yes | 1 | no | 84 | TP scale |
| Doom Spike | 3000 | yes | 1 | no | 151 | TP scale |
| Disembowel | 750 | no | 1 | no | 100 | TP scale |
| Heavy Thrust | 1500 | no | 1 | no | 116 | TP scale |
| Vorpal Thrust | 1500 | no | 1 | no | 130 | Capture fit |
| Impulse Drive | 1500 | no | 1 | no | 116 | TP scale |
| Chaos Thrust | 3000 | no | 6 | no | 38 | Weighted TP scale |
| Ring of Talons | 2000 | yes | 1 | no | 113 | TP scale |
| Feint | 250 | no | 1 | no | 89 | TP scale |
| Full Thrust | 250 | no | 1 | no | 95 | Weighted TP scale |

The 0.92 to 1.08 variance is 17.4 percent wide, so no whole potency holds Fast
Blade or Shield Bash inside its anchor band. Fast Blade lands 55-65 and misses
the retail band 56-65. Shield Bash lands 48-56 and misses the retail band 49-55.

Hook extras run on top of the base value. A positional bonus scales the potency
of Fast Blade, Pummel and Impulse Drive by 1.25 and Brutal Swing by 1.5. A combo
scales Savage Blade by 1.076, taking 105 to the 113 that fit the
retail Lv27 combo hits, and Concussive Blow, Howling Fist and Simian Thrash
by 1.5. A Quick Nock combo becomes five hits at 0.625 of the cone hit. Combos add
crit rating to Impulse Drive, Chaos Thrust, Godsbane, Ring of Talons and Steel
Cyclone, and a rear Vorpal Thrust does the same. Combo enmity multipliers are
2.75 for Skull Sunder, 5.5 for Flat Blade and 2.5 for Spirits Within. Chaos
Thrust adds 0.2 to the crit multiplier through `params.critDamageBonus`, and
War Drum adds 380 flat enmity. Spirits Within scales its potency by `(HP percent + 25) / 125`.

## Mob level difference

A higher-level mob deals more damage to players: `1 + 0.035` per
level capped at 1.5x, then an overpower rate of `0.16` per level past a
7-level gap capped at 10x. Notorious monsters use the steeper `0.075`
per level capped at 2.5x with the same overpower tail. Even or lower
attackers read exactly 1.0, so matched fights are untouched. These values
are fixed and have no settings knob. The multiplier applies to mob spells and
reactions. Mob auto-attacks and physical mob skills carry their level factor in
the damage model instead and take no further delta.

## Defender TP

Players gain defender TP after any positive, nonlethal HP loss:

```
TP gained = ceil(k(defender level) * actual HP lost)
```

`k` comes from anchors in `src/map/battle/tp_gain.h`: 0.827 at
level 26, 0.7762 at 27, 0.637 at 30 and 0.178 at 50, interpolated
log-linearly. Below level 26, `k` grows by a factor of e^0.065 per level.
Above level 50 the 30-50 slope continues.

Mobs gain `ceil(actual HP lost * 1600 / max HP)` instead, so a 1600 HP mob
hit for 160 gains 160 TP. A landed mob auto-attack adds a flat 300 TP
whatever its delay. A miss adds none.

Total TP is capped at 3000. Zero damage and lethal damage grant no defender
TP. Scripted HP floors use the HP actually removed, so prevented damage cannot
generate TP. Player swing gain is 100 TP per delay-second with Store TP at
0.1 percent per point, rounded half up, minimum 1. Base weapon hits divide
that gain into integer shares by hit position, whose sum is the full swing
gain. A missed base hit forfeits its share. Each landed supplemental kick
pays half the full swing gain, rounded half up, and every
landed hit gives the mob its own defender TP. A weaponskill pays its TP cost
once, whatever its hit count. The
`MOB/PLAYER_TP_GAIN_MULT` adjustments scale event gains after the cap.

The damage-sensitive direction and scale are supported by retained FFXIV 1.x
video observations, including 62 damage -> 29 TP and 1200 damage -> 240 TP,
plus two intervals in a
[level-50 faction-leve capture](https://youtu.be/D8b_uwQA4mE?t=551) whose
visible net HP losses were 184 -> 38 TP and 960 -> 197 TP while Regen was
active. Those samples show defender TP tracks actual HP loss, but do not
establish the constants. The FFXI model that derives defender TP
from attacker delay is not used because it does not match the observed damage
sensitivity.

## Critical hits

Auto-attacks use the retail critical model (`scripts/combat/critical_hit_rate.lua`).
The rate is 7.5 percent plus 0.16 per point of crit-rating advantage, plus
skill and raw bonuses, clamped to 1-30 percent. Each level the defender stands
above the attacker removes 0.3 points and each level below adds 0.74.
Status actions never crit. Crit damage
is 1.21, minus 0.015 per level the defender stands above the attacker or plus
0.03 per level below, plus 0.002 per point of crit power over resilience,
clamped to 1.15-1.75, then multiplied by any skill crit-damage
modifier and raised by any skill crit-damage bonus. A Lv30 mob crit on a
expected Lv27 Gladiator lands 73-86 and misses the retail band 85-94.
A notorious monster never crits a player of a lower level, because
retail Ifrit landed no crit in 70 swings. The rule needs the
dispatched `sourceIsNotorious` flag and covers autos, mob skills and spells,
and normal monsters crit as above. The dispatcher supplies both
ratings, both powers, and both levels. Per-command scripts forward
`skill.bonusCritRate` and `skill.critDamageModifier` once they are adapted to
the live dispatcher.

Player and mob auto-attacks flag a landed crit on their result row. A hit row
carries text 30301 and effect 0x08000608. A crit row carries text 30302 and
effect 0x0800060b. A parry row carries text 30308 and effect 0x08000E04, and a
block row text 30306 and effect 0x08001004. The parry and block rows match the
retail capture rows.

Physical hit, crit, block, parry and miss rows (texts 30301, 30302, 30306,
30308 and 30311) carry the hit direction in their text param: Front 1, Right
2, Rear 4, Left 8. Retail rows for these texts always carry one of those
values (`xivl-captures:studies/battle-result-backfit/derived/battle-result-rows.csv`,
column `text_param`), and the client log line reads that byte as the text
parameter (`xivl-decomp:docs/resource/battle-log-line-path.md`, BL-02). The
server derives the bit from attacker and target positions with its own
convention, since the captures hold no positions. Magic, heal, evade and
script-built rows keep their own param.

## Parry and block

Players defend mob auto-attacks (`scripts/combat/parry_block.lua`). Mobs never
parry or block. After a landed hit roll, a player with a shield (items
4100000-4109999) in the off hand or `CAN_BLOCK` (118) attempts a block and any
other player a parry, with one draw. Rear hits are never defended. A defended
hit skips the crit roll. The shield's item-sheet effect rate adds to
`BLOCK_RATE` and its effect magnitude to `BLOCK`, both after the
[quality and degrade arithmetic](equipment-parameter-projection.md#server-application).
Reading those columns as
the shield's block rate and block strength is our interpretation.

```
lead = attacker level - defender level
Block rate = clamp(20 - lead + 0.2 * BLOCK_RATE (40) + RAW_BLOCK_RATE (122), 0, 75)
Parry rate = clamp(13 - 0.5 * lead + 0.1 * PARRY (39) + RAW_PARRY_RATE (121)
                   + 0.07 * (DEX - expected DEX), 0, 30)
Block rate adds 0.1 * (DEX - expected DEX) to the block rate above
Block cut  = clamp(45 - 2 * lead + 0.2 * BLOCK (41)
                   + 0.1 * (VIT - expected VIT), 20, 75) percent
```

The expected DEX and VIT are the values of a player with the defender's class
and level from `bahamut.stats.expectedForLevel`, so an expected Lv1 and Lv50 player
defend alike. A command that does not carry the defender's DEX or VIT reads
as expected.

The hit direction comes from the mob's position around the player's facing
(front 1, right 2, rear 4, left 8). The native `DamagePlayer` path reads it
for every mob swing, skill and spell and for the Spikes, counter and
Vengeance return hit a mob deals to the player who struck it, and the Lua
dispatch reads it for player-targeted auto-attacks and the selected-job mob
commands. A rear hit skips the parry and block roll, and neither Spikes nor
counter retaliates against a rear or ranged hit. Stoneskin, Dread Spike and
Vengeance react to a hit from any side.

A parried hit keeps 50 percent of its damage and a blocked hit loses the block
cut. The row carries the Block or Parry resolution. The rates and cuts were
fitted to
`xivl-captures:studies/battle-result-actor-join/derived/anchor-summary.csv`
rows A04-A08.

## Retaliation

Spikes and counter retaliation follow the retail equipment model after
landed physical hits: spikes return flat damage plus potency, counters roll
their clamped percent chance and deal damage plus a quarter of attack, both
capped at 9999 per event. A retaliation hit ships as a row in the attacker's
own result that targets the holder, with text 30379 and effect 0x48000200, the
same row a Vengeance counter uses. No capture shows a spikes or counter row, so
they borrow that shape. Both player and
mob defenders retaliate from their own modifier stores on AutoAttack
and Skill hits. Spell hits and ranged or rear hits never trigger them. Return
damage suppresses recursion.

## Damage-taken reactions

Defensive statuses react through the `onDamageTaken` hook of their effect
leaf, dispatched by `MapRuntime::ApplyPlayerDamageTakenReactions` and
`MapRuntime::ApplyMobDamageTakenReactions` as [status script hooks](status-effects.md#damage-taken-hooks). Order:
Vengeance halve, Stoneskin absorb, Dread Spike absorb (physical only,
nullifies the row), Sentinel cut, damage-taken-down percent (additive, capped at 100), then
Sleep wake and Sanguine/Cover MP on the final amount, and last the Vengeance
counter, before the holder's damage is applied. A damage-over-time pulse runs only the Stoneskin hook and caps at
9999. Hit direction gates none of them. Mob defenders run the Vengeance, Stoneskin
and Sleep hooks only. A mob holding Dread Spike, Sanguine Rite or Cover gets no
reaction, and a mob's Vengeance counters a player or a mob attacker. Stoneskin
consumes its shield (modifier 129 + status magnitude) and clears at zero.
The Stoneskin spell sets that magnitude to
`floor(1.57 * Enhancing Magic Potency)`, with a further 1.25 multiplier
inside the floor for Enhanced Stoneskin (27364).
Spell result amounts include shield absorption and later reductions. Stored HP
loss is tracked separately, so overkill does not cap the displayed damage amount.
Sentinel cuts the hit by 30/50 percent by tier as its own factor before the
percentages, so it multiplies with Sanguine Rite III. Rampart grants
`2*level+5` Defense, Protect grants floor(magnitude / 4.5) Defense (Protect II adds
floor(6.67 * magnitude) to each elemental resistance, which no damage formula
reads),
Sanguine Rite III grants 25 damage-taken-down, each reversed on status loss. Vengeance halves the hit
before any absorb and counters for the halved amount plus one on physical
hits, or magic at tier 2, so an absorbed hit still counters. The counter
generates no enmity and no TP on the attacker. Against a mob auto-attack the
counter is a second row in the mob's own result, targeting the holder with
text 30379, effect 0x48000200 and param 1. Other paths send the
same row as a separate result from the attacker.
Dread Spike absorbs half (full at tier 2), heals, and consumes
itself. Sanguine restores 30 percent as MP and Cover restores 25 percent
at tier 2. Sleep breaks on any positive final damage. Dread Spike reacts
to physical hits only.

Aegis Boon guarantees an eligible shield block against a physical mob action,
prevents the full hit, and restores the prevented amount as HP, capped at 703.
Foresight consumes its existing parry bonus on the first parry. Featherfoot
applies its existing evasion modifier and restores 25 percent of the pre-hit
amount as MP on evasion, or 50 percent at the enhanced tier, rounded upward.
Both recovery amounts are capped by the holder's available pool space.

Outmaneuver II (223236) adds 30 block rate. Each block against a mob action
adds 200 TP to the holder and does not consume the status. At the enhanced tier
the block also restores MP equal to 10 percent of the hit, rounded upward.
The hit is the damage after the block and before any Stoneskin absorb, or the
amount Aegis Boon prevented. No recovery text is shown.

These reactions use the actual recipient after Cover and consume only the
status instance observed during completed dispatch. Failed or incomplete
dispatch, a replaced or expired status, and a dead, held or ended recipient
cannot spend the reaction or receive its recovery. A multi-hit physical skill
can trigger each one-shot reaction once. Normal command bookkeeping still
runs once for the complete skill. A recovery applies after the damage of its
own hit, or after the combined damage of an auto-attack swing. A holder that
an earlier hit defeats receives none.

Decoy (223108) and Enhanced Decoy (223238) act before the hit roll, on a
hostile mob action against the holder. Decoy forces a miss on a ranged or
magic action (Range commands, skills with `is_ranged`, Magic commands, and
action type 2); Enhanced Decoy adds melee (auto-attacks and non-ranged
action type 1 weaponskills and abilities). The dispatch carries
`targetForcedMiss`, so Lua leaves the hit unlanded, pushes a Miss row
(amount 0, text 30311) with no status rider, and every swing of a multi-swing
auto-attack misses. Other targets of the same area action resolve normally.
The dispatch also rewrites any result a script pushed for the victim, including from a
script that bypasses the shared helpers, to a zero Miss row and drops
status, HP, MP and TP changes aimed at it.
Each dispatched action removes only the Decoy instance it saw once (loss text 30331),
even when the action would have missed anyway. Player commands and friendly
actions are unaffected.

Cover (27146) puts Cover on the caster and Covered (223173) for 15 s on a party
member, with the caster as the effect source. Before dispatch, a non-ranged
physical mob action (auto-attack, or a weaponskill or ability of action type 1
without `is_ranged`) aimed at a Covered player lands on the Cover user
instead, when that user is in the same zone, Normal with HP above 0, a valid
hostile target, and within 8 yalms of the Covered member (centre to centre).
Lua rolls, Decoy, defenses, hit direction and `DamagePlayer` all use the Cover
user, so tier 2 Cover returns its 25 percent MP on redirected hits. The mob's
enmity stays on the original target and Covered is not spent by a redirect. An
area action maps its capped target list through the redirect and keeps one
entry per actor, so the Cover user takes one hit per action. Magic and ranged
actions are never redirected.

## Spell damage and healing

Offensive magic rolls resist tiers from
`90 + 0.1 * accuracyDelta + 2 * levelDelta` (clamped to 5-95), in quarter
steps through full resist. Magic accuracy and evasion are measured against the
expected `4.8 * level + MND / 4` (or PIE / 4) line of the naked class. A
mob uses `18 + 4.2 * level` and `14 + 4 * level`. An expected Lv50 caster
against an expected Lv50 mob resists 10 percent of casts, and against an expected
Lv58 mob 26 percent. Friendly heals always land.

Spell damage scales the client magnitude per 1000 (Thunder 1050, Fire 950)
by a level spell unit, 2.8 times an expected weapon damage. A player
caster's stat ratio divides attack magic (the level base of 4.8 per level, a
quarter of INT, gear attack magic potency and elemental skill modifier 166)
by the level base and a quarter of the INT of the caster's own class line
from `bahamut.stats.expectedForLevel` (the Thaumaturge's when the class is unknown).
A command's client stat pairs (`params.statWeights`, such as Stone INT and
MND x0.25 or Fire INT x0.5) weight the caster's INT, MND and PIE against the
same class line, and the ratio is half the attack magic term plus half that
stat term. A spell without its own pairs takes INT x0.5.
Dragonfire Dive uses its PIE x1.5 term alone. The ratio is clamped to
0.25-2.5, so an expected naked caster of any class reads 1. A mob caster sits
at ratio 1. Targets below the caster take
1.25x at 5 levels, 2.2x at 10, 4.1x at 15 and 6.7x from 49. Each level above
removes 2.5 percent, floored at 0.3x. Defender magic resistance modifier 72
multiplies spell damage by `max(0, 1 - resistance / 100)`.
Monster race affinities then multiply attack spells by
`max(0, 1 + affinity / 100)`, rounded down. The six signed `mob_races`
columns select Fire, Ice, Wind, Earth, Lightning or Water through the spell's
`actionProperty` IDs 5 through 10. Unknown races, other elements
and player defenders are neutral. Fists stances also apply the matching
affinity to player auto-attacks against mobs.
Stone also scales its magnitude by 1.1.
Flare (27318) scales its magnitude by
`1 - 0.5 * min(1, distance / aoe_range)`, a CALIBRATION. `distance` is measured
horizontally from the area center to the target's body surface when the cast
resolves, so a body covering the center takes full damage and the edge of the
area takes half. The damage-over-time magnitude does not scale.
The bands come from geared Lv50 casters whose gear is unknown, so
the specs use assumed gear above the naked INT 249. A Lv50 THM with INT 300
and 130 gear potency (blended ratio 1.339) lands Fire at 287-317 against the
observed 284-314 band. A Lv50 BLM
with INT 270 and 85 gear potency (ratio 1.191) has a neutral Thunder estimate
of 226-250 on a Lv58 target and misses the retail band 221-248. Thundara uses
magnitude 500 times a 1.6 scale and deals 172-190 per target. Thundaga keeps
magnitude 2150 and deals 462-511. Thundara misses the retail band 188-197 and
Thundaga misses the retail band 539-553:
the fixed caster ratio 1.191 leaves both low, and the single INT weight cancels
from each stat ratio. Ifrit's 0.9 lightning affinity lowers these neutral
damage estimates further.
The 0.95-1.05 variance is also wider than either observed band.
At expected INT the blend halves the gear lift: INT 249 with 102
gear potency deals Fire 250-277.

Combo Thundara multiplies its magnitude by 3.5, suppresses its status rider
and halves its recast. Burst uses magnitude 2200. Its combo multiplies that
by `2 - current HP / maximum HP`, giving 3300 at half HP.

Cure-family heals use projected healing magic potency plus the live
`HEALING_MAGIC_POTENCY` modifier (24). They add 1.15 per point plus 0.25 per
point of MND for a Conjurer main class, or 1.10 per point and no MND term
otherwise, plus 0.1 per point of caster VIT. The sum scales by the client
magnitude per 1000 (Cure 1000, Cura 2000, Curaga 3400, Holy Succor 1500),
and heals on another target take the 0.97-1.03 heal variance. A level-50
healer with potency 484, MND 303 and no VIT has a Cure amount of 632.35
before variance and heals 613-651 before criticals.
A naked Lv27 Gladiator casting Cure cross-class heals about
179 from the level base of the healing magic potency. Curaga spends one pool
on the whole party, lowest HP fraction first: each member takes at
most half of the pool and at most the HP it is missing, and the members are
raised toward one common HP fraction, so a nearly full member's unspent share
flows to the others. The dispatch carries every member's pre-cast HP and max
HP for this. The pool takes one heal variance roll for the whole cast.
Each member takes its share exactly, with no further heal variance,
so a member left out of the pool heals 0, and `HEALING_RECEIVED` never
lifts a share past the member cap. The Curaga
magnitude is 3400 rather than the client's 4000, which the observed band
rejects. At potency 484, MND 303 and VIT 20, its pool is 2156.79 before
variance and each of two equally hurt members receives 1046-1110 before
criticals, matching the observed 1046-1110. Heal critical rate is
`clamp(7.5 + 0.16 * magic crit rating + raw crit rate, 1, 30)` percent.
Critical heal size is `clamp(1.21 + 0.002 * magic crit potency, 1.15, 1.75)`.
The magic crit potency is the character's own value from gear and traits plus
any modifier (INFERRED). Target level and defenses do not enter either curve. Cure, Cura
and Holy Succor roll per heal. Curaga derives separate variance and critical
rolls from the cast's source actor, command ID and queue time, so each dispatch
shares the same varied pool and critical result flag. Cleric Stance scales
fully derived attack magic potency by 1.2 and dispatched healing magic potency
by 0.8, including projected
gear, at the action formula boundary. It then multiplies
final attack-spell damage by 1.2 and final healing by 0.8.
Curaga applies both critical size and the stance multiplier to its pool
before distributing shares. Healing scales with
`CURE_POTENCY` 169 and `HEALING_RECEIVED` 170 as percentages. The generator
`tools/codegen/build_spell_magnitudes.py` writes magnitudes into
`base_potency` for spell rows with a Lua route. Unrouted rows keep their
native potency. Physical damage uses weapon DPS to cap its stat contribution.
Defense and VIT reduce damage against the defender's expected level line.
Mob defenders also apply a level-gap subtraction beyond a four-level
advantage, bounded at 20 percent of the damage before that subtraction.

## Output multipliers

Combat tuning multipliers scale the implemented output. A value of 1.0
leaves that output unchanged, and negative values read as 1.0. This default
does not establish a retail formula. `WHM_MAGIC_DAMAGE_MULT` and
`BLM_MAGIC_DAMAGE_MULT` scale White and Black Mage offensive magic by the
equipped soul crystal. `WHM_HEALING_MULT` scales White Mage healing.
`MOB_MAGIC_DAMAGE_MULT`, `NM_MAGIC_DAMAGE_MULT`, `MOB_HEALING_MULT`, and
`NM_HEALING_MULT` scale mob spells by notoriety.

## Ranged weapon damage

Decoded client item tables expose two fields relevant to ranged damage. The
tables establish item data, not the server damage formula.

Evidence tier: decoded client data. Source record:
`xivl-captures:studies/gamerescape-tables/derived/client-column-map-notes.md`, columns
`weapon.135` and `weapon.141`.

### Item fields

`weapon.135` stores damage for each item on bows and arrows. Bronze, Iron, and
Cobalt arrows carry values 7, 15, and 56. Ammunition is therefore a separate
item with its own damage value.

On bows, `weapon.141` follows the best arrow damage available at the bow's
level. Alesone's Songbow and the Cobalt Arrow both carry 56 in their respective
fields.

### Runtime boundary

The equipped arrow's `weapon.135` changes with the ammunition. A bow's fixed
`weapon.141` cannot represent the equipped arrow's damage in every case.

Client data does not establish how bow and arrow damage combine, how FSTR and
pDIF apply, or how `weapon.141` is used. A retail capture is required to claim
those behaviors under the [evidence standard](../evidence.md).

What the runtime does with the arrow is described under
[player auto-attack admission](combat-commands.md#player-auto-attack-admission).
That behavior is the server's own and does not settle these questions.
