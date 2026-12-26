# Equipment parameter projection

Evidence:

- client formulas (xivl-client-scripts:docs/equipment-parameter-formulas.md)
- capture correlation (xivl-captures:studies/equipment-property-correlation/derived/evidence-map.md)
- capture census (xivl-captures:studies/equipment-property-correlation/derived/evidence-map.md)
- client subsystem record (xivl-client-structs:manifests/equipment_subsystem.json)
- equipment column roles (xivl-client-data:docs/item-equipment-columns.md)
- parameter names (xivl-captures:studies/gamerescape-tables/derived/client-column-map.csv)
- Defense consumers (xivl-client-scripts:docs/general-parameter-18-consumers.md)
- quality arithmetic (xivl-client-scripts:docs/item-quality-spiritbond-materia-totals.md)
- degrade factor (xivl-client-scripts:docs/equipment-degrade-rate-contract.md)
- equip gates (xivl-client-scripts:docs/item-equip-tribe-level-gates.md)
- tool columns (xivl-client-scripts:docs/weapon-and-armor-stat-accessors.md)
- parameter slots (xivl-client-scripts:docs/general-parameter-index-map.md)
- tool captures (xivl-captures:studies/property-stream-hash-catalog/derived/property-records.csv, records 61-63 and 8170-8172)
- materia magnitudes (xivl-captures:studies/gamerescape-tables/derived/materia-decoded.csv)

Bahamut exposes the supported retail client display arithmetic through
`bahamut.equipmentParameters`. Its display helpers preserve recovered client
arithmetic. Its separate `calculateWornBonuses` policy applies a bounded
additive subset to player stats. The server applies the client's quality and
degrade display arithmetic to equipped items. This server policy is not a
recovered retail server formula.

## Server application

