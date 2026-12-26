# Mob population

Map startup reads `data/mob_pools.yaml` and each
`data/zones/<zone>/mobs.yaml` directly. YAML-facing types under
`src/map/data/datasets` convert explicitly into gameplay records. Invalid
fields, duplicate IDs, missing profile/template references, invalid levels,
and non-finite coordinates fail startup with the file path.

Profiles are shared definitions keyed by name and stable global ID. Keep
`mob_pools.yaml` in ascending `id` order. Allocate a new profile at the highest
existing ID plus one. Leave gaps and existing IDs unchanged. IDs do not have
to start at one and are not zone-local. Profiles hold
actor class, optional race identity, behavior, combat timing, skill lists, and
stat overrides. A profile can serve several zones. Actor classes and races
remain SQL reference catalogs. A nonempty `actor_class.class_path` takes
precedence over a profile's `client_class_path` fallback.

Each zone file contains `templates` and `spawns`.
Templates hold the shared profile reference, script, and native spawn policy.
Spawns hold `at: [x, y, z, rotation]`, `level: [minimum, maximum]`, template
reference, alias, and placement overrides. Template and spawn IDs use
`zone_id * 1000 + local_id`. Shared profile and source-evidence IDs do not.
A spawn `unique_id` is the actor lookup name for both ambient and scripted
records. Author it with capitalized underscore-separated segments, retaining
zone, ordinal, quest, and scene disambiguators and established actor spelling.
Opaque generated placement aliases use the `Map_` prefix while preserving the
source hash suffix byte-for-byte.
This is separate from the lower_snake_case `template`, `pool`, and `script`
references: those select internal catalog entries and script inheritance and do
not name the actor. For example, its actor alias is `Path_Companion`, while
its template, pool, and script remain `path_companion`.
A nonempty `slot_key` groups ambient spawn candidates. The runtime keeps one
eligible candidate active per key and selects again after its respawn delay.
`slot_key` and `link_group` are grouping identities, not actor names. Preserve
their values and memberships when an actor lookup name changes.

