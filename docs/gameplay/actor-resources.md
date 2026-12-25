<!--
Provenance: The HP and MP curves were fitted against the 1.23b player readings in
xivl-captures:studies/battle-result-actor-join/derived/anchor-summary.csv
rows A35-A37 (GLA Lv27 750/405, class 2 PGL Lv50 2634/1914, MRD Lv26
758/249). The gear on the readings is unknown, so they do not establish naked
resource values. The applied curves land within 8 HP of the
MRD reading and miss the GLA and PGL readings. The tribe resistance table is
xivl-captures:studies/elemen-playguide/derived/race-base-stats.csv
-->

# Actor resources

Bahamut derives player attributes, HP and MP from the active class level, a
class profile, the persisted bonus-point allocation and equipment.
A job uses the profile of its base class. Crafting and gathering classes use a
profile of 1.0 for every multiplier.

The public helper `CalculatePlayerResourceGrowth` exposes the class
contribution to HP, MP, VIT and PIE. It excludes
tribe, allocation and equipment. `CalculatePlayerResourceMaximums` adds the
caller's total VIT and PIE once. Player recalculation passes the full VIT and
PIE totals, so the same values reach maxima and stat consumers.

## Attributes

Each of STR, VIT, DEX, INT, MND and PIE is

```
round(ATTR_CURVE(level) * profile.attribute + allocated) + gear
```

Tribe selects elemental resistances. The class curve supplies the full
attributes without a tribe offset. Rounding is
half up and happens before equipment. A one-millionth epsilon keeps exact
halves on the high side despite binary rounding. The allocation budget and per-attribute
cap come from `exp_level_growth` and are enforced when the allocation is stored.

Stored points only go up. A guild shop's undo choice calls
`player:resetBonusPointAllocation()`, which takes one Keeper's Hymn from the
normal package and clears the current class's points in one transaction. Other
classes keep theirs. Without a Hymn or spent points it does nothing and the menu
continues. The menu and its item check are in
`xivl-client-scripts:docs/npc-shop-transaction-contract.md#guild-shop-menu`, and
the current-class scope is the client dialogue in
`xivl-captures:studies/gamerescape-tables/derived/materia-notes.md#what-else-is-in-the-file`.
The item debit and the full reset are inferred.

ATTR_CURVE is piecewise linear over these anchors. It plateaus at level 50.

| Level | 1 | 8 | 9 | 20 | 30 | 40 | 50 |
|---|---|---|---|---|---|---|---|
| Value | 21 | 34 | 36 | 62 | 98 | 148 | 205 |

| Class | STR | VIT | DEX | INT | MND | PIE | HP | MP |
|---|---|---|---|---|---|---|---|---|
| Pugilist | 1.08 | 0.98 | 1.00 | 1.06 | 0.92 | 0.92 | 0.98 | 1.00 |
| Gladiator | 1.06 | 1.04 | 1.00 | 0.90 | 1.06 | 0.92 | 1.00 | 1.60 |
| Marauder | 1.08 | 1.08 | 0.98 | 0.90 | 0.90 | 0.90 | 1.03 | 1.00 |
| Archer | 1.00 | 0.95 | 1.08 | 0.92 | 0.95 | 1.08 | 0.92 | 1.20 |
| Lancer | 1.08 | 0.98 | 1.02 | 0.90 | 0.92 | 1.06 | 0.97 | 1.00 |
| Thaumaturge | 0.90 | 0.92 | 0.95 | 1.10 | 1.00 | 1.06 | 0.82 | 1.60 |
| Conjurer | 0.90 | 0.95 | 0.95 | 1.00 | 1.10 | 1.06 | 0.85 | 1.60 |

### Expected stats

`CalculateExpectedStats(class, level)` returns the stat line combat formulas
measure a character against, so one coefficient serves level 1 and level 50.
The attributes come from the class profile and the automatic bonus allocation.
Attack, Defense, Magic and weapon damage are level curves. Lua reads the line
as `bahamut.stats.expectedForLevel(classId, level)`.

The automatic allocation gives nothing below level 10. From level 10 the
budget is `5 + (level - 10)` and the per-attribute cap is
`3 + floor((level - 10) / 2)`. The class primary takes
`min(cap, ceil(budget / 2))` and the secondary takes `min(cap, remaining)`.
Leftover points go to VIT, STR, DEX, MND, PIE and INT in that order, each up
to the cap. The pairs are Pugilist STR and INT, Gladiator STR and MND,
Marauder STR and VIT, Archer PIE and DEX, Lancer STR and PIE, Thaumaturge INT
and PIE, and Conjurer MND and PIE. Other classes use STR and VIT with the
default profile, so class 0 reads as an expected mob line.

| Field | Value |
|---|---|
| strength to piety | `round(ATTR_CURVE(level) * profile + allocated)` |
| attack | `ATTACK_BASE(level) + 2/3 * strength` |
| gearDefense | linear from 30 at level 1 to 1000 at level 50 |
| defense | `gearDefense + 0.67 * vitality` |
| magic | `4.8 * level` |
| expectedWeaponDamage | `7 + l + 0.012 * l^2` with `l = max(level, 1) - 1` |

