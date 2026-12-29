# Guildleve scripting

Guildleve work begins with evidence for the identity, static catalog row, and
Director class. Follow the [evidence standard](../evidence.md) before changing
catalog data or script behavior.

## Data and behavior boundaries

- `sql/guildleve.sql` owns the complete static metadata catalog.
- `data/guildleves/` holds one Bahamut calibration placement definition per
  Guildleve, grouped by region. Its [README](../../data/guildleves/README.md)
  describes the loader contract.
- `data/enums/guildleve.yaml` pins identities Bahamut has applied, and Codegen
  emits them through `scripts/enum/guildleve.lua`.
- `scripts/guildleves/regional.lua` registers every regional
  definition in one table. `scripts/guildleves/local.lua` does the
  same for every local commission.
- `scripts/guildleves/directors.lua` registers the client Director classes,
  and `scripts/guildleves/content/` holds the shared in-zone content routes.
- `scripts/guildleves/GuildleveCommon.lua` dispatches through a registered
  definition and rejects an identity with no executable definition.
- `scripts/globals/guildleve.lua` owns the definition registry and reusable
  camp, menu and reward helpers. `GuildleveCommon.lua` is a client Director
  entry point and owns the start lifecycle.

An enum member proves only the applied identity. It does not claim a Director
mapping, acceptance policy, rewards, persistence, completion behavior, or any
other executable content support. Static catalog values come from
`getGuildleveData`. Definition files do not repeat them.

## Authoring order

1. Establish the Guildleve identity and exact static catalog row.
2. Add its symbolic id to `data/enums/guildleve.yaml` and run Codegen.
3. Establish the concrete client Director class and the behavior Bahamut must
   dispatch.
4. Add one row to the regional definitions table.
5. Add data validation for the row and any test that
   [test authoring](../ai_agents/test-authoring.md) requires, such as a
   regression or a representative for a new framework path.

Stop after step 2 when the Director mapping or behavior remains unresolved.
The executable tree is not a planning surface: do not add empty, commented,
or placeholder rows or Lua files.

## Regional definitions

Each row names its identity and client Director class. A minimal row has this
shape:

```lua
{ id = bahamut.guildleve.SYMBOLIC_ID, director = 'ProvenClientClass' },
```

The table registers each row through
`Guildleve:new(id, '/Director/Guildleve/' .. director)`. A row owns only proven
wiring that differs for that Guildleve. Shared Director behavior remains in
`GuildleveCommon.lua` and `directors.lua` rather than being copied into every
definition.

## In-zone content

A placement-backed row also names its shared content route, which the table
stores as `contentScript` below `scripts/guildleves/`: `content/Battlecraft` for
target populations and the director blocks below, `content/Fieldcraft` for
gathering sources and
`content/Stages` for ordered interaction, collection and tutorial stages. The
placement's objective mode fixes the route and Director class. Battle rows
carry their target `spawns` and circle-anchor `markers`.
Fieldcraft rows carry `markers`. The native definition lookup joins
the registered row to its typed catalog placement and shared Director.
Metadata, an enum member, and placement provenance do not register executable
content.

A battle placement may carry optional director blocks. A row without any of
them plays exactly as a plain roster. The loader rejects blocks that cannot
combine. Every block needs aim projections, and
the loader rejects an unknown field, a bad count or a mode that cannot use it.

- `aim_includes_earlier` (kill_all) makes each later aim count the earlier
  aims' kills too. The catalog aim is the prefix sum.
- `stages` (kill_all, kill_for_items) lists at least two non-empty id groups.
  Only the first spawns. Lua releases each next one once the previous group
  has fallen. On kill_for_items, each group is a fresh wave of roster rows, so
  repeated waves count again.
- `stage_markers` (with `stages`) gives each stage its circle, 0..2. Lua shows
  the circles of released stages that still have a live member and hides the
  rest. Without the list, a runner's release moves circle 0 to its marker.
- `runner` (kill_all with `stages`) names one fleeing member: `flee_at`, optional
  `hp_at_most` and `speed_multiplier`, a `path` of at least two points, the
  `stage` it releases and the `marker` it flees from. It flees once `flee_at`
  earlier-stage members have fallen, or it is the last live one of them, and
  then only at or below `hp_at_most`. A zero `flee_at` needs `hp_at_most`.
  Without `speed_multiplier` it walks at the ordinary mob speed.
- `runners` (kill_all with `stages`) lists at least two runners with strictly
  increasing release stages. One flees at a time.
- `adds` (kill_all, kill_for_items) lists called enemies. Each rule names
  `ids` that do not spawn at the start and a trigger: `on: health` (the `watch`
  member at or below `hp_at_most`, optionally `on_death`), `on: kills`
  (`at_least` defeats of aim `aim_slot`) or `on: aims` (every catalog aim
  done). `cooldown` seconds lets a rule call again once its adds are gone.
  Later calls use `repeat_ids`, which belong to no aim. `hold_completion` keeps
  the leve open until the ambient adds called on `on: aims` or `on: aim` have
  fallen. With `credit_aim` (0 to 3), a held rule also adds one to that aim
  once its adds fall. The aim needs a catalog item and no catalog count, and
  its target is the number of rules that credit it. Add ids outside every aim
  neither count nor block the clear.
- `allies` (kill_all) lists friendly battle NPCs that spawn with the run and
  fight the nearest enemy. `fail_on_death` fails the leve when one falls
  before every aim is done. An aim made only of allies is credited by Lua once
  every other aim member has fallen while all of its allies stand. The block
  cannot combine with `aim_includes_earlier`. Allied leves use the
  `PrivateGLBattleSweepEscort` Director, whose fourth row is an HP bar for the
  ally in aim 4. The bar holds 0 to 100 and follows the ally both ways. The
  class choice is inferred from the rows era video shows.
- `clear_credit_aim` (kill_all, 0 to 3) names an item aim with no roster of its
  own. The clear credits it once every other aim is complete. Such a leve uses
  the `PrivateGLBattleSweepEpicInTime` Director and shows the item row only,
  though the hidden kill aims still count. The class and the credit moment are
  inferred.
- `reveal` (kill_all, kill_and_collect) pairs decoys with the real members they
  stand in for. Revealed ids do not spawn at the start, decoys do, and only
  `real_pairs` pairs count toward the catalog aim.
- `drops` (kill_for_items) gives a per-kill chance and a `min`/`max` quantity
  for an aim. The roll is seeded by the attempt and member, so a retry repeats
  it, and the remaining kills are forced to the maximum when the aim could
  otherwise not finish.