The production catalog loads item level, dedicated armor Defense, the quality
pair at equipment columns 77/78 (`param_bonus_type/value4`) and the six worn
append pairs at columns 79-90 (`param_bonus_type/value5..10`). The condition
pair at columns 71/72 and its stat at columns 73/74
(`param_bonus_type/value1..2`) follow the [set and Sanction
rules](#combat-stats-and-conditional-bonuses). Special pairs at columns 75/76
do not contribute. Supported client parameter IDs live in
[`bahamut.equipmentParameter`](../../scripts/enum/equipment.lua).

Only owned, identity-matched active equipment contributes, once per item
instance. An item contributes when its condition is above zero and within the
catalog maximum and its unknown modifier fields are zero. An item with a
nonzero main skill other than the current class, or one the character's tribe
cannot wear, contributes nothing. Items above the current class level keep
their degraded Defense and add no bonus or materia rows.

A quality of 2 or more is high quality. Such an item adds its columns 77/78
pair, and the values below become `max(value + 1, ceil(value * factor))`.

| Value | Factor |
|---|---:|
| Armor and accessory Defense | 1.05 |
| Weapon damage power | 1.05 |
| Shield block rate and block strength | 1.03 |
| Primary tool crafting and gathering values | 1.03 |

The same values are then multiplied by the degrade factor and rounded up. With
a level factor from [the table below](#applied-arithmetic) and a compatibility
factor `c`, the degrade factor is `level + c - 1`, clamped to 0.1 through 1.
`c` is 1 for a compatibility cell of 100 and 0.6 for any other nonzero cell.
The degrade factor is 0 for a broken item, for an item the character's tribe or
compatibility cell refuses, and for an underlevelled item of level type 1. It
scales Defense, weapon damage power, bow ammunition damage and the shield
values. It does not scale bonus rows, materia rows or attack delay. A main hand
with a degrade factor of 0 deals no weapon damage.

The equipment sheet tribe code at column 70 also gates equipping. A character
whose tribe the code does not admit cannot equip the item.

Totals rebuild from current item instances after equipment, class, job, level,
allocation, and login changes, including starter reload. Attribute bonuses
enter the existing derived calculations first. Direct resource and rating
bonuses follow. Live changes preserve HP and MP fractions once against the
final maxima. Session hydration retains saved pools and clamps them against
the completed maxima. Resource calculations remain wide through direct
bonuses and the [status layers](actor-resources.md#hp-and-mp), then final
HP/MP maxima clamp to the source signed 16-bit upper bound of 32767.
The attribute curve, class profiles, HP and MP curves, and rounding contract
are documented in [Actor resources](actor-resources.md).
Defense is copied to battle state and `generalParameter[18]`. Accuracy and
Evasion use indices 15 and 16. Attack starts from the rounded
`ATTACK_BASE(level)` in [Actor resources](actor-resources.md#expected-stats),
then adds gear. Crit rating accumulates from gear alone. Attack magic potency
starts from `4.8 * level + INT / 4`, rounded half up before gear is added.
Combat retains the gear and consumable bonus separately, including its own
Brink of Death scaling. Healing magic potency and magic accuracy start from
`4.8 * level + MND / 4`, magic
evasion from `4.8 * level + PIE / 4`, each rounded half up before gear is
added. Enhancing magic potency starts from `4.8 * level + VIT / 4`, and
enfeebling magic potency from `4.8 * level + PIE / 4`, rounded half up.
Status layers apply to the projected ratings. Attack uses display index 17,
and attack, healing, enhancing, and enfeebling magic potencies use indices
23-26. Magic accuracy and magic evasion use indices 27 and 28. Crit rating
feeds battle state without a window display slot.
Unequip publishes explicit zero ratings where
appropriate. No derived snapshot is persisted or stored in actor modifiers.
Existing combat consumers receive these ratings, including Defense in the
current mitigation calculation. Its constants and formula remain
unchanged.

Lua owns the overridable contribution policy. C++ owns catalog access,
instance validation, runtime calculation, persistence boundaries, and wire
updates. Item growth, conditions other than the set and Sanction rules, and
other parameter families remain outside this subset.

## Crafting, gathering and resistance

The item in equipment slot 0 with equip point 39 adds its own
Craftsmanship, Magic Craftsmanship, Control, Gathering, Output and
Perception from the weapon sheet. Secondary tools add none of these weapon
values. The tool is subject to the same condition, class, tribe and
unknown-field gates as other gear. An absent value stays 0 at high quality.
The quality and degrade steps on these values are server policy built on
client display arithmetic.

Parameter ids 15010-15015 add to the six elemental resistances on top of
the tribe values, and 15030-15035 add to the six crafting and gathering
values. They apply to worn pairs, quality pairs and materia under the item
level gate. Adding these pairs is inferred. Captured tool values and a
captured Earth Resistance difference support it, but no retail formula is
recovered. Resistances take the Brink of Death layer after gear. The six
crafting and gathering values use `generalParameter[29]` to
`generalParameter[34]`, and food percentages use them as their base.

## Combat stats and conditional bonuses

These parameter ids add one for one to the existing rating, together with the
trait value. Adding the printed value this way is CALIBRATION.

| Id | Stat |
|---:|---|
| 15021 | Critical Hit Evasion |
| 15022 | Critical Hit Attack Power |
| 15023 | Critical Hit Resilience |
| 15026 | Enhancement Magic Potency |
| 15027 | Enfeebling Magic Potency |
| 15038 | Magic Critical Hit Potency |
| 15040 | Parry |
| 15041 | Block Rate |
| 15051 | Store TP |

Columns 71/72 name a condition and a piece threshold, and columns 73/74 name the
stat that condition grants. A piece counts and pays only when its own bonus
rows apply.

- Ids 16007, 16008 and 16009 are the Storm, Serpent and Flame gear sets. Pieces
  of one company count together, pieces with a threshold of 0 included
  (INFERRED). Every piece whose positive threshold is met grants its own stat.
  No company membership is required.
- Id 16010 is Sanction gear. It grants its stat while the character holds the
  Sanction status.

Granting these stats under these conditions is CALIBRATION. Gaining Sanction
raises maximum HP and MP without restoring either, and losing it clamps the
current values.

A conditional stat without a supported id grants nothing. These include Refresh
(15050), Regen (15049), Enmity (15052), Magic Critical Hit Rating (15036),
the second Evasion id (15037), Block (15042), the elemental
potencies (15043-15048) and the status resistances (15076-15083).

## Applied arithmetic

`calculateLevelAdjust(skillLevel, itemLevel)` returns 1 when the item level is
nil or does not exceed the skill level. Otherwise it caps
`itemLevel - skillLevel` at 7 and selects the exact factor from this table:

| Item level | Gap 1 | Gap 2 | Gap 3 | Gap 4 | Gap 5 | Gap 6 | Gap 7+ |
|---|---:|---:|---:|---:|---:|---:|---:|
| 31+ | 0.7 | 0.6 | 0.5 | 0.4 | 0.3 | 0.2 | 0.1 |
| 11-30 | 0.9 | 0.8 | 0.7 | 0.6 | 0.5 | 0.4 | 0.3 |
| 10 or lower | 0.9 | 0.85 | 0.8 | 0.75 | 0.7 | 0.6 | 0.5 |

For normal items, main quality zero normalizes to 1 and any other value is
preserved. The first sub-quality value controls its normalization: zero returns
`(1, 1, 1)`, otherwise all three values are preserved. Non-normal items return
`-1` or `(-1, -1, -1)` respectively.

The equipment combiner accepts eight ordered ID/value pairs corresponding to
sheet columns 75-90. It is empty outside catalog IDs 3,900,000 through
9,999,999. Within that range it:

1. emits the base pair at columns 75/76 when its ID is not -1.
2. appends the quality pair at columns 77/78 when normalized main quality is
   greater than 1, without filtering or coalescing it.
3. visits the six append pairs at columns 79-90 in order, skips ID -1, and adds
   a repeated ID to the first existing value for that ID.
4. leaves all values unrounded, unsorted, and unclamped.

Parameter lookup returns the first matching combined value or zero. An
input with fewer than eight pairs is unknown and returns no projection rather
than supplying defaults.

The pure display combiner accepts explicitly ordered pairs independently of
the server contribution policy.

## Evidence limits

The item grow/base/compatibility groups at columns 49-60 are not present in
Bahamut's item table, and neither the grow-selector domain nor grow lookup is
resolved. Bahamut therefore does not implement the grow ratio, its 1.0/0.7
weights, or the per-parameter compatibility adjustment.

The client dims the bonus rows of a degraded item and draws no scaled value for
them. No retail evidence settles how a server should weigh the bonus rows of
gear above the class level, so Bahamut leaves them out.

The four studied gear captures do not authorize a general actor-stat mapping:

- body item `0x007A88D7`: equipment slot 10 to item slot 140, only after the change.
- helm item `0x007A3F58`: equipment slot 8 to item slot 113, with
  `generalParameter[18]` changing from 141 to 161 and the old link missing.
- soul change: no item or link carrier, so no projection.
- weapon item `0x003D7E3D`: equipment slot 0 to item slot 79, only after the change.

The Defense consumer chain names `generalParameter[18]`, but does not establish
how the retail server constructed it. These gear captures do not recover a
general equipment scaling or player HP formula. Wrapped `0x0137` uses
`source_actor_id` to select the property subject on the synchronous zone route.
`destination_actor_id` is unused there.

The census counts 5,625 nearby `0x018F`-`0x0191` packets, but excludes them as
equipment-transition carriers. Their client manager path does not establish
modifier, batch, equipment, or server-emission semantics. Bahamut therefore
keeps the three opcodes neutral and emits no packets from that family for item
packages or gear changes.
