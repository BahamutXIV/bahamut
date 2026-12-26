# Status effects

This page covers the rules that apply across statuses: script hooks,
reapplication, periodic effects, control status resistance and landing chance.
What an individual status does in a fight is in
[combat damage](combat-damage.md#damage-taken-reactions) and
[ability scripts](combat-commands.md#ability-scripts).

## Status script hooks

A status whose row in `data/status_effects.yaml` declares `script: modifier`
dispatches its `scripts/effects` `onGain` and `onLose` leaves for the holders
its `holders` key lists (`player` by default, `mob` where listed). A mob-only row
never dispatches for a player. `script: leaf` only names the script for the
native tick and expiry hooks. The generator emits both into the build-only `kStatusScripts` table that
`lua/lua_status_effect.cpp` reads, and it checks that each declared leaf
exists. [Damage-taken hooks](#damage-taken-hooks) register separately and
never enter that table. `onGain` runs after the status is added. `onLose` runs before removal,
expiry, or replacement by a refresh, so each modifier write is reversed once.
Every removal path takes the same hook: expiry, a zone change for a status
flagged lost on zoning, a cleansing medicine, and replacement by another
status.

A removal shows one loss line per client: the status's own wear-off text from
its `loss_text` column. A spell or ability that removes a status from a player
other than the caster, such as Esuna, adds no generic row of its own. A mob
target has no wear-off line, so the script's message row (for example 30331 or
the dispel text) stays for it.

The gathering statuses 230100 through 230113 stay server state: no status slot, gain row or loss row reaches the client, because the client status table has rows 230001 through 230018 and none above in that band (`xivl-client-data:derived/status_names.csv`).

The `flags` word of a status row in `data/status_effects.yaml` decides what a
player loses: `LOSE_ON_DEATH` on a KO, `LOSE_ON_ZONING` on a loading zone
change, `LOSE_ON_CLASS_CHANGE` on a class or job change and `LOSE_ON_LOGOUT`
on a logout or disconnect: the status is gone at the next login. A zone or
map-server transfer is not a logout, though a status that also carries
`LOSE_ON_ZONING` is still lost on a loading zone change.
A seamless crossing between adjoining zones is not a zone change. Combo is
native and clears on a zone change without a flag.

A timed status is saved at a session end with the time it has left, rounded up
to whole seconds, and restored with that time. Time does not run while the
player is logged out. Attribute medicines keep their own end time.

Well Fed and Medicated carry `LOSE_ON_DEATH`, so a KO removes them and the
food stat bonuses with them. A pending food or medicine save refuses the
removal. These two never delay a Raise or Return, so one held at the moment
of a revive outlasts that KO.

Comradery and Strength in Numbers outlast a KO, and Synthesis Support is lost on
one. Both follow the client status classes
(`xivl-client-scripts:docs/status-class-predicates.md#death`). That the server
used the same rule is inferred.

Dispatched leaves cover Aero's Regen Down, Hallowed Ground's
damage-taken-down, Sanguine Rite III (damage taken down), Rampart
and Defense Down (defense), Protect (defense, floor(magnitude / 4.5)), Protect II
(that defense plus floor(6.67 * magnitude) on each of the six elemental
resistances), Shell (magic resistance, the magnitude), Blind (accuracy, minus the magnitude),
Stoneskin (the shield pool), Evasion Up, the three Power Surge stages (attack,
the magnitude, and defense, minus 158) and the Absorb and Absorbed pairs
(attack, defense, accuracy, evasion). The leaf reads
the held status for its tier and magnitude, so a refresh with another tier
reverses the old amount first. Cleric Stance scales the dispatched magic
ratings for each cast, so it needs no gain or loss bookkeeping.

With Enhanced Protect (27365) Protect applies Protect II instead. The two are one
family: the incoming status removes the other. The removal happens only when the
replacement applies: a cast that adds or removes a status a pending medicine
holds on any target is refused whole before any target changes, and a player at
the 20-status cap can still swap one for the other. A pending Protect medicine
holds Protect II as well as Protect. The Ironhide Unguent's Protect replaces a
held Protect II the same way on its user or another player, once its save
publishes. A failed use keeps the Protect II. The Ironwill Unguent's Shell has no
family partner.

The character sheet shows Attack and Defense with the holder's Attack and
Defense modifiers added (never below 0), and a status or class rule that
changes either modifier resends the sheet. Stored parameters stay base values,
so combat adds the modifiers once.

A status with no `script: modifier` row does not dispatch. Replacement by
another status runs the old status's `onLose` and the new status's `onGain`
only when the rows also carry `replace_hooks: true`. The other dispatched
statuses take no hook on replacement. Protect, Shell and Blind take the hooks
like every other modifier status, so their modifiers apply when the status is
added and end when it is removed, by the status tick or the end of a medicine
hold, not at the instant its duration elapses. Protect and Shell medicine
fire the loss hook for the status they replace and the gain hook for the new
one.

A player holder's `onGain(owner, effect)` and `onLose` get the player handle,
so `getMod`, `addMod`, `subtractMod` and `setMod` all work. Movement speed
stays refused. `addMod` and `subtractMod` fail the hook when the sum leaves 32
bits, which is why Stoneskin assigns its pool with an `addMod` of the
difference.

Each gain records the modifier changes its hook made on the holder. A loss whose
hook is missing or fails applies the recorded inverse, so the modifier never
leaks. A failed gain is logged (`status effect hook failed`), leaves its partial
writes reverted and skips the matching loss hook. Magnitudes past int32 clamp to
int32 for the Absorb, Absorbed, Defense Down, Evasion Up and Stoneskin leaves.
Login replays every restored dispatched status's `onGain` once, rebuilding both
its modifier and its record, so the modifier of a restored status survives a relog.

## HQ food and medicine

An owned food or medicine stack with a quality above 1 is HQ and can be used.

- Effect: each value and cap is multiplied by 1 plus the item's equipment
  sheet column 78 percent, rounded away from zero
  (`xivl-client-data:docs/hq-food-magic-critical.md`). The client uses that
  multiplier for its item-detail values. Applying it on the server is
  CALIBRATION, and applying it to medicine is an extrapolation.
- Duration: 110 percent of the NQ duration, after the eLeMeN food rule
  (`xivl-captures:studies/elemen-consumable-effects`). Using it for medicine
  is CALIBRATION.
- The food experience bonus, the recast and the Medicated marker are the same
  as for NQ.
- Harmful potions lengthen only. The client shows no HQ value for them.
- Food with magic-critical potency is refused at either quality.

`data/consumable_effects.yaml` holds both percentages. An item row with
`hq_effect_multiplier_percent` replaces the default effect percentage.

## Mob modifier hooks

`holders` beside `script: modifier` lists who runs the leaf's `onGain` and
`onLose`: `player`, `mob` or both, defaulting to `[player]`. The generator
rejects `holders` without `script: modifier`, a value that is not a non-empty
list of unique kinds, and `replace_hooks` on a row without the player holder,
and emits `mobModifierHooks` into `kStatusScripts`.

| Holder | Statuses |
|---|---|
| player and mob | Poison, Burn, Frost, Shock, Scourge, Goring Blade, Aero, Flare II, Bloodletter II, Blind, Defense Down, Evasion Up, Stoneskin, the Absorb and Absorbed pairs |
| mob only | Attack Down, Taunted, Bloodletter |

`MapRuntime::FireMobStatusModifierHook` runs the hook on every gain (after the
status row is inserted), loss, replacement, expiry and removal of a mob's
status, in the position its native owner always took, whatever `replace_hooks`
says. A mob holding any other status gets nothing, even when the player leaf
applies modifiers. The modifier hooks run on gain and loss only. A mob's Regen
Down pulse is native and reads the modifier the hook left. The separate
[damage-taken hooks](#damage-taken-hooks) do call Lua on each hit a mob holder
takes.

The leaf's `onGain(owner, effect, container)` and `onLose` see a mob owner with
`getMod`, `addMod`, `subtractMod`, `setMod`, `lockEnmity(actorId)` and
`clearEnmityLock()`. `getMod` reads the mob's modifier map as it was when the
hook started (an id the mob holds nothing for reads 0), and `addMod`,
`subtractMod` and `setMod` write that map in the order recorded, erasing an
entry that returns to zero. Modifier ids past the last defined one fail the
hook. `lockEnmity` and `clearEnmityLock` lock the mob's
enmity to an actor and clear the lock (Taunted). Any other owner call fails the
hook. The effect offers `getMagnitude()` (clamped to 2147483647), `getTier()`
and `getSource()`, and the same fields as a damage-taken hook. A leaf may
define `onMobGain` and `onMobLose`, which a mob holder runs instead of `onGain`
and `onLose`. Bloodletter does so because its player `onLose` deals the
end-of-bleed hit, which a mob takes where its statuses expire.

Each call is validated (whole numbers in range) before any is performed, and a
modifier sum outside 32 bits fails the hook. A gain records what it applied on
the mob: a delta for each `addMod` and `subtractMod`, an assignment for each
`setMod` (Stoneskin's shared pool), and the enmity lock if it took one. That
record decides the loss, whether `onLose` succeeds, fails or is missing: each
delta modifier ends at its value before the loss minus the recorded delta, each
assigned modifier is erased, and a recorded lock is cleared. A successful
`onLose` that left a different result (a leaf reloaded since the gain) is
corrected and logged (`mob status modifier hook failed`, once per status until a
matching loss or a reload). A gain that errors, is refused or has no hook
leaves nothing applied and a marker that skips the matching loss. A removal
that does not run the loss hook (the Taunted cleanup and a depleted Stoneskin)
settles the same record. A mob without a script runtime, on a script root
without the leaf, or with a leaf lacking the hooks gets no modifier. The leaf is
reported once at startup at info level.

## Damage-taken hooks

A row with `damage_taken: { phase, order }` in `data/status_effects.yaml` runs
its leaf's `onDamageTaken(effect, hit, requests)` when a holder takes a hit.
`holders` lists the holder kinds, `player` and `mob`, and defaults to
`[player]`. The leaf is `scripts/effects/<lower-case status name>.lua`. The
generator emits the rows sorted by phase and order, with the leaf name, into
`kDamageTakenHooks`, checks that each leaf exists, and rejects two rows sharing
an order in one phase, unknown keys, a `holders` value that is not a non-empty
list of unique kinds, and a null or non-mapping value. The
declaration does not need `script` and does not register the status in
`kStatusScripts`: a status without `script` gets no tick, gain or lose
dispatch from it. A status without the key never dispatches.

| Phase | Runs | Statuses, in order |
|---|---|---|
| `before` | before the damage-taken percentages; may change the amount | Vengeance, Stoneskin, Dread Spike, Sentinel |
| `after` | after them, when the amount is still above 0 | Sleep, Sanguine Rite III, Sanguine Rite II, Cover |

`pulses: true` (Stoneskin) also runs the hook for damage-over-time pulses. The
other rows do not run for them. Rows sharing an `exclusive` name run only the
first held status, so Sanguine Rite III wins over II.

| Holder | Statuses with a hook |
|---|---|
| player | Vengeance, Stoneskin, Dread Spike, Sentinel, Sleep, Sanguine Rite III, Sanguine Rite II, Cover |
| mob | Vengeance, Stoneskin, Sleep |

`MapRuntime::ApplyMobDamageTakenReactions` runs the rows declared for mobs with
the same phases, order and leaves. A mob holding any other status gets no
reaction. The generated `kDamageClearsPending` lists the statuses with
`damage_clears_pending: true` (Sleep): a pending application of each clears when
the amount after mitigation is above zero, before HP is written, including when a
minimum-HP lock prevents HP loss, whether or not the mob holds the status.
The generated `kEnmityRules` lists the statuses whose `enmity_scale` or
`enmity_magnitude_sign` scales the enmity their holder generates, as
[combat commands](combat-commands.md#lua-routing) describes.
The generated `kSpeedRules` lists the statuses whose `speed_scale` (and optional
`speed_scale_tier2`) scales the holder's movement speed: the player speed
projection reads it, and mob movement reads the Heavy row.

`effect` is the held status (`id`, `magnitude`, `tier`, ...). `hit` holds
`amount` (the damage when the hook runs), `physical` (false for spells and
pulses), `retaliates` (retaliation is allowed and the attacker can be
countered: a mob for a player holder, a player or a mob for a mob holder) and
`shieldPool` (the shield modifier). The hook calls these on `requests`, and
the runtime validates every call, then performs them in the order recorded:

| Request | Effect |
|---|---|
| `setAmount(n)` | replaces the amount |
| `removeHolder()` | removes the holding status; for a mob it also ships the status snapshot, with no wear-off message |
| `healHp(n)` | heals HP, clamped to maximum HP; player holders only |
| `restoreMp(n, showRecovery)` | restores MP, clamped to maximum MP; with `true` it also ships the recovery row, and only when MP rose; player holders only |
| `setShieldPool(n)` | sets the shield modifier and the holder's magnitude; for a mob, `0` erases the modifier |
| `requestCounter(n)` | counters the attacker once both phases have run, before the holder's damage is applied; `n` is at least 1 |

Each request takes whole numbers in range (no fractions, negatives, NaN or
infinity; at most 2147483647 for `setShieldPool` and for `restoreMp` without
the recovery row) and appears at most once per hook. A hook that errors,
yields, or records an unknown, repeated or malformed request is logged
(`damage-taken hook failed`) and contributes nothing: the amount it received
passes on and no request is performed. A request that has no meaning for the
holder (`healHp` or `restoreMp` from a mob holder) fails the hook the same way.
The log line repeats for a status only
after a hook run of that status succeeds or scripts reload.

There is no native fallback. A leaf that replaces one of these hooks must
define the three-argument `onDamageTaken(effect, hit, requests)`. A leaf that
lacks it, or defines another signature, leaves the reaction absent. A script
root without a leaf, or with a leaf lacking the hook, still starts. The
reaction is absent and logged once at startup.

## Status overwrite

A status applied while the holder already carries the same status follows the
`status_effects.overwrite` column, loaded with the status catalog. A status
without a catalog row always replaces.

| Value | Same-status reapplication |
|---|---|
| 0 | Never replaces the existing instance |
| 1 | Always replaces |
| 2 | Replaces when the new duration or the new magnitude is at least the existing one |
| 3 | Replaces only when the new duration or the new magnitude is greater |
| 4 | Rejects the duplicate |

Values 2 and 3 are either-or, so a longer weaker instance replaces a
shorter stronger one, and a stronger shorter instance replaces a longer weaker
one. A permanent duration (zero) ranks longest. For a control status the
comparison reads the duration after diminishing-returns scaling, so a
reapplication replaces the held status only when its reduced duration (or its
magnitude) passes the rule. A kept instance
keeps its duration and instance identity, and the second application sends
nothing and changes no modifier. A rejected control status also leaves the
holder's control-resistance ladder where it was. Protect
medicine (own or friendly) and harmful medicine decide overwrite when the
medicine is pending: a status the policy would reject refuses the use and the
item is not spent.

## Damage over time

A player holding Poison, Aero, Burn, Frost, Shock, or any status that adds Regen
Down (modifier 128) loses that modifier's value in HP every 3 seconds, the cadence and
arithmetic the mob consumer uses: the pulse is clamped to 0..65535, reduced by
Stoneskin, and capped at 9999. The pulse posts the usual damage rows (text
10105, effect 0x30000022). A knocked out or zero-HP holder takes no pulse, a
lethal pulse knocks the holder out once, and the pulses stop when the status
ends. A pulse is not a hit: it grants no defender TP, interrupts neither a
cast nor natural recovery, wakes no Sleep, and skips the
[damage-taken reactions](combat-damage.md#damage-taken-reactions). Login replays a restored modifier-only status's `onGain` once, so
a restored tick status keeps pulsing.

A mob holder adds the same Regen Down through the
[mob modifier hooks](#mob-modifier-hooks): Poison, Aero, Burn, Frost, Shock,
Goring Blade and Flare II add their magnitude, and Bloodletter and Bloodletter II add the fixed 15 their
leaves use. Replacement, removal and expiry reverse exactly that amount. A mob pulse credits the mob's last
normal attacker.

On the same 3-second pulse a living player holding Refresh (modifier 49, Ballad
of Magi) gains that much MP up to the MP maximum, and one holding Regain
(modifier 127, Paeon of War, Invigorate) gains that much TP through the usual
TP cap and minimum lock. Both are published in one actor-state update and
neither is applied to mobs or to natural recovery.

## Control status resistance

The `PREVENT_*` flags in `data/status_effects.yaml`, emitted as a build-only
C++ table that `src/map/battle/combat_status.h` reads, determine what an active
control status prevents at admission and resolution:

| Status | Prevents |
|---|---|
| Petrification, Stun, Sleep | Spells, weaponskills, abilities, auto-attacks, movement and turning |
| Daze | Spells, weaponskills, abilities, auto-attacks, mob movement and turning |
| Silence, Mute | Spells |
| Pacification | Weaponskills and ranged commands |
| Amnesia | Abilities |
| Bind | Movement |
| Transfixion | Targeting the bearer by other actors |

Ranged commands use the weaponskill gate. No control status prevents
item use, so a player can cure their own Sleep or Petrification.
Movement and turning gates apply to mob AI. For players the server drops the
client's position reports under Stun, Petrification and Sleep. Under Bind it
keeps the stored position and still accepts a new facing. Daze does not hold a
player, and Enduring March cancels Bind.

A held player's own client is sent zero movement speeds (`0x00D0`). The normal
speeds, including mount speed and speed statuses, return once nothing holds
the player. This hold is CALIBRATION: no retail evidence shows it and its
on-screen effect is unverified.

Transfixion leaves self-targeting available and rejects other actors'
single-target, area, and auto-attack targeting.

Every control status from any source, whether a player spell, a mob spell, or
a mob weapon skill, diminishes through the holder's resistance ladder. Eleven
groups keep their own ladder: Heavy, Slow, Petrification, Paralysis, Silence,
Blind, Pacification, Amnesia, Stun, Bind (Bind and Bind2 share one) and Sleep.
The first application takes the full duration, the second half, the third a
quarter (at least one second), and the fourth is resisted outright. The window
starts at the first application and is not restarted by later ones: 30 seconds
for Stun, 300 seconds for Petrification, Pacification and Amnesia, and 180
seconds for the rest. The reduced duration is computed first (an immune group
refuses outright), the overwrite rule then reads it against the held status,
and the ladder advances
only when the status is applied or replaces: a refused reapplication spends no
step. Harmful medicine items and
`StatusEffectReplace` do not diminish.

## Regen

Regen ticks every 3 s from Enhancing Magic Potency through the breakpoints
in `scripts/globals/job_utils/white_mage.lua`. Healer's Boots in the feet
slot select the shorter breakpoint cycle, capped at 203 HP per tick.

Divine Regen (223264) heals its magnitude every 3 s for 30 s, the same way.

## Berserk and Rampage

Berserk II (223207) and Rampage II (223208) keep only a stack count, up to 10,
in the status extra. Their stat effects derive from that count where the stat is
read, so no modifier is stored or reversed. Losing the status, by expiry, death
or a logout, removes the effect with it, and a restored status keeps its stacks.

Berserk adds one stack for each landed hit by the holder, from an auto-attack
swing or a weaponskill hit row. Each stack gives 20 attack and takes 20 defense,
or 24 attack at the enhanced tier. The sheet shows the same totals, including
on zone-in. Any damage the holder takes clears the stacks, except a
damage-over-time pulse, and a hit absorbed completely takes no damage, so it
keeps them. Godsbane, and Whirlwind when its combo bonus applies,
reset them to 0 and the landed hits of that same weaponskill add no stacks, so
the holder ends it at 0. Whirlwind without the combo bonus stacks as usual.

Rampage adds one stack for each physical hit the holder takes, from an
auto-attack or a non-spell skill, including a hit that Stoneskin or Aegis Boon
absorbs completely. Misses, evades, spells, magical skills and
damage-over-time pulses do not stack. Each stack gives
20 parry and shortens the attack delay by 100 ms. Each critical hit the holder
lands from a swing or weaponskill heals the smaller of half the damage dealt
after damage reactions and 20 percent of max HP, doubled at the enhanced tier
and capped by the missing HP. A critical spell does not heal. One stack fades
every 5 s tick unless the holder has Enduring March. Steel Cyclone spends the
stacks and deals 1.5 times potency. While Rampage is held, at any stack count,
it also has a CALIBRATION base chance of 75 percent to stun each mob whose top
enmity target is the user.

## Mob Berserk

Rage of the Deep (23061) and Alpine Fury (23092) deal no damage. The monster
gives itself Berserk (223160) for 30 s. The duration is
`xivl-client-data:derived/status_names.csv` row 223160 column 47, and reading it
as seconds is an inference.

While it holds the status, the monster's Attack is 30% higher, a CALIBRATION
value kept in `kMobBerserkAttackPercent` in `src/map/battle/combat_status.h`.
A monster reads a stat ratio of 1, so its auto-attacks and physical moves take
the factor on `combat_dmg_mult`, and its counters take it on Attack. Magic
takes none. The factor is read at each hit, so reapplying the status does not
stack it, and it ends with the status by expiry, dispel or death.

This is a different status from the Marauder's Berserk II (223207).

## Company manuals and the Sanction scroll

Using one consumes it and saves its status with the item debit. The status
runs for 10800 s of wall-clock time, keeps its expiry and remaining bonus
across zoning and relog, and ends with the usual loss line.

| Item | Status | Bonus EXP cap | Recast |
|---|---|---:|---:|
| Company-issue Engineering Manual (3020509) | Crafter's Grace (223198) | 4000 | 5 s |
| Company-issue Engineering Manual II (3020504) | Crafter's Grace (223198) | 9000 | 5 s |
| Company-issue Survival Manual (3020510) | Gatherer's Grace (223199) | 4000 | 5 s |
| Company-issue Survival Manual II (3020505) | Gatherer's Grace (223199) | 9000 | 5 s |
| Sanction scroll (3020506) | Sanction (223992) | none | 5400 s |

- Cap, duration and recast are client item data
  (`xivl-client-data:docs/item-equipment-columns.md` rows `itemData.53` and
  `itemData.59`). The statuses, their 1.5 multiplier and their duration are
  `xivl-client-data:derived/status_names.csv` rows 223198, 223199 and 223992.
- The Engineering Manuals boost synthesis EXP and the Survival Manuals boost
  gathering EXP, mining through fishing. Matching the Sanction scroll to the
  Sanction status by name and description is an inference.
- CALIBRATION: each award gains half its base, rounded down, added apart from
  quality, status and rested bonuses on that base. Only the bonus counts
  against the cap, and the status ends on the status tick after the cap is
  spent. A second use replaces the status with a fresh timer and cap.
  Both statuses are lost on KO or dispel. Levequest rewards do not draw on a
  manual.

Fingerprints of the Gods holds the server-only status 230113, which opens
catalysts at gathering points and is never published to the client.

## Hostile status landing

Hostile statuses use their listed landing chance times
`1 + 0.004 * (potency above expected - MEVA above expected)`, minus 0.03 per
level the target stands above the caster. Player potency is measured
against the caster's class and level. Sleep and Repose use magic accuracy
instead of enfeebling potency. Player MEVA is measured against the target's
class and level, and ailment resistance adds MEVA against its own status.
Pure enfeeble spells cap at 0.75. Riders cap at the lower of 1.0 and listed
chance plus 0.15. Positive listed chances floor at 0.05, and explicit immunity
still rejects the status.