- `points` (kill_all, kill_for_items) lists places the owner examines
  (`trigger: examine`, a `GuildleveSearchPoint` object, actor class 1200036,
  `xivl-captures:docs/guildleve-search-point-actor.md`) or reaches (`trigger: proximity`
  within `radius`). The point rolls `chance`. A pass credits aim `credit`, spawns
  `ids` and, with `protect`, keeps them alive until a health add watching them
  calls its reinforcements. A miss spawns `trap_ids` and the point returns once
  they fall. `after` opens a point once an earlier one passed and its spawns
  fell. A crediting point also waits for every stage. Points that credit an aim
  must match its catalog count. That aim is credited by Lua alone. Adds may
  trigger `on: aim` (the point aim `aim_slot` is done) or `on: point` (point
  `point` passed and its spawns fell).
- `supply` lists ambient hostiles whose defeats grant charges up to `maximum`.
  They return once all have fallen. Without `command`, the charges let a
  `needs_supply` point be searched. `command` names a content command
  variation and requires `reveal`. With it, each use on a decoy spends a
  charge: a real pair shows its true form, a false one turns on the user.
- `survive` (kill_all) holds a defense: its clock runs only while the owner
  stands within `radius` of the point, `waves` spawn one random choice each at
  `at` seconds of that clock, and after `seconds` the `final` attack, which
  must hold every roster member, spawns. Survive rows use the
  `PrivateGLBattleSurviveNormal` Director and content-command rows
  `PrivateGLBattleDetectNormal`.

`getGuildleveData` publishes the blocks with 1-based aim, marker, stage and
point indices. `spawnIds` holds only what spawns at the start.

Leve enemies drop items like field mobs. One whose template carries no `loot`
rolls its actor class's row in `data/content_mob_drops.yaml`. The roll uses
the stock loot path: the attacker must be inside the run as its owner or an
admitted helper, and a party shares the drops only with members inside the
run. A kill by an allied NPC rolls for the player it credits. A starter who
left the run's party is outside it, and only players inside the run set the
level gap that withholds shards and crystals. These drops are separate from
the `drops` block, whose items count toward the aim.

The camp entry creates the owned Guildleve Director first. It is refused while
the player owns an unfinished content area, because no field could open beside
it. In the retained retail activation of a Guildleve the Director receives its
start time with no client event start that names it
(`xivl-captures:studies/regional-guildleve-publisher-contract/derived/timeline.csv`,
stages `director-actor-add` and `director-start-time`, with
`director_event_census` in `derived/accounting.json`). So the Director's `main`
hook starts the run. It waits three seconds, past the camp event and any other
event the player has open. A player who has changed zone or entered a private
area by then keeps the attempt accepted, and the Director ends without resuming
the hook. Otherwise the hook saves the accepted attempt as active and calls
`zone:createGuildleveContentArea(player, guildleveDirector)`. The player stays in
the zone the camp stands in. No private area is entered and no zone change
occurs. The factory derives the authored content name and route from the
canonical definition. It owns a separate `Guildleve/GuildleveContentArea`
Director and an in-place area record. The record's instance slot only bands
the actor ids, and its members keep the public stamps. Its enemies are
dynamic actors of the public zone: everyone in range sees them, and the owner
and admitted party members receive their spawns at any distance. They despawn
when the Guildleve ends, is abandoned, fails or times out, or the owner leaves
the zone or logs out. CALIBRATION: the shared area Director uses the
`/Director/Quest/QuestDirectorMan0g001` client class, which the retail capture
does not establish for it. No zone-in carries it, so it spawns to the
owner's client when the run starts, ahead of the notice kick that names it, and
to each member as it joins. Its removal reaches the owner when the area
finishes and each member when it leaves the run.

The Director's event watches for the run's result. A client that refuses the
notice kick opens no event, so the server calls the Director's `onNoticeRefused`
hook, which starts the same watcher without one.

The notice kick carries false as its first Boolean. A true flag stages a client
Notice target and the client refuses commands while it is set. The Director's
event runs no client function and stays open for the whole run, so nothing
would clear it.

A Guildleve Director under `/Director/Guildleve/` publishes six integers after
its class path and five false Booleans in the 0x00CC initializer: the Director
ID, the Guildleve ID, the aetheryte location and the extra-marker X, Y and Z.
Retail 12487 sends `20005, 12487, 6, 0, 0, 0`
(`xivl-captures:studies/regional-guildleve-publisher-contract/README.md`;
`xivl-client-scripts:docs/guildleve-initializer-arguments.md`;
`xivl-decomp:docs/net/guildleve-initializer-route.md`). The server sends the
row's border ID (20005 for 12487, the one retained observation), the accepted
Guildleve ID, the aetheryte sheet's location column and zero markers. The
retail meaning of the first, third and last three values is not established.

Every zone-in that projects a started Guildleve Director sends its aims,
markers, signal and start time again right after the spawn. The client may still
be loading and leave the tracker closed, and an unchanged value does not reopen
it. Three seconds after ZoneInComplete (CALIBRATION) the server sends one aim
count changed and then the held count, preferring a hidden row, for the owner
and for party members.

A spawned leve aim uses an actor class that shows the catalog monster's name.
Where no source places that monster in the leve's zone, the aim still spawns
the class of that name, at rows on the leve markers. These positions and the
class choice are CALIBRATION, as are the pool's combat and detection values.
The catalog's leve dodo (display 3000009) is the actor class 9111237, which
shows that name and the dodo model. Arges and Brontes (leve 1020), Toadsquatter
Femomo (leve 1109) and the amateur footpad and raider (leve 11661) are the
classes of the same names. The class paths and property flags of these classes
are CALIBRATION: each takes the path of a sibling class of its family and the
guildleve enemy flags, and the migration `009_guildleve_exact_name_actor_classes`
carries them into an existing database.
The amateur highwayman (leve 10863) takes the same CALIBRATION through
`021_guildleve_highwayman_actor_class`.
A leve with an aim that has no usable class of that name is held back whole by
`held_back: true` in its placement. The publisher never offers a held back
leve, the GM `accept` and `start` verbs and the camp refuse it, and the native
Director and content-area creation return nothing for it. The Lua data row
reports `heldBack`. An attempt accepted before the hold stays in the journal
and can be abandoned, failed or claimed.

The held set is every placement whose aims use the leve dodo class 9111237.
The client sheet names each of these rows `dummy` with its placeholder flag,
and no retail or wiki entry exists for them. Their class and roster data stay in
the placement so a real source can fill them, and a test requires the held set
to equal the set of placements that use that class.