Position coordinates and rotation follow the repository's
[three-decimal convention](../conventions.md#position-coordinates).
Runtime positions are converted to 32-bit floats.
Ambient aliases must be unique within a zone. Scripted aliases may repeat, and
content-area membership remains part of lookup and audience isolation. Private
spawn local IDs must fit the existing 0-127 actor band. A private spawn whose ID
leaves the band sets `member` to a free number inside it.

The native policy fields own time windows, weather, respawn delay, roaming,
hostility, and condition-loss behavior. Ambient and scripted adapters
consume the same typed population. The client actor catalog supplies mob
display names. `custom_display_name` is an optional explicit override.

A profile's optional `potencial` is sent as `charaWork.battleSave.potencial`
in the spawn `/_init` (default 1.0). The client reads -1 to -4 as a notorious
monster and shows `??` for its level in the target info. The server's own
notorious rules still follow `is_notorious`. The Gridania opening wolves send
-1.0, as the retail opening capture does.

A profile with `hp_per_mille: true` shows its HP to the client in tenths of a
percent. Spawn init and every later `charaWork/stateAtQuicklyForAll` send
`hp[0]` as `ceil(1000 * hp / hpMax)` and `hpMax[0]` as 1000. The server, Lua
and damage rows keep the real values. Retail did this for Ifrit and his
helper actors, while the infernal nails and field mobs sent real HP. Retail
rounding is not captured, so rounding up keeps a living mob above 0.

Evidence: retail captures `enter_ifrit.xiv` and `ifrit_fight.xiv` (client
1.23b, XIV_MON). The `/_init` property burst sends `hp[0] = hpMax[0] = 1000`
for IfritNormal, every IfritDummy and IfritHotAir. Damage rows against Ifrit
stay in real HP: a 134 damage hit moved `hp[0]` from 990 to 986. Each
IfritAnchor nail sends `2857/2857`.

`is_hostile` controls automatic aggression. Spawn `allegiance` controls
targeting relation: 0 is an enemy and 1 is a player ally. Passive enemies
remain attackable and eligible for ambient kill rewards. Content rosters,
spawn, battle completion, and allied spell permissions use that relation.

Pool `detection_type` accepts flag combinations through `0x3f`.
Low-HP detection uses bit `0x08` and detects living hostile players strictly
below 75 percent HP within the pool's `detection_range`, regardless of facing
or movement. It combines with the other senses and uses their
shared range and height checks.

Detection rejects a vertical separation above eight yalms. Sight covers the
180-degree forward half-plane. Magic detection uses pool bit `0x20` and senses
a player casting strictly inside the detection range, regardless of facing.

No sense detects a player under Stealth when the monster's level is at or
under the rank's cap: 20, 30, 40 or 50 for Stealth I to IV, as the client
tooltips state. A monster already fighting the player is unaffected. Stealth
and the other statuses flagged `LOSE_ON_AGGRO` end when a monster in the
holder's zone first gains enmity on them: by detecting them, by linking onto
them, or by being attacked by them.

Ambient monsters run home after leaving combat, and leve enemies do too
([Guildleves](../scripting/guildleves.md)). Reaching home restores HP
to maximum and publishes the change to viewers. Out of combat, recovery also
restores ten percent HP and MP every ten seconds.

Each monster waits on its own clock between roams: 15 to 35 seconds after
each roam, and up to 35 seconds after spawning.

Mob class behaviors are declared in Lua: [`scripts/data/mob_behaviors.lua`](../../scripts/data/mob_behaviors.lua)
and the files under `scripts/globals/mobs/`. A behavior names its cohort (pool,
class, job, skill list, zone and level range), the commands only that cohort
may run and the conditions each runs under, its status resistances, its
selection policy, and for a caster its spell loop. The native evaluator reads
the declarations once at startup and refuses to start when one is malformed,
names an unknown command or spell, disagrees with its pool row, or names a
command missing from the cohort's skill or spell list. A change needs a map
restart. A hot reload of these files is refused. Which commands a mob may
pick stays in the skill and spell list tables.

Behavior mobs check once per second when the monster can act.
At 1000 TP or more, each check has a 35 percent chance to select an eligible
skill. Each skill also keeps its own catalog recast and resource costs.
Spells check every eight seconds with a 40 percent chance to select an
eligible spell. Each spell becomes ready after its cast time plus recast.

A monster without a behavior entry uses its skill list whenever a listed
mob skill is in range, affordable in TP and off recast. A pool with a nonzero
`spell_list_id` is a caster whatever its `current_job`, and so is an ambient
pool with `current_job` 22 or 23.

An enemy caster with a spell list and no behavior chases into melee range and
auto-attacks. It casts its first spell as soon as it engages, picking
uniformly among the listed spells it can afford, that are off recast and that
have a valid target. The next spell waits 15 seconds from that cast start. A
notorious monster has no such wait, and only each spell's own recast holds it.
It uses its skill list between spells, but not within 8 seconds of a spell
starting. These cadence values are calibration.

Plain Pudding pools carry spell list 6, the five aspect spells a pudding may
cast: Blizzard, Fire, Thunder, Aero and Stone. Each pudding casts from all
five.

A caster with a fixed spell or a behavior caster loop stands back from its
target and never swings. A caster with none of those has nothing to cast: it
closes to melee range and auto-attacks like any other monster, and it keeps
using its skill list if it has one.

## Kill experience

Enemy kills use the native calculation, class progression, persistence, and
gain publication path when the mob's `NO_EXP` policy is zero. Templates set
that policy with `no_exp`, which defaults to `false` for every template.
The caravan escorts and attackers on the four caravan routes set
`no_exp: true`. Every other template uses the enabled default. Allied
victims remain ineligible through the native allegiance check.

Lua mob handles can override the live policy with
`mob:setMobMod(bahamut.mobModifier.NO_EXP, value)`. Zero enables kill EXP and
nonzero suppresses it. The caller must be in the mob's zone and, for content
mobs, own its live instance. Spawning reapplies the template policy before Lua
overrides. The policy does not change authored levels or the EXP calculation.

A pool or a spawn may carry a `modifiers` list of `{id, value, is_mob_mod}`
rows. A pool's rows apply to every spawn from it, and a spawn's rows replace
the pool row of the same id and kind. Spawning writes a normal row
(`is_mob_mod: false`) into the mob's modifier store, and a mob-modifier row
(`is_mob_mod: true`) into the field `setMobMod` writes. A mob-modifier id
without a native consumer, such as `SIGHT_RANGE`, `SOUND_RANGE`, `ROAMS` or
`ROAM_DELAY`, loads and stays authored data. An id appears once per kind and
the value is a signed 32-bit integer.

Normal monsters call for help once per fight when they detect and engage a
target or are engaged. Notorious monsters and monsters with a nonzero NoLink
modifier cannot call or answer. Lua sets NoLink with `mob:setMobMod(28, value)`.
The target must be 3 through 10 levels above the caller.
The number wanted is the level gap divided by 3, rounded down,
and capped at 3. Other level gaps summon no helpers.

Helpers can be any species. They must be alive, unengaged, outside a return
to spawn, and able to reach the target. Eligible monsters within 15 yalms of
the caller answer nearest first, up to the number wanted. A positive
`LINK_RADIUS` mob modifier overrides that radius. These overrides use the same
zone and instance ownership checks as `NO_EXP`. Each helper gains base enmity
on the target and engages without calling further help. `link_group`
membership does not recruit helpers.

Each helper adds 25 percent to the caller's base kill EXP, capped at 100
percent. The caller counts the helpers that answered, and each helper counts
zero. Spawning, disengaging, and leashing clear link state.

Content credit requires a live owning instance and a player in that instance,
or an allied attacker from the same instance. A roster count decrease or an
actor despawn cannot award kill EXP. One actor registration awards at most once.
A failed EXP save leaves the lethal hit unapplied so it can be retried.
Quest milestone and objective rewards remain under their quest handlers.

## Mob claim

The first player to engage an unclaimed enemy claims it for their party. The
claim shows on every client that has the mob spawned, and it decides who is
paid for the kill.

Viewers on the enmity list or in the claiming party receive a relative enmity
amount: their enmity divided by the
highest enmity, multiplied by 100 and rounded down, with a minimum of one.
The current target receives 100. Viewers outside the enmity list receive
`0xFFFF` when in the claiming party. The runtime checks once per second and
sends changed amounts to viewers who have the monster spawned. A target
change resends the amount immediately. Leaving combat sends `(none, 0)` and
a head reset to viewers.

Retail sends the claim as `SetOccupancyGroup` (`0x0187`) on the mob's monster
party group (type 10002, id `0x26800000` in the high word and a running number
in the low word; ids are never reused). Layout, from the retail engage captures
(`xivl-captures:derived/payload_layouts.json#s2c.0x0187`, body offsets `0x00`
group id, `0x08` group type, `0x10` occupying party id, `0x18` `0xFFFFFFFF`):

| Offset | Size | Field |
|---:|---:|---|
| `0x00` | 8 | occupied (monster) group id |
| `0x08` | 4 | group type, 10002 |
| `0x10` | 8 | occupying party group id; 0 clears the claim |
| `0x18` | 4 | `0xFFFFFFFF` |

The remaining bytes are zero. The client paints a plate red when the group's
occupancy holds the viewer's party and purple when `hateType` is neither 1 nor
2 and the occupancy is anyone else's or missing. Retail timing [RCAP]:

- **Engage**: the clear, then the set, then `npcWork.hateType` 3. The client can
  crash on hateType 3 without the monster group, so the group is built for each
  viewer before its first occupancy. Retail builds it with the mob spawn. Its
  `/_init` reply names the pack's first mob as `partyGroupWork._globalTemp.owner`.
- **Kill**: no `0x0187` and no `DeleteGroup` (`0x0143`). Retail sends
  hateType 4 after the dead state. Clearing the occupancy before the dead state applies shows purple.
- **Reset or leash**: hateType 1 (2 when the mob still fights a non-holder),
  then the clear once no pack member holds a claim. The group is kept, and a
  re-engage sends only the set on it before hateType 3.
- **Despawn**: `0x0143` right after the last pack member's `0x00CB`.
- **Links**: a helper that links to a claimed mob joins its group. The header
  is re-sent with the new member count, and one occupancy claims the pack.

The holder is the first attacker in the mob's zone. The occupying id is the
holder's party group, or the holder's own player group when alone. A player
who streams the mob later receives the group and current claim on the next mob
tick. A header lists only the members that viewer has spawned. The claim ends
when the mob leaves combat, dies, or resets, or when no member of the holder
party is alive in the zone. A fight a player joins when no player started it
is claimed by the first player to hit.

Normal loot follows the claim, not the killing blow. Kill EXP goes to
the claim party, so a lethal blow from outside the claim earns none. Quest kill
dispatch still follows the lethal attacker. Content-owned mobs are not
claimable and keep their instance credit. Guildleve mobs still roll loot for
attackers inside the run, and Behest targets roll it for roster members. Either
falls back to its class row in `data/content_mob_drops.yaml` when its template
has no loot.

Normal solo loot requires a confirmed singleton party snapshot for the current
session generation. Each typed template row rolls independently once per corpse,
so several rows can succeed. Successful rows retain their authored quantities.
The captured outcomes and inventory changes stay fixed through save retries and
later publication. A confirmed capacity or exclusive-item refusal consumes that
row's award. Other successful rows can still be granted.

Shard, crystal and cluster rows require positive scaled base EXP for the credited
player before the kill changes their level. This gate is CALIBRATION: it uses the
kill's base EXP calculation without chain, link, food or rested bonuses, and
without the award filters for range, KO or area. The level cap does not apply:
a level 50 player is judged by the base EXP the level-difference rule would
give. Mobs with `no_exp` do not roll crystal rows. Non-crystal rows remain
eligible without EXP.
Awards use the item's native inventory package and the saved inventory
transaction.

Shared party drops use the same captured rolls. Connected claim participants
in the same encounter area within 40 yalms are admitted, with direct inclusion
of the credited killer. The range is CALIBRATION. Each admitted member reserves
one of ten pending slots. An exclusive item also requires no owned or pending
copy. Normal inventory capacity is checked at settlement.

A trust is a client-less party member, summoned by a quest script or by the
optional [trust module](../../modules/trust/README.md). It counts in the EXP share divisor and
the party bonus like a player. It never receives EXP, loot, gear wear, quest or
achievement credit, and it is never admitted to a shared drop. A kill by a trust
credits its leader.

A content script declares `Content.declare(areaName, { noTrusts = true })` to
keep trusts out of an area. Opening such an area despawns every trust of its
owner and posts a system notice, and `player:spawnTrust` returns false and the
map refuses a summon while an unfinished area with the trait holds the owner.
`scripts/globals/no_trust_content.lua` declares the three battle tutorial
openings (Sundered Skies, Shapeless Melody and Flowers for All). The trait is
the engine's only knowledge of the rule, so a build with no trust content is
unaffected.

A content coffer releases a fixed loot list (`player:releaseCofferLoot`, used
by the instance raid clear coffer) into the opener's loot list, inventory
package 4. The 1.23b client has no lot window for it. Each listed item arrives
at quantity one. A coffer releases once per content area. Unique items are
checked when an item leaves the loot list, not when it enters.

The opener takes items with the loot tab's Take or Get All
(`ItemMovePackageCommand`). An item not taken within two minutes
(`kLootListHoldMillis`) is auto-sorted: one random party member among those in
the content area at release receives it. A solo opener is the only candidate.
The recipient sees 25047 and the other members present see 25024 (owner gives
the item to the recipient). If the drawn member is offline, has left the area,
has a full bag or already holds a copy of a Rare or Exclusive item, the item is
lost with no second draw: 25028 to the members present, or 25060 to the owner
when the recipient is gone. These rules are DESIGN.

Every zone-in, login included, empties the loot list in slot order from the
first slot. An item moves to the package its id selects when it fits there, and
is announced with 25047. An unstackable bag item keeps its instance. An item
that does not fit is discarded with 25108 and then 25026. A Rare or
single-stack Exclusive item that the character already holds is discarded with
25026 alone. A stack moves whole or not at all. An item with no catalog row
stays listed. `src/map/map_runtime_loot_list.cpp` holds these rules.

The stock loot window receives a scoped package-5 projection. Move casts a
server lot from 1 through 999 and Waste passes. Lots and responses appear in
chat using normal item presentation. Transfer does not select a recipient.
The inclusive lot bounds are CALIBRATION.
`xivl-client-scripts:docs/loot-item-ui-contract.md` owns the client command
tuples. `xivl-decomp:docs/net/loot-item-presentation.md` owns presentation.
Replies require the trailing type-9 item-record echo described by
`xivl-client-structs:manifests/player_command_wire_contract.json`, `finalizer`.
The echo binds a pending slot to its current session publication.

The loot package holds the member's listed items first and the held party
offers after them in one list with no gaps. Every change publishes the whole
package as a replacement, so a resolved offer disappears and later offers move
up. Offers and listed items share the package's ten slots: a member with ten
rows is not offered a drop, and a listed add that would pass ten is refused as
full. A reply names the offer's current slot and its echo, while a reply at a
listed slot goes to the loot list commands and needs its own item echo.
`xivl-decomp:docs/net/retainer-item-storage.md` (Refresh and packet ordering)
and `xivl-client-scripts:docs/loot-item-ui-contract.md` (Main Menu Booty and the
initial list) back the replacement and the contiguous list. A replacement on the
player's loot package, a mixed list of listed and offered rows, and the refresh
of an open loot list widget are unobserved.

Settlement closes responses when every eligible member answers or the response
window ends. Only connected lotters enter the frozen ranking. Passers and
nonresponders receive nothing. Equal lots keep one shuffled tie order. A
confirmed capacity or exclusive-item refusal tries the next original lotter.
A save failure retains the selected award for retry. Leaving or removal forfeits
an open drop permanently. Disconnect retains responses and the original
deadline. Admission, publication and response ownership reside in one map
runtime. Changes to a retained session's zone do not recheck admission range.
Window publication after a handoff requires access to that pending-pool owner.

Saved awards survive a server restart through saved inventory. Unfinished
normal drops expire when the server process ends.

## Retail KO

A mob with a nonzero `RETAIL_KO` mob modifier dies and leaves exactly as the
1.23b capture `ifrit_fight` shows for the infernal nails (KO rows 7750-7761,
removal 8955-9050). Other mobs keep the normal death. `DEATH_DELAY` is
ignored for it. All packets come from the corpse unless noted.

At the kill, in the killing blow's batch:

1. 0x0144 with the unchanged sub-stat, four times. Every captured KO repeats
   it four times to a single viewer, players' KOs included, so this is not one
   copy per viewer.
2. 0x0139 from the killer on the corpse: animation 0x7C000062, amount and text
   0, effect `0x28000000 | DEATH_STATUS_LOSS`. Skipped when the modifier is 0.
3. 0x0134 with main state `DEATH_STATE` (default dead) and sub state 3.
4. 0x0166 worldMaster text `DEATH_TEXT`, log 0x20. Skipped when 0.
5. 0x00D0 with three speed bands (stop, walk, run; footer 3), twice.
6. The killer's result with the defeat row. A script kill (`setHP(id, 0)`) has
   none, so a silent 0x0139 0x7C000062 from the killer takes its place: the
   client applies the queued death only at a result's hit.
7. 0x0137 `charaWork/stateAtQuicklyForAll` with HP 0 and TP only.

The kill sends no X00/X01 companions, no 0x0195 and no 0x00DE, and the claim
and enmity icon stay up. `DEATH_FADE_DELAY` ms after the kill comes the fade:
0x00DE, 0x00DA `DEATH_FADE`, each viewer's enmity icon cleared (0x0195 from the
target it showed with `0xFFFF`, then no target with `0xFFFF`), then the claim
release with hateType 4. `CORPSE_MS` ms after the kill comes the removal:
0x00CB with an all-zero body, the pack group's 0x0143 when it was the last
member, and 0x00CB again. A removal that comes due first sends the fade in
the same batch. The two delays have no lower bound.