ATTACK_BASE is piecewise linear over level 1 to 50 anchors of 53, 74 at level
8, 77 at level 9, 115 at level 20, 170 at level 30, 250 at level 40 and 340.
The curves plateau at level 50.

## Stat traits

A passive stat trait adds the flat value of its `sql/battle_traits.sql` row,
which follows the client trait description, while its base class is active at
the trait's level. The class and level decide this. A stored command id of
another class's trait adds nothing.

- Accuracy, evasion, attack, defense, magic potencies and magic accuracy join
  the equipment totals, so status, party and Brink of Death percentages act on
  them as they do on gear.
- Critical accuracy, evasion, attack power and resilience count on physical
  commands only.
- The magic critical potency trait counts on Magic commands.
- Parry and block rate join the defender's ratings. Store TP joins auto-attack
  TP gain.

Auto-refresh (27330, 27370) is learned but restores nothing, because its amount
is not established.

## HP and MP

```
HP = floor(HP_CURVE(level) * profile.hp) + VIT
MP = floor(MP_CURVE(level) * profile.mp) + PIE
```

VIT and PIE are the final attribute totals above, including gear. The floor
carries the same epsilon as attribute rounding. Both curves are piecewise
linear over these anchors and plateau at level 50.

| Level | 1 | 10 | 20 | 26 | 30 | 31 | 40 | 50 |
|---|---|---|---|---|---|---|---|---|
| HP curve | 100 | 250 | 470 | 656 | | 906 | 1400 | 2100 |
| MP curve | 30 | 70 | 130 | 172 | 230 | | 700 | 1650 |

The HP curve has no anchor at level 30 and the MP curve has none at level 31.
Each interpolates linearly between its neighbors.

Direct HP and MP equipment bonuses are applied after the curve and attribute
calculation. Status layers apply before native map scaling. The final
resource maxima use the signed 16-bit upper bound of 32767. Changes to class,
level, or gear preserve the existing current-pool fraction. Zero HP remains zero through a
recalculation, and the existing minimum HP, login, and KO policies continue to
own state transitions outside the maximum calculation.

`src/map/utils/charutils.cpp` projects these status layers from the same
curve-and-equipment base for each affected field:

| Status | Layer |
|---|---|
| Fists of Fire | Add 20 percent of base Attack, or 25 percent at tier 2 |
| Fists of Earth | Add 20 percent of base Defense, or 25 percent at tier 2 |
| Weakness | Subtract 25 percent of base maximum HP and MP |
| Brink of Death | Subtract 50 percent of base maximum HP and MP, Attack, Defense, attack/healing/enhancing/enfeebling magic potencies, and all six elemental resistances |
| HP Boost | Add 25 percent of base maximum HP |
| Comradery | Add 5 percent of base maximum HP and MP and of magic accuracy, and 10 percent of physical accuracy |
| Strength in Numbers | Add 10 percent of base maximum HP and MP and of magic accuracy, and 12 percent of physical accuracy |

Each layer rounds its own delta down before addition or subtraction. Bonuses
and penalties share the base rather than multiplying each other. HP Boost
and Weakness therefore cancel on maximum HP. Fists of Fire at tier 1 and
Brink leave `base + floor(base * 0.20) - floor(base * 0.50)` Attack.
Attack magic's level and INT contribution, added by the spell formula,
also takes Brink's half penalty. Food and attribute medicine have separate
projections.

Gaining, losing, or expiring one of these stat statuses recalculates and
publishes the parameters. Current HP and MP keep their amounts, clamped to
the resulting maxima. A living player gaining HP Boost also receives the
increase in maximum HP as healing. Refreshing the held boost grants no
additional healing, and losing it only clamps HP to the reduced maximum.
Gaining or losing Comradery or Strength in Numbers never heals: current HP and
MP are clamped down to the new maxima and never raised. The two accuracy
layers add to the rating after gear, capped at 65535.

## Natural recovery

A living player in passive mode recovers HP and MP every 3 s. Each tick adds
`floor(max * pct)` from a ramp whose last step repeats: 1, 3 and 6 percent
while a mob in the zone holds enmity for the player, otherwise 1.5, 2.5, 4.5 and
7.5 percent. Active mode, engagement and KO recover nothing and restart the
ramp. Being hit or completing a command since the last tick forfeits the next
tick and restarts the ramp, in combat or not. Moving does the same in combat.
Out of combat, moving holds the ramp at its first step. The minimum HP lock suppresses HP recovery only. TP
decay keeps its own 3 s clock.

## Mob composition

Mob HP and MP come from level curves, shaped by race family and caster status,
unless a meaningful pool, placement or group value replaces them, in the order
documented in [mob population](mob-population.md#mob-hp-and-mp-curves). Mob VIT and PIE
follow the level curve alone, so a Lv30 mob reads 108 VIT whatever its class.
Neither the player class contribution from `CalculatePlayerResourceGrowth` nor
raw VIT/PIE enters them or mob HP or MP.

Placeholder primary values use the level/profile fallbacks. Map resource
multipliers apply to the curve or override value, and final resources clamp to
32767. The mob's current HP/MP initialize to these maxima. Combat ratings
retain their existing model.