A hostile leve enemy attacks on its own. It detects by sight, whatever senses
its pool lists, and follows the normal range, level and Stealth rules in
[Mob population](../gameplay/mob-population.md): it ignores a player more than
ten levels above it. A player outside the run is not detected. Allies never
detect this way. The choice of sight is CALIBRATION.

A leve enemy also leashes and resets as a field monster does (CALIBRATION).
More than 50 yalms from its post it drops the fight, walks home and recovers
its HP, and it walks home when a fight ends elsewhere. A fight the leve script
starts has no leash, since its enemy may stand far from the player. A fleeing
runner's post moves with it.

A leve enemy or ally is targetable and named only when its actor class carries
a class path and property flags. The values on the 228xxxx and 229xxxx rows are
CALIBRATION.

The client declares start time and signal as separate work updates and raises
its leve start notice only for a start time sent under `guildleveWork/start`.
Start time is always sent there and the signal under `guildleveWork/signal`.
While the clock runs, start time goes first so that a finish signal arrives
while it is still positive. Completion sends the finish signal and then clears
start time
(`xivl-client-scripts:docs/content-director-ui-contracts.md`, Guildleve and
request directors, and
`xivl-captures:studies/property-stream-hash-catalog/derived/property-records.csv`,
`party_battle_leve.pcapng` frames 122 and 3374, where the target name follows
the records it covers).

A saved completion raises the completion notice before the finish signal: a
0x0133 `attention` data packet and world master message 50023, both with the
Guildleve ID
(`xivl-captures:docs/guildleve-12487-observed-lifecycle.md#completion-notice`).
CALIBRATION: the owner and every connected area participant receive it,
including helpers with no accepted leve. The retained capture shows one
recipient only.

Bearded Rock's registered clear definitions cover IDs 2, 3, 4, 10801, 10802,
10821, 10822, and 10825 through 10835. Each route creates its exact authored
hostile targets and three friendly circle anchors through the shared
Battlecraft hooks. Native death dispatch verifies the owned source projection, area,
Director, attempt and registration before saving all four bounded aim counters.
Explicit target IDs distinguish aims that use the same actor class. Catalog
objective codes require their placement's explicit opt-in. Lua cannot replace
those counters with a generic remaining-mob total.

Progress retains the actual owned death times through a failed or uncertain
save. Once the final progress save is known, the terminal snapshot uses the
last supported death time and saves before sending the result signal. A saved clear creates the registered Guildleve WarpPoint at the
owner's current position and retains the area until its reward/return
event. The event claims the exact persisted attempt before showing its gil quote.
Returning to camp uses the selected camp override and the calibrated 3-5 landing
band. Remaining in place releases the area where the owner stands.
Cancelled return menus retain the area for another attempt.
CALIBRATION: leaving the result point, by returning to camp or by remaining,
restores a living player's HP and MP and sends message 50028. A knocked out
player leaves without the restore, and a cancelled menu restores nothing.
Completed unclaimed
quotes are also recovered through public parent or linked-child aetherytes.
CALIBRATION: while a finished run is unclaimed, an aetheryte talk claims its saved
quote and closes the run in place of the active-run menu. A refused claim leaves
the run and its result point in place.
Other placement records become executable only through their own
explicit definitions and consumed content scripts.

Guildleves 10823 and 10824 use the same roster owner for calibrated Plague Rat
Tooth and Floatstone acquisition. Their placed targets save one item with
quality zero and journal progress together. An uncertain save reply is
resolved from the existing receipt. Claim and failed-attempt cleanup consume
only the linked output instances.

Black Brush Battlecraft definitions use the shared `content/Battlecraft` route.
Their clear and item acquisition populations retain the authored target
classes, spawn identities and circle anchors. The placement's `camp_override`
selects Black Brush for entries whose static catalog camp differs. The catalog
row remains the metadata authority.

Skull Valley's registered Battlecraft routes use the same owned clear and
acquisition rosters, with exact target IDs separating repeated classes across
aims. The acquisition route links Scalepuk Talon and Bat Skin to their distinct
catalog aims. Its ordered interaction routes create the five authored Populace
sources through `content/Stages`. Exact live source events save a stage prefix
before the terminal result, and retries preserve the saved event time.

Bearded Rock's registered tutorial routes use the authored three-stage
Populace sequence through the shared Tutorial Director and `content/Stages`.
Tutorial receipts use aim slot 255 and leave catalog aim counters unchanged.
Exact stage completion saves the terminal result and its 50 gil / 250 EXP
quote before its signal, with the same source, replay and terminal retry fences.

Emerald Moss's registered Battlecraft routes use their exact owned clear and
acquisition rosters. The authored Emerald Moss overrides route through the same
parent and Treespeak child while preserving their catalog camp IDs. Cogwheel
Ore receipts belong to their exact three source targets. Terminal retries use
the saved completion time and claim or failure consumes those receipts.

Bloodshore's registered Battlecraft routes retain their owned clear rosters,
Mixed item objective and ordered Collection sources. The five Red Landtrap Vine
events use their exact source IDs and marker order, with one item per event.
Exact receipt identity, ordered progress,
completion time, claim and failure cleanup belong to the shared native owners.

## Objective counters

The leve execution widget draws up to four objective rows from the Director's
`aimNum`, `aimNumNow` and `uiState` work values. A `uiState` of 0 hides the row,
1 shows it and 2 shows it cleared
(`xivl-client-scripts:docs/content-director-ui-contracts.md`, Guildleve
execution widget rows). A row redraws when its `aimNumNow` or `uiState` changes,
so both travel in the same work update. The retained 12487 capture writes 1 on
its active rows and 2 with the count that reaches a row's target
(`xivl-captures:docs/guildleve-12487-observed-lifecycle.md`).

Any regional Director shows a row whose target is above zero. A shown row
holds 1 while its count is below the target and 2 once the count reaches it.
Which rows show follows the placement's objective mode:

| Objective mode | Rows shown |
| --- | --- |
| `kill_all` | Every kill target. Point aims and ally aims stay at 0. |
| `kill_for_items`, `collect`, `gather_items` | Item rows, on `PrivateGLBattleGatherNormal` and `PrivateGLBattleOrbNormal`, which label them from the catalog item. |
| `kill_and_collect` | The kill rows. The collected item row stays at 0. |
| `gather_points` | Point rows, on `PrivateGLHarvestFindPoint`, which labels them from the sheet's word text. |
| `interact`, `tutorial` | None. |