The nails use fade 5 s and removal 8 s (3 s after the fade). Retail's corpses
faded 5 to 39 s after their KO. The 5 s fade also clears the nail's 3.3 s `dead`
timeline. `!ifrit nailtiming <fade s> <remove s>` changes them for later nails.
The timing is DESIGN. The packets are RCAP.

## Ally assist

A player-side content mob with a nonzero `ALLY_ASSIST` mob modifier fights
beside the players of its instance. The engine steps it before each tick:

- It engages the first foe of its instance that a live player there hates and
  that is fighting, preferring the foe a player has targeted. It never picks a
  target while it already hates one.
- It drops any foe of its instance that no live player hates, so it never
  strikes a foe nobody has pulled.
- It gains no TP from swings or from damage taken.
- Its home position follows it during a fight and after it, so a won fight
  leaves it where it stands instead of walking it back.

Kill credit and claim for its blows already pass to the content owner. A script opts a mob in with
`bahamut.ally.setAssist(ally, true)`, typically from its `onSpawn`, and
`setAssist(ally, false)` makes the ally passive again. Retail evidence for this
behavior is absent, so it is DESIGN. Scripts that engage allies themselves
(skirmish helpers) leave the modifier unset and keep their own control.

## Source and stat model

The dataset comes from the reported population observations (xivl-captures:studies/monster-population-reported-observations/derived).