Every `gather_points` leve runs on `PrivateGLHarvestFindPoint`. This Director
class is an inference from the row layout
(`xivl-client-data:docs/guildleve-objective-columns.md`,
`xivl-client-scripts:docs/guildleve-objective-rows-by-director.md`).

Zone-in, relog and party mirroring send the held counts and states again.

A `kill_for_items` leve of catalog objective 10051 runs on
`PrivateGLBattleOrbNormal`, and every other item leve on
`PrivateGLBattleGatherNormal`. Retail shows OrbNormal for 12487
(`xivl-captures:docs/guildleve-12487-observed-lifecycle.md`). The Director
class of every other item leve is an inference from the row labels
(`xivl-client-scripts:docs/guildleve-gather-normal-contract.md`).

`PrivateGLBattleDetectNormal` and `PrivateGLBattleSurviveNormal` add a fifth
row from their own work values
(`xivl-client-scripts:docs/content-director-ui-contracts.md`): `detectNumber`,
or `surviveTime`, `surviveStartTime` and `surviveStop`. `surviveStartTime` is
the seconds from the run start to the update that set the clock. A defense
sends its full time, stopped, before the owner reaches the circle. No retail
capture covers either row.

`PrivateGLBattleRoundNormal` also adds a fifth row
(`xivl-client-scripts:docs/guildleve-objective-rows-by-director.md`). The round
leves of catalog objective 10081 send `roundNumber` and `roundNumberMax`, the
locations reached and their total. The Director class and the counted values are
inferences from the row layout, and no retail capture covers the row.

`PrivateGLBattleHuntNormal` adds a fifth row that shows the item of label index
4 and `searchNumber`
(`xivl-client-scripts:docs/guildleve-objective-rows-by-director.md`, Row 5).
Guildleves 10929 and 11729 have a supply without a content command, whose
charge opens the search points, and their catalog rows carry that item. They
run on this Director and send the held charges, starting at 0. The Director
class (`xivl-client-data:docs/guildleve-objective-columns.md`, Inferred layout
fit) and the counted value are inferences, and no retail capture covers the row.

## Active-run menu

Choosing a star level at the camp creates the Director at that level. Each
star above one raises every enemy's level by three when it spawns, and its
battle parameters follow the raised level. A faction Guildleve offers no star
choice: it runs at one star, its enemies are three levels up, and the leve
data reports `fixedDifficulty`. CALIBRATION: the faction battlefields 1001-1010,
1101-1110 and 1201-1213 add 8% HP and MP and 3% attack per player beyond two.
Attack stands in for damage dealt, which has no enemy modifier. The aetheryte
menu of a running combat Guildleve offers lower difficulty to the owner. The
client replies with a star level below the current one, and
`lowerGuildleveDifficulty` applies it: living enemies drop to the new star's
level and keep their share of HP and MP, later spawns read it, and every member
receives message 50081. A lowering or a join rescale republishes each living
enemy's level and HP to the run members who already see it. Participants,
faction runs and Fieldcraft runs, which bind each gathering source to the
starting level, are not offered the choice.

The camp asks a party member who can join the leader's running Guildleve with
`eventGLJoin` before it joins. Declining opens the ordinary leve list.
`player:joinLeaderGuildleve(true)` reports whether the member could join
without joining. The camp detail shows the levequest gil as the gil item, the
first offer item, the faction and whether the player has claimed the Guildleve.

Guardian's Aspect is not offered. Every member joins as a helper. The menu's
leve link choice is shown at the camp, parent or child aetheryte, to a member
who holds the same accepted Guildleve and is not yet linked.
`player:linkLeaderGuildleve(true)` reports whether the member can link. Choice 2
calls `player:linkLeaderGuildleve()`, which starts the member's own attempt and
sends message 50080 with the Guildleve and the member to the member and the
party. CALIBRATION: a faction Guildleve, with its fixed difficulty, takes no
link. The Favor balance and the guild-mark class have no persisted owner, so
the menu sends zero for each. Faction standing and the credit reward are
filled for a Guildleve that pays credits. See Faction Guildleves.

## Rewards

CALIBRATION: `data/guildleve_rewards.yaml` holds each Guildleve's levequest
gil and its optional completion, difficulty bonus and faction bonus gil. The
accept freezes the levequest gil and the one-star EXP as the journal quote.
The saved completion replaces that quote with the final reward at the run's
current stars, so a lowered run pays and shows the lowered value:

- EXP is `(600 + 140 * level + 45 * objectives) * (1 + 0.15 * (stars - 1)) * (1 + 0.12 * early)`,
  where `early` is the share of the time limit left (0 to 1) and objectives
  count the aims, from 1 to 10.
- Completion gil without a row value is `30 + 3 * level + 8 * (stars - 1) + 25 * early`.
- A Guildleve that pays faction credits without a row value earns
  `12 + 4 * (stars - 1) + 10 * early` faction bonus gil.
- Each member who chose leve link adds 5% to every part of a full share. A
  faction run takes no link bonus.
- A history bonus Guildleve adds its saved percent to the gil and EXP.

A helper, a member who did not link, is paid the helper share at completion:
the completion gil and EXP at the run's stars and clear time, without the link
bonus, in one transaction, with message 25031 for the gil. A save that did
not commit is retried while the run lasts. An unknown outcome is not paid
again. There is no claim step for a helper.

The leve owner and each linked member are paid the EXP at completion, in the
transaction that saves the completed attempt, to the class active at the first
save of that completion. Message 33921 follows the completion notice. A
completion whose EXP cannot be applied still saves, and the claim pays that EXP.

The claim pays the saved gil, and the EXP only when completion did not pay it,
and grants the publisher's offer items in the same transaction. A confirmed claim that paid gil sends message 33931 with
the amount. An offer item that does not fit, or a rare or exclusive
non-currency item already held, refuses the claim before anything changes: a
full inventory sends message 60022, and a held item sends 40279 with the item.
The reward window fills the retained client slots: elapsed seconds, completion gil, difficulty bonus, faction, faction bonus,
credits, the levequest gil as the gil item, the first offer item and the
1-based stars (`xivl-client-scripts:docs/reward-widget-result-contracts.md`,
"Retained received value"). The elapsed seconds are the run's clear time. A
completed attempt saves it, so the camp aetheryte claim and the result point
show the same value.

A claimed reward advances the levequest achievements. A regional claim counts
toward 1014-1020, a faction claim toward 1028-1031 and a local delivery toward
1021-1027. Claimed, delivered and helper gil counts toward 401-406. Bonus
coffer gil does not count. The counts follow the client's `xtx_achievement`
text. DESIGN: a faction levequest counts in its own family only. Progress is
saved after the claim commits, and earlier claims are not counted.

## Party play

CALIBRATION: a World-confirmed party member can use the leader's camp entry to
join its running Battlecraft or Fieldcraft area. Local crafting leves stay solo. The
owner's live roster and attempt retain authority. Shared kills and ordered
interactions advance that attempt. Owner journal, inventory and Director
packets target the owner.
Participant Directors project shared state and do not own the run.
Fieldcraft gathering points reserve access to one player until completion or
cancellation. Eligible members advance shared progress through their own
gathering receipts. A helper can gather without receiving a journal attempt.
A pending gather receipt retries until it settles, except that a session whose
login a newer one superseded drops it, so the suspended session can end.

A member joins the in-zone run without any zone change: it receives the owner's
Directors and the duty content group, which is also what makes the client draw
the duty nameplate icon (`xivl-decomp:docs/actor/player-nameplate-icons.md`),
and it holds every live enemy at any distance. The owner receives the same
content group when the area starts. Only the run's party may engage the enemies.
The levequest content group carries only its Director, so the client's party
commands and player search stay available during the run.

CALIBRATION: an entrant who links its matching accepted journal from the camp
menu starts its own attempt and receives shared progress and a terminal result.
Helpers share the area without a journal grant. Each enrolled chest recipient
claims the selected quote through a separate character-bound receipt. Each
player present beyond the first adds 5% to the ordinary chest chance, up to 15%,
and a Guildleve with a captured chest position places the chest there instead of
beside the completing player.
A nonleader abandoning or leaving fails only that member's active attempt.
Saved completions are retained. A pending terminal save retries before
that member detaches. Unrelated members can leave independently.

CALIBRATION: a leader leaving the participation party is removed from
participation without abandoning the run. The remaining participants continue.
The run ends when its last participant leaves, with no leader grace.

CALIBRATION: a disconnected player is suspended and retains a map-local
reservation. A five-minute grace deadline starts only when no participant
remains on the field and is capped at the leve time limit. An occupied field
has no disconnect deadline. Returning to the field clears an unexpired grace.
This also applies to a solo regional leve.

CALIBRATION: reconnecting players resume across a fresh session registration
when the map-local reservation exists, its grace has not expired, the leve is
running, and they still belong to the participation party. A map server restart
discards reservations. Cache resynchronizes on reload. While the owner is
suspended the enemies leave the zone's view but keep their state. They are shown
again when the owner resumes. Knocked-out
members stay where they fell on party leave and teardown until their own Return.

## Regional journal persistence

`RequestInformationCommand` handles `commandRequest('activegl', journalIndex)`
for Regional Levequests. The client index is an integer from 1 through 8.
`player:getRegionalGuildleveJournalDetail(journalIndex - 1)` resolves the
player's zero-based journal slot and uses the publisher's reward lookup for the
item slots.
The 0x0133 reply is `requestedData, activegl, journalIndex, A1, ..., A8`.
The client discards the echoed index before calling `setDetailData`.

| Value | Regional detail presentation |
|---|---|
| A1 | The accrued allowance of a Failed entry, 0 for any other state |
| A2 | 0 |
| A3/A4 | Gil item 1000001 and the journal gil reward, the quote the claim pays |
| A5/A6 | First non-gil publisher reward item and quantity, or 0/0 |
| A7 | 0, hiding the evaluation |
| A8 | false, hiding the stage icon |

CALIBRATION: zero A2, evaluation suppression and stage-icon
suppression are presentation choices. The A1 allowance is read without saving
the accrual and greys no button on a level or director refusal. The reward items retain their existing
publisher calibration. Invalid names, invalid indices and empty slots return
zero detail values and a false stage-icon flag. Every request ends its event.
The positional client contract is
`xivl-client-scripts:docs/guildleve-journal-lifecycle.md`, "Type-1 detail payload",
and `xivl-client-scripts:docs/quest-event-client-contracts.md:958-968`.

The Journal's history button sends `commandRequest('glHist')` alone. The 0x0133
reply is `requestedData, glHist, 0, id1, ..., id8`. The client drops the value
after the tag and fills its eight buttons from the ids, with 0 for an empty one
(`xivl-client-scripts:docs/guildleve-history-window-contract.md`, Reply route).
`player:getGuildleveHistoryIds()` lists the Failed and claimed Completed
entries in journal slot order, the same entries the publisher's history bonus
counts. Listing those entries in that order is an inference, since the client
fixes neither. Local leve ids are left out of the reply. The client can draw
ids above 120000, but no evidence shows whether retail history held them.

`startGuildleve`, objective progress, `endGuildleve`, and `abandonGuildleve`
resolve the exact character, slot, Guildleve identity, and attempt under a
database lock before projecting the change. Progress cannot decrease or exceed
the accepted attempt's targets. A missing, stale, or ambiguous row fails closed.

The native area binds that same attempt and master Director. Completion signals,
reward claims, and content teardown require the saved terminal journal
state. A failed terminal write holds its frozen outcome for retry. Session loss
reload fails an active attempt. Areas and terminal retry intent are
not reconstructed across admission.

A Return or Teleport out of a running area ends the attempt before the
transfer. An active attempt saves as failed. A frozen terminal outcome
saves as frozen, and a saved result is kept. The area and its master
Director then close. If any step fails, the warp is refused. The player stays
where they are, and no Return timer or anima is spent.

Guildleve 10889 uses the typed `interact` placement through
`content/Stages`. Its five Populace sources credit only the next stage
of the owned attempt. Native event dispatch validates the canonical source,
private area, master Director and live registration before saving an
ordinal receipt and journal aims together. Duplicate events read the saved
prefix. Normal Populace default talk retains its existing routing.

The content update reconciles the saved prefix before timeout. A completed
prefix uses its final receipt time for the terminal snapshot, including after
an unknown stage save reply. A database failure holds the result. The terminal
transaction removes interaction receipts on completion or failure. Admission
uses that same failure owner.

Guildleve 5 uses the calibrated `tutorial` placement through the
same source owner. Its three non-item stages preserve zero catalog aims.
Only the complete ordered prefix can save the terminal result.


The `collect` mode runs through the same owned Populace caller and ordered
stage prefix, and each stage adds one isolated item instance in the journal
transaction. Replayed stages read that saved prefix and inventory snapshot. The
stage receipt retains the exact item instance and quantity through terminal
save. Reward claim, failure and interrupted-attempt admission consume only
those outputs. A lost reply holds inventory operations until native reload
applies the saved snapshot. Lua creates the sources and signals the saved
result. It does not grant stage items. No shipped placement uses this mode, and
its tests run on fixture placements.