| Product | Record or section locator |
|---|---|
| `observations.csv` | `observation_id` |
| `profiles.csv` | `profile_id` |
| `conditions.csv` | `condition_id` |
| `condition-targets.csv` | `condition_id`, `observation_id` |
| `source-corrections.json` | `observation_id` |
| `evidence-map.md` | `Field verdicts` |
| `stat-model-assessment.md` | `Profile stat evidence limits` |

Detailed record locators and research belong to XIVLegacy. Source IDs are
distinct from Bahamut's runtime IDs.

Supplied levels and overrides retain the reported values. They and the
generated companion offsets are not measured retail behavior.

The applied level-scaled model is an empirical approximation, assessed in
`stat-model-assessment.md`. The retail formula remains unrecovered.
`src/map/utils/mobutils.cpp` owns the implementation.

Resource precedence is a meaningful shared-profile override, then a spawn
override, then a template resource value, then the level curves below. Values
at or below one are fallback sentinels. Primary-stat overrides follow the same
meaningful-value rule. Notorious and applicable private-content contexts select
the hard attribute curve. They do not change HP or MP. Class contributions and
raw VIT/PIE do not enter mob HP or MP ([mob composition](actor-resources.md#mob-composition)).
The `MOB_*` multipliers, or the `NM_*` ones for notorious monsters, still apply
after the curve or override. These are model semantics, not retail measurements.

### Mob HP and MP curves

Max HP is `min(32767, floor(HP_BASE(level) * family))`. `HP_BASE` interpolates
geometrically (straight lines in log space) between these anchors and extends
the last segment's growth rate above level 88.

| Level | 1 | 5 | 10 | 16 | 26 | 32 | 41 | 47 | 67 | 76 | 78 | 88 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| HP_BASE | 67 | 102 | 175 | 317 | 603 | 897 | 1622 | 2356 | 9101 | 10693 | 11703 | 17918 |

The family multiplier is keyed by the pool's `mob_race_id` through the names in
`sql/mob_races.sql`. The table lives in `src/map/utils/mobutils.cpp`. Every race
not listed, and every pool without a race id, uses 1.0. Pools are keyed to a
race by name in `data/mob_pools.yaml` for this multiplier.

| Multiplier | Races (id) |
|---|---|
| 1.2 | Hedgemole (1057), Rat (1040), Funguar (1059), Flytrap (1027), Ogre (1025), Amaljaa (1065), Dodo (1036) |
| 0.92 | Wolf (1014), Bat (1041), Goblin (1103), Diremite (1037) |
| 0.85 | Firefly (1058) |

Dodo (1036) and Diremite (1037) are server-side race rows with unused ids,
not client ids. The results at Lv8 (Rat, 169), Lv9 (Hedgemole, 188),
Lv11 (base, 193), Lv17 (Firefly, 287; Dodo, 405) and Lv25 (Funguar, 678) land within one point of the corpus
values in
`xivl-captures:studies/battle-result-actor-join/derived/anchor-summary.csv`
rows A40 and A42-A45. `mob-level-hp.csv` in the same study lists every
observed level and HP pair.

Max MP is `min(32767, floor(MP_BASE(level) * (caster ? 5 : 1)))`. `MP_BASE`
interpolates linearly between these anchors and holds the end values outside
them. A mob is a caster when its pool `current_job` is 22, 23, 26 or 27 or its
`spell_list_id` is nonzero. A job-only caster of race Flytrap (1027),
Firefly (1058) or Funguar (1059) is not a caster: those families cast nothing
in the corpus, so the x5 stays off for them. A nonzero `spell_list_id` still
makes them casters. Ghost and bomb pools stay casters. These exceptions
apply to the MP pool only: in combat, the caster rules above apply whatever
the race.

| Level | 1 | 10 | 20 | 30 | 40 | 50 | 60 | 70 | 80 | 90 |
|---|---|---|---|---|---|---|---|---|---|---|
| MP_BASE | 110 | 200 | 400 | 800 | 1500 | 2800 | 4800 | 8000 | 13000 | 18000 |

Pool, placement and group `hp_override` and `mp_override` values above one
replace these curves.