Guildleves 10863, 10864 and 11643 use `kill_for_items` with the enemy parties
of the objective text. The drop chance, the positions and the beetle class are
CALIBRATION.

## Regional publisher menu

The regional publisher answers each paid accept in the order card, detail,
worldMaster message 50152 naming the leve, `eventTalkAfterOffer`, then message
50141 with the remaining allowance (`xivl-captures:derived/payload_samples.json`,
0x0167). A paid retry sends the same lines, which no capture covers. An empty allowance sends message 50142. A full eight-slot journal
answers `talkOfferMaxOver`. Only a saved native acceptance charges or
announces a balance. The GM accept charges the same one allowance and refuses
the same way, and the GM reset restores one allowance after abandoning a running
attempt.

The clerk speaks its own `populaceGuildlevePublisher` rows in the log with log
type 35 and its display name: row 13 before the first card list of a pack, row
14 before the first detail, row 21 in place of row 13 when every card has been
taken, and row 20 on closing the menu after a paid accept. A paid accept empties
the card, which is then sent as 0. `eventTalkType` argument 2 is true only on
the first menu, so the opening speech plays once. Speaking these rows for
faction, Fieldcraft and tutorial packs, and row 20 after a menu that a capture
does not cover, extends the retail observation. Emptying the card after a paid retry is
the same kind of extension.

The history evaluation results (4 and 5) first ask
`player:getGuildleveHistoryBonus()`. With six to eight history entries it offers
one bonus Guildleve through `eventGLChangeDetail`, whose arguments after 0 are
the Guildleve, the bonus percent, the two reward items and counts, the faction
and whether it was claimed before. The client passes them on to the detail
widget's boost-point and reward slots
(`xivl-client-scripts:docs/guildleve-journal-lifecycle.md`, "Detail selectors
and map navigation"). A confirmed offer calls
`player:acceptGuildleveHistoryBonus(guildleveId)`: one transaction clears the
history, accepts the Guildleve for one allowance and saves its bonus,
followed by `eventTalkAfterOffer` and message 50141, or message 50142 for an
empty allowance. A declined offer keeps the history. CALIBRATION: the
candidates are the publisher's regional and Fieldcraft packs, held leves and
faction leves excluded, up to the offer level, ten more with eight entries.
Each scores its level less ten per level away from the player's highest class
level, plus 5, 3 and 2 for each history entry sharing its border, objective
and location. The lower ID wins a tie. The bonus is 10% plus 5% per entry above
six, plus 5% each for three distinct objectives, three distinct locations or one
shared border, and 5% or 10% at a highest level of 30 or 50.

Without a bonus offer the publisher answers `eventHistoryleveCannot` and the
history is left as it is, so fewer than six entries keep counting toward the
trade. The clear inside an accepted offer covers every Failed entry and every
claimed Completed entry, keeps a terminal receipt for each, and leaves Accepted,
Active and unclaimed Completed entries in place. The client slots are blanked
from the saved result, and the publisher re-reads its visit so stale retry
offers disappear. The Information (7) and Quit (8) results end the event.

The ninth argument of `eventTalkDetail` is nil. Any other value makes the
publisher speak a history bonus quote that the server does not pay
(`xivl-client-scripts:docs/guildleve-history-offer-bonus-quote.md`).

A held Failed card asks `askRetryRegionalleve`. Result 1 runs the paid Retry.
Result 2 with a confirmed abandon prompt calls `player:returnRegionalGuildleve`,
which removes that Failed entry in one transaction, keeps its terminal receipt
and blanks the client slot. The publisher then re-reads its visit and returns
to the menu. The return is refused while a director for that Guildleve
remains, and a refused return is reported in chat.

The Journal Break button on a regional entry (command 24241, subindex 2) runs
`player:breakRegionalGuildleve` in the same kind of transaction. It removes an
entry that is Failed, Accepted and never started, or Completed with its reward
claimed. A Failed or Completed entry keeps its terminal receipt and an unstarted
one writes none. The break refunds no allowance, faction credits or reward.
An Active entry, an unclaimed Completed entry, and any entry whose director
still exists are refused and reported in chat. Replaying the request finds no
entry and changes nothing. Breaking an Accepted history bonus entry forfeits
the bonus.

The Journal Retry button on a regional entry (command 24241, subindex 4) runs
`player:retryRegionalGuildleve`. It restarts only a Failed entry, as the
publisher Retry does. It spends one allowance and no faction credits, keeps the
earlier receipt, raises the attempt count by one, resets progress and takes a
fresh reward quote when the leve has one. It carries no history bonus. The leve
must pass the publisher level gate. An empty allowance answers the worldMaster
50142 line with nothing spent, success answers 50141 with the remaining
allowance and any other refusal is reported in chat. Retry is refused while a
director for that Guildleve remains or a terminal or reward save is pending.
The transaction names the attempt count the client holds. A repeat request
finds the entry Accepted and charges nothing, and a committed Retry whose reply
was lost returns the saved entry uncharged.

Every pack belongs to one counter entry. Battlecraft (result 1) asks for a camp
pack. Miner, Botanist and Fisher (results 0x15, 0x16, 0x17) ask for that class's
camp pack. Tutorial (result 6) shows its single card directly. The Tutorial
entry is shown only while the visit has a tutorial pack. Otherwise result 6
only returns to the menu. Pack ids per publisher: 1-7 battlecraft, 8 tutorial, 31-33
Miner, 41-43 Botanist and 51-53 Fisher, offset by 100 for Ul'dah and 200 for
Gridania. The camp grouping is calibration. Faction packs belong to the
Broken Blade, Azeyma's Shields and Horn and Hand counters, results 0x29, 0x2A
and 0x2B. No client trace confirms those results yet. Faction packs use ids
base + 60 + 10 * (faction - 1) + tier, with tier 1 to 4 for ranks 20, 30, 40
and 50. The menu passes the player's level as A1 and the three faction
balances as A3-A5. A faction result shows that faction's cards of the level
the submenu returns second, or 20 without one, directly in `eventTalkCard`,
without a pack choice. Results 44 to 52 show fixed sets of that faction's
cards, and 47, 51 and 52 show each faction's set in turn. The A1, A3-A5 and
44-52 values are calibration. The offer card shows the gil of the quote an
accept would freeze: the held attempt's own quote, or the leve's regional
quote. The detail and the claim read the same journal quote.

A Guildleve identity registered without a content script is refused at the camp
before any presentation, because it has nothing to spawn.

## Faction Guildleves

A placement with a `faction` block runs on the ordinary kill_all or
kill_for_items Director and keeps the star difficulty menu. Credits live in
`chara_faction_credits` (character, faction 1 to 3, credits capped at 9999).
A fresh accept takes `credit_cost` credits in the accept transaction and
refuses with `noCredits` when the balance is short, before the allowance is
spent. A held attempt and a paid Retry never charge credits, and a failed
accept leaves the balance untouched. The claim awards credits inside the
exactly-once claim transaction, only for the first claimed completion of that
Guildleve, and the balance never exceeds the cap. A faction placement awards its
`credit_reward`. CALIBRATION: a regional Guildleve matched to a faction by its
catalog objective or authority awards 10 credits to that faction. Every other
Guildleve awards none. The first-completion read runs inside the claim
transaction and a failed read aborts the claim. The GM accept charges credits
like the publisher.

`visitGuildlevePublisher()` adds `faction[1..3]` (`firstPack`, `lastPack`) and
`credits[1..3]`. Each offer carries `creditCost`, and the accept result carries
`creditsSpent`. `getGuildleveData` adds `factionId`, `factionCreditReward` and
`factionCreditCost` for a faction placement. It adds `factionId` and
`factionCreditReward` also for a regional Guildleve matched to a faction.
`player:getFactionCredits(factionId)` returns the balance, or nil for an
unknown faction. `player:hasClaimedGuildleve(guildleveId)` tells whether the
player has a claimed completion, so the play menu and the start dialog show a
credit reward of zero once the Guildleve was claimed before. The publisher
menu's choice-control slots stay fixed. A visit with credits reports the
balances in chat.

## Local definition registry

The local catalog uses the same `bahamut.guildleve` identity namespace and
`_byId` definition registry, with separate typed metadata in `_localCatalog`.
`sql/passive_guildleve_craft.sql` is the catalog: its class-1 rows are inert
and have no definition, and every other row is a published commission with one
definition in `scripts/guildleves/local.lua`. That table lists
enum symbols (`bahamut.guildleve.A_BLIND_FOOL`) and a loop calls
`Guildleve:new(id)` for each, giving every definition the shared recipe
filter. A commission gets its own file only once it gains behavior of its own.
A definition's source is its loading file, so no registry file assigns one.
Codegen reads the table, ignoring Lua comments and string contents, and accepts
only `bahamut.guildleve.<SYMBOL>` entries that resolve through the enum pins.
It requires an entry for every published id and none for an inert id, and
refuses duplicate ids and unknown symbols.

Startup cannot validate a definition, because the typed catalog arrives
later. When the map runtime installs the native catalog, registry validation binds each definition to its
catalog record and takes its class from that record. An id with no catalog
record, an inert id, a definition whose class differs from its record and an
incomplete variant record fail validation, and map startup stops. Loading
order does not choose a winning duplicate. Reloading the table clears all of
its definitions through the existing registry cleanup owner and registers them
again.

`bahamut.guildleve.validateLocalDefinitions(false)` validates the registered
definitions. Passing `true` additionally requires a definition with its recipe
filter for every catalog row whose class is not 1. This validates registry
completeness. It does not prove objective execution, accepted-attempt
ownership or reward flow. The map runtime runs complete validation when it
installs the catalog and on every eligibility lookup. The validated complete
set enables offers for all eight crafting classes together. An incomplete
set refuses publisher acceptance, synthesis, Retry and turn-in.

## Local publisher menus

Tmokkri, Tierney and Eustace use `PopulacePassiveGLPublisher.lua` through their
normal production talk events. The script presents Welcome with the saved
allowance balance, then class pack, rank band and offer cards. Pack positions
1-8 select classes 29-36. Rank positions 1-3 display lower bounds 1/20/40.
The client contract
(xivl-client-scripts:docs/local-guildleve-publisher-contract.md) owns these
mappings and callback signatures.

`askOfferQuest` receives eight IDs with zero-filled holes and unused argument 2
set to 2. A positive result identifies its original card slot after client detail
confirmation. Nil backs out one menu, while -1 declines detail without acceptance.
An accept sends worldMaster 50152 naming the leve before `talkOfferDecide` and
50141 with the remaining allowance after it.
Slots 1-4 and 5-8 retain variant selectors 1-4. Native presentation binds each
card to its exact persisted class/level pack, variant slot and generation.

CALIBRATION: a variant belongs to level band 1-19, 20-39 or 40 and above by its
recommended level. The native service keeps its exact-level offer packs and
existing player-level-plus-five eligibility. When a band has more than eight
cards, native presentation selects up to two exact-level offer rows per variant.
It rotates those visible offer rows with the shared offer cycle, holding each selection
for the largest candidate count of any exact-level variant group in that class
and issuing location. This spans every candidate's native rotation period.
Failed owned variants take priority for paid Retry. Reopening within a cycle
does not reroll the underlying offers.

CALIBRATION: zero allowance, an unheld class, a full eight-slot local journal or
an already-held leve refuses fresh issuance with `talkOfferMaxOver`. A Failed
attempt can instead request paid Retry for the same variant and exact attempt
generation. The Retry prompt must return 1 before native acceptance runs.
Native transactions retain authority over allowance, journal slots, offer
generations and attempts. Lua only drives presentation and forwards the selected
identity. Only saved acceptance produces the journal update and Decide.
Disabled or incomplete readiness refuses without an allowance or offer visit.

## Local journal

A held local entry projects into the client work array at index 8 plus its slot:
`work.guildleveId` holds the leve id minus 120000, and `work.guildleveDone`
and `work.guildleveChecked` follow the attempt state
(`xivl-client-scripts:docs/guildleve-journal-lifecycle.md`):

| Attempt | `guildleveDone` | `guildleveChecked` |
| --- | ---: | ---: |
| Accepted | 0 | 0 |
| Active | 0 | 1 |
| Completed | 1 | 1 |
| Failed | 1 | 0 |

Player init, saved acceptance and Retry, a craft that starts or changes the
attempt, synthesis recovery, delivery and Break write these values with the slot
value. Break and delivery zero them. Slots past 7 and ids outside
120001-185535 project nothing. Retail sets `guildleveChecked` at the NPC
conversation before the first craft, which this mapping reaches one step later.

The journal detail request (command 24211, no map code) for a held local leve
is answered by `RequestQuestJournalCommand` with `qtdata`. A1 is the stored
variant. CALIBRATION: A3 is the items produced by the current attempt generation, A4 is the
attempts remaining and A5 is 1, which shows the progress rows. All three are 0
while the craft results cannot be read. A2 and A6 are 0. A7 is the accrued
Retry allowance for a Failed entry, read without a write, and 0 otherwise.

The Journal Retry button on a local entry (command 24241, subindex 5) runs
`player:retryLocalGuildleve`. It restarts only a Failed attempt for the same
variant and commission under the next generation, with the attempt budget reset
to the variant's, and spends one allowance. The held class and the publisher
level gate apply. Retry is refused in a private area and while a local save or
synthesis is pending. Old craft reservations close and their tokens are
refused. Supplies stay virtual, so nothing is granted or debited. An empty
allowance answers the worldMaster 50142 line with nothing spent, success
answers 50141 with the remaining allowance and any other refusal is reported
in chat. The transaction names the generation the client holds. A repeat request
finds the attempt Accepted and charges nothing, and a committed Retry whose
reply was lost returns the saved attempt uncharged.

## Local synthesis supplies

`filterLocalRecipes` checks the fresh owned attempt and variant. With no candidate
list, it reads the class recipe catalog and retains recipes for that variant's
objective item. This does not require the player's ingredients or crystals.

CALIBRATION: of those recipes, `filterLocalRecipes` keeps the ones where the
variant's attempts equal two more than the crafts needed, which is the objective
quantity divided by the recipe's result quantity and rounded up. It keeps the
whole list when no recipe fits. Several recipes can fit and all stay listed.

Native Begin validates the recipe and reserves an attempt before issuing a local
craft token. That token supplies the recipe's inputs outside normal inventory.
Explicit owned HQ replacements retain their package, slot and server item identity
and are debited in the successful result transaction. Normal synthesis still
requires and debits all recipe inputs. Owned NQ materials placed in supplied slots
count as supplied and are not debited. Paid Retry resets the attempt budget and
generation while preserving the variant. The next local start has full virtual
supplies, with no inventory grant or material debit for supplied inputs.

A regional run sends these worldMaster lines
(`xivl-captures:derived/payload_samples.json`, `party_battle_leve.pcapng`).
Applying one captured battle leve to every regional leve, field leves included,
is inferred.

| Moment | Text | Operands |
| --- | --- | --- |
| Activation, toast and line | 50022 | Leve id and star count |
| Activation, line | 50026 | Time limit in minutes |
| Saved objective item drop, toast and line | 50043 | Item id, quantity, count now and target |
| Search trap, toast and line | 50047 | Number of creatures spawned, inferred |
| Reward point spawned, line | 50029 | None |

The sheet row for 50022 prints `"<leve>" activated!`, followed by
` (Difficulty: <stars>)` when operand 2 is nonzero.

CALIBRATION: the owner and every connected area participant get line 50029 once
per run, as they get completion line 50023.

CALIBRATION: the owner and every connected area participant get the 50047 toast
and line once per trapped search.

A plain kill count sends no 50043, and neither does a mixed kill and item roster.

After a credited local craft whose appraisal is saved, the map sends worldMaster
40132 with that craft's increment and the running total, as a toast and then a
log line, ahead of progress line 40119 or 40121
(`xivl-captures:derived/payload_samples.json`, `local_leve_complete.pcapng`).
The log line is inferred from the toast and line pattern. A held appraisal sends
neither.

CALIBRATION: picking a local Guildleve in Requested Items mode sends `CraftJudge.confirmLeve`
with the leve, variant, objective item, items produced by the current attempt
generation, attempts remaining, 1 and 0. The produced count shows as "Items
Complete" and the 1 shows the progress block. Only a true reply accepts the leve.
Any other reply returns to the pick list.

CALIBRATION: after a synthesis, whether or not it was credited, including one the player
quits, `CraftJudge.askContinueLocalleve` shows the produced count, the target
and the remaining attempts. A refused start gets no prompt. Reply 1 starts the
next attempt with the same recipe and materials while the objective is open and
an attempt remains. Every other case returns to the start widget. After a craft
that selected an owned high-quality material, that yes instead opens the start
widget in Requested Items mode with the recipe's materials, so the player picks
the high-quality material again before any further debit.

## Testing

Guildleve content follows [test authoring](../ai_agents/test-authoring.md).
Data validation covers each executable definition's startup registration and,
for a regional definition, its exact Director class path. Regional dispatch
through `GuildleveCommon` and the supported behavior get one representative
test per framework path. A definition on an already covered path needs no new
behavior test. Identities with data only
require enum/codegen checks and exact catalog projection coverage, plus a
negative check proving they remain unregistered as executable content.

Run the applicable focused tests and complete suite from
[testing.md](../testing.md).

The Bentbranch Battlecraft set has 17 explicit definitions in Central Shroud.
Guildleves 12401, 12402, 12421, 12422, 12425-12435 consume the owned roster-clear
operation. Guildleves 12423 and 12424 use the same exact item-acquisition owner
as 10823 and 10824, with their authored target and circle-anchor records. All
17 content scripts use shared roster creation, update and abort hooks. The
eight catalog rows for 12402 and 12429-12435 retain their explicit Bentbranch
camp override. Guildleve 12487 runs on `PrivateGLBattleOrbNormal` with a
`points` block and two held adds that credit The Necrologos. The catalog stores
no target for that fourth row, and retail sets 2
(`xivl-captures:docs/guildleve-12487-observed-lifecycle.md`).

The Horizon Battlecraft set has 15 explicit definitions in Western Thanalan.
Guildleves 11661, 11662, 11665-11667 and 11669-11675 use owned roster clear.
Guildleves 11663 and 11664 use exact roster item acquisition. Guildleve 11668 combines
a source item receipt with owned roster clear. All rows retain their four aim
slots, targets, circles and Horizon camp route.

The Drybone Battlecraft set has 15 explicit definitions in Eastern Thanalan.
Guildleves 11641, 11642 and 11644-11655 use owned roster clear. Guildleve
11643 uses exact roster item acquisition. All rows retain their
four aim slots, targets, circles and Drybone camp route.

Fourteen Camp Tranquil Battlecraft definitions use their authored South Shroud
rosters. Guildleves 12461, 12462, 12465-12467 and 12469-12475 use owned
roster clear. Guildleves 12463 and 12464 use exact roster item acquisition. Each definition
retains its four aim slots, targets, circles and Camp Tranquil route.
