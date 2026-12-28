# Lua runtime

`LuaHost` owns the Lua state used by the map runtime. It opens the base,
package, coroutine, table, string, and math libraries, installs the LuaJIT bit
library, and adds the repository's `scripts/` root to `package.path`.

`os` is not opened. `player:getServerTime()` returns the host's UTC second,
the unit CharVar expiry uses. A quest can store it in a CharVar to time a
wait that must survive a logout.

## Startup load order

Startup walks run in this order:

1. `scripts/enum/`, non-recursive
2. `scripts/utils/`, non-recursive
3. `scripts/data/`, non-recursive
4. `scripts/combat/basic/`, non-recursive, when the directory exists (the stock tree has none)
5. `scripts/combat/`, non-recursive
6. `scripts/globals/`, recursive
7. actor templates under `scripts/actor_templates/`
8. `scripts/quests/`, recursive
9. `scripts/guildleves/`, recursive

Files are sorted by path within each walk. A missing directory is ignored.
Startup load failures are retained by `LuaHost` for callers to inspect.
Shared files in `enum`, `utils`, `data`, `combat`, and `globals` publish their
return value in `package.loaded`, or `true` when they return no value. Refer to
an earlier tier through its published namespace, such as `bahamut.combat`.
Use `require('globals/interaction/container')` for a dependency needed at load
time within the same tier, with a scripts-relative path and no extension. The
startup walk skips dependencies already loaded through that same key.

Actor template files are walked only under `populace/`, `object/`, `mapobj/`,
`retainer/`, and `mob/`. A returned table is registered by its script path.
A file that does not return a table remains available to lazy dispatch.

## Lazy loading

Zone trees are loaded on first use. Before a requested
`zones/<Zone>/...` script runs, the host executes `DefaultActions.lua` and then
the zone's sorted `npcs/` tree. Zone defaults populate the fallback registry.
Hooks for each NPC remain direct child scripts resolved by actor dispatch. The zone
walk runs once per `LuaHost`. Hot reload clears and reexecutes changed entries
separately.

Instance scripts under `instances/<category>/<Zone>/` load when dispatch
requests them. Their parent zone is pending first by the same zone loading
path.

## Dispatch and caching

Map dispatch installs the current runtime globals, resolves a logical script
path under `scripts/`, and calls `LoadScriptCached`. The first load executes the
file in its own environment with read access to Lua globals. If the file returns
a table, that table becomes the cache entry. Otherwise the file environment is
cached. Later dispatch reads hook functions directly from that entry.

Resuming a parked event coroutine installs the runtime globals again with that
coroutine's handle resolver before the script continues. Dispatches for other
actors run between the park and the resume, and a mob swing or an effect tick
installs the globals without a resolver. Without the reinstall the
continuation's `getWorldManager()` and `getWorldMaster()` calls would record
arguments no action maker accepts. A call whose maker rejects its arguments is
logged as a warning instead of being dropped silently.

Actor hooks resolve the registered base template first and then the child
script. A child hook overrides a base hook when both exist. Resolved functions,
including confirmed missing hooks, are cached. Script load failures are not.

## Load-order contract

Code at the top level may depend on definitions from an earlier startup tier.
A dependency in the same tier must be required explicitly when needed at load
time. Enums and generated data are ready before globals. Unit-test sandboxes
must provide that bootstrap and isolate any required modules.
Lazy scripts may depend on the completed startup registry, but startup code must
not depend on a zone or instance script having run.

Runtime hook files should return a function table. Files that define functions
in their private environment remain supported, but returned tables prevent
unrelated names at the top level from becoming dispatchable hooks.

Gathering and fishing data load once from `data/gathering.yaml` and
`data/fishing.yaml` into immutable native catalogs. The Lua reloader never
sees them, so a map restart is the only reload. Startup stops on a failed
configured module. Normal behavior files retain hot reload.

Shared-file reload reexecutes the file and publishes its new return value only
on success. Normal and GC stock data and the shop helper additionally validate
the stock before accepting a reload. Failure retains the previously accepted source.
Removing either required source makes subsequent map global setup fail. These
source changes retain normal coroutine cancellation. Settings reload preserves
stock and parked work. Stateful module and framework tables retain their identity while
replacing function members, so existing callers see reloaded implementations.
Battle catalog loading caches mapped action scripts and reads their static
[AoE overrides](../gameplay/combat-commands.md#lua-routing), whose shapes and origins
use `bahamut.aoeType` and `bahamut.aoeOrigin`. The optional `snapshot` boolean
defaults to true for a queued origin. False reads the origin at effect resolution.
The native metadata requires a map restart. Action functions retain hot reload
through the script cache.
Lua-source reload cancels registered parked coroutines from an older nonzero
script generation before attempting to load replacement code.

## Native handles

Native Lua handles store stable keys and resolve fields on each access,
including accesses through nested table proxies. A handle does not keep the
underlying object alive.

`handle:isValid()` returns whether the handle currently resolves. Calling a
method on a stale handle raises a Lua error table with `kind = 'stale_handle'`,
`code = 'LUA_HANDLE_STALE'`, and a `message` identifying the handle and method.
Unknown field lookups on a stale handle can return `nil`.

## Shared state

All player event scripts share one `lua_State`. A bare assignment inside a
script function writes the shared `_G`. A yielding call may then let another
player's coroutine replace that value.

Keep state for each player in locals or parameters. Declare a local before
sibling branches when the value is read after them. Table fields and module
constants at file scope are shared by design and do not follow this rule.

`tools/ci/check_lua_globals.py` rejects undeclared global writes inside script
functions. Run the checker directly to inspect failures:

```text
python -m tools.ci.check_lua_globals scripts --exclude scripts/tests
```

The test tree uses isolated specification environments.

## Thread ownership

The map Lua runtime runs on the map main thread only. Every recurring map job
(the IPC pump, the combat and runtime ticks, and the Lua hot-reload poll) is
scheduled on that thread, and hooks run from those jobs. Runtime state such as
the recipe history therefore needs no lock.

Two other threads exist and neither calls into the runtime. The ZMQ I/O thread
moves bytes through queues that the main thread drains. The Lua file watcher
thread only enqueues change events, which the main thread drains at the reload
poll. Code that runs off the main thread must hand its work to the main thread
the same way.

## Shared owners

| Owner | Responsibility |
| --- | --- |
| `globals/events.lua` | Bare client-event, wait, and signal verbs for event coroutines |
| `globals/trail.lua` | Trail followers that walk a scripted NPC along authored corners, exposed as `bahamut.trail` |
| `globals/interaction/content.lua` | `Content` base class and `Instance` subclass: run state by `area.runId`, declared area traits, default teardown |
| `globals/interaction/director.lua` | Director class and class-path registry |
| `globals/interaction/quest_transition.lua` | `Quest:transition` validation, reward admission and grant, and completion actions |
| `globals/interaction/quest_scene.lua` | Delegated scenes and the shared step, offer, turn-in, reward and content-entry handlers on `Quest` |
| `globals/interaction/quest_items.lua` | Quest key item issue and reissue, owned counts, quality-limited and key item removal, and the wanted notice grant, exposed as `bahamut.questItems` |
| `globals/interaction/quest_rewards.lua` | Quest reward admission and grants, exposed as `bahamut.questReward` |
| `globals/behest.lua` | `Behest` content class and its declared route, the encounter roll, enemy scaling and reward amounts; the rules and camp tables live in `data/behests.lua`, and `behests/standard.lua` spawns the waves |
| `globals/skirmish.lua` | `Skirmish` content class: the party gate, entry, encounter, outcome and the captain's and exit guides' talks, on `bahamut.skirmish`; the rules and isles live in `data/skirmishes.lua`, and `skirmishes/*.lua` return each isle's content |
| `globals/grand_company.lua` | Company seal balance, cap admission, seal grants, and the `partyMatches` check that a player and their party entrants all serve one company, on `bahamut.grandCompany` |
| `data/mob_behaviors.lua`, `globals/mobs/*.lua` | Mob class behavior declarations, `bahamut.mobBehaviors`: cohort, command conditions, selection and caster loop. Read once at startup and validated; a hot reload of them is refused until restart |
| `globals/ally.lua` | Content-group ally hooks, and the scripted companion's target pick and follow step, `bahamut.ally.assist` and `bahamut.ally.follow` |
| `globals/duty.lua` | Duty ally rules on `bahamut.duty`: ally and escort spawns, pack pull and taunt, assist, retarget, escort follow and the ally death hook, described in [instances](instances.md) |
| `globals/companion.lua` | The scenario companion's pack position by personality, exposed as `bahamut.companion.packPosition` |
| `globals/lifts.lua` | The floor menu of lift NPCs, exposed as `bahamut.lifts.askFloor`; each NPC keeps its authored landings |
| `globals/tutorial.lua` | OpeningDirector registration, opening stages, and tutorial login setup |
| `globals/city_guides.lua` | City guide Getting Started menus, exposed as `bahamut.cityGuides.talk`; menu events live in `data/city_guides.lua` |
| `globals/widgets.lua` | Tutorial user-data operations; IDs live in `enum/tutorial.lua` as `bahamut.tutorialId` |
| `globals/player.lua` | First-login equipment and shared player hooks, including the optional `onZoneInComplete` and `onClassLevelChanged` |
| `globals/actions.lua` | Lua action hook/result adapter for typed native action owners, and the callback tails `potencyHit`, `potencyHitAndStatus`, `selfStatus` and `noDamageStatus` on `bahamut.actions`; it carries no ability, status or spell ids |
| `globals/action_rules.lua` | Stage registry `bahamut.actionRules` the action adapter consults; class and job modules register their per-ability rules with it |
| `data/status_resistance.lua` | Status effect to ailment-resistance modifier table the adapter reads |
| `globals/class_utils/traits.lua` | Trait checks class abilities share, `reduceRecast` and `enhanceStatusTier`, exposed as `bahamut.classUtils.traits` |
| `combat/` | Shared combat calculations |
| `combat/weapon_damage.lua` | The expected weapon damage curve the physical and magic formulas share, exposed as `bahamut.combat.expectedWeaponDamage` |
| `combat/mob_stats.lua` | The low-level stat multiplier mobs carry and its truncating `scale`, exposed as `bahamut.combat.mobStats` |
| `utils/geometry.lua` | Pure position and angle conversions, `bahamut.utils.faceRotation` and `bahamut.utils.withinPost` |
| `utils/autotranslate_places.lua` | Auto-translate place selection to zone lookup for GM commands, exposed as `bahamut.autoTranslate` |
| `utils/item_lookup.lua` | Category-restricted item ID and name resolution for GM commands, exposed as `bahamut.itemLookup` |
| `utils/event_actor.lua` | Reads the actor id out of a client event target argument or entity handle, exposed as `bahamut.eventActor` |
| `utils/gathering_command.lua` | Session steps, result checks and event closure the land gathering and fishing commands share, exposed as `bahamut.gatheringCommand` |
| `utils/loot_package.lua` | The Loot package alias client item commands accept, exposed as `bahamut.lootPackage` |
| `globals/aetheryte.lua` | Aetheryte attunement, exposed as `bahamut.aetheryte.attune`; link tables are generated into `data/aetheryte.lua` from `data/aetheryte_topology.yaml` |
| `globals/effect_modifiers.lua` | Effect hooks that add and remove magnitude modifiers, optionally scaled, exposed as `bahamut.effectModifiers` |
| `globals/crafting.lua` | Crafting facility selection and purchase flow |
| `globals/crafting/synthesis.lua` | Synthesis chance, buff and experience calculations, exposed as `bahamut.crafting.synthesis` |
| `globals/equipment_parameters.lua` | Equipment parameter calculations, exposed as `bahamut.equipmentParameters` |
| `globals/gm_commands.lua` | GM command messages, class/job and quest argument resolution, nudge argument parsing, and quest reset, exposed as `bahamut.gmCommands` |
| `globals/item.lua` | Item-use handler registry, exposed as `bahamut.itemUse` |
| `globals/items/consumables.lua` | Consumable dispatch, typed native item-use routing, and remaining Lua handlers |
| `globals/teleports.lua` | Travel to named destinations, aethernet stops and market wards; ids, destinations and door positions live in `data/teleports.lua` |

The Grand Company quest builders `quests/grand_company/common/it_kills_with_fire.lua`
(`bahamut.itKillsWithFire`, including its raid entry and exit) and
`quests/grand_company/common/in_for_garuda_wakening.lua` (`bahamut.inForGarudaWakening`)
sit in the quest walk. `common/` sorts before the company folders, so the builders
are published before the quest files that call them.

Selected harmful medicines, Protect and Shell, and Cleanse profiles delegate
inventory consumption and effect publication to typed native item owners.
Other consumable branches retain their Lua handlers.

`bahamut.action` and `bahamut.item` are ID enums. Runtime helpers keep their
own namespaces. `utils/utils.lua` supplies stateless Lua, math, and geometry helpers
under `bahamut.utils`.
The actor-template registry and guildleve directors follow the placement rules
in [conventions](../conventions.md). GM command scripts and their argument
parsing are described in [GM commands](../operations/gm-commands.md).

## Player hooks

`globals/player.lua` returns the player hook table the runtime calls with the
player handle. `onBeginLogin` and `onLogin` run at login. Two optional hooks
have empty bodies, so a module override can call `super` and a missing
override changes nothing:

- `onZoneInComplete(player)` runs once per arrival, after the client's
  ZoneInComplete and right after the zone script's `onZoneIn`. The player is
  ready then, so `player:spawnTrust` succeeds. It is skipped while the player
  is inside a content group, as the zone script's hook is.
- `onClassLevelChanged(player)` runs from the one-second maintenance poll when
  a ready player's active class, job or class level differs from the last value
  seen on this Map. The first observation after a zone-in only records the
  snapshot, and trusts never receive it.

Neither hook has a zone argument. Read `player:getZone()` when one is needed.

## Trust methods

A script on the calling player's handle can manage that player's trusts.
Each recording method records a request the runtime applies after the
dispatch, so a spawn's actor id is not available until a later dispatch. Find
the trust then by `getTrusts()` and the world handle's `getName()`.

| Method | Result |
| --- | --- |
| `player:spawnTrust(spec)` | `true` when the request passed its checks. `spec` is `{ account, name, classId, jobId?, level, gear? }`: the account username and character name of the template, a base class 1 to 255, a job 1 to 255 or 0, a level 1 to 50, and at most 24 gear item ids |
| `player:despawnTrust(trustActorId)` | `true` for one of the caller's trusts not already dismissed in this dispatch |
| `player:clearTrusts()` | the number of dismissals recorded |
| `player:getTrusts()` | the actor ids of the caller's trusts in summon order, without trusts dismissed in this dispatch and without pending spawns |
| `player:setTrustLoadout(trustActorId, loadout)` | `true` when the request passed its checks; `loadout` is `spec` without `account` and `name` |
| `player:orderTrust(trustActorId, order)` | `true` when the request passed its checks. `order` is `{ kind, target?, radius? }` with `kind` one of `attack`, `heel`, `stay`, `guard` or `release`. `attack` needs `target`, a mob actor id. `guard` takes `radius` from 0 to 30, where 0 or absent means 12. `false` for a trust that is not the caller's, one dismissed in this dispatch, an unknown kind or an out-of-range field |
| `player:isTrust()` | `true` for a trust; answered on any player handle |

A spawn is refused before it is recorded when the caller is not a real player,
a field is missing or out of range, or the caller's trusts plus this dispatch's
pending spawns, minus its pending dismissals, already number seven.

## Client event waits

An event coroutine can call `player:kickEvent(target, eventName, ...)` or
`player:kickCommandEvent(target, eventName, ...)`, then yield
`coroutine.yield('_WAIT_EVENT', player)` to await the requested EventStart.
The reply must match the target owner, event name and event type: `kickEvent`
uses type 5, and `kickCommandEvent` uses type 0. A matching command reply
resumes that coroutine instead of dispatching the command's `onEventStarted`
hook. Other command starts still dispatch their own hooks independently.
An EventUpdate cannot complete this Kick wait.

A client that cannot run a command kick answers with a type 75 EventStart whose
only param is false
(`xivl-decomp:docs/event/event-base-callback-arguments.md`). The reply opens no
event and gets no EndEvent. A parked command kick wait is released, and the
event it was parked under is closed. Refusals of other kick types are not
identified.

Craft-command waits are an exception: accepting a new EventStart ends those
waits before continuation matching.

Calling `player:runEventFunction(...)` before yielding `_WAIT_EVENT` waits for
EventUpdate instead. Each yield uses the last Kick or Run action from that
coroutine slice, so a delegate after a Kick handshake waits for its result.

## Chocobo issuance

`player:claimChocoboIssuance(issuanceItemId, appearanceId, name)` settles a personal
chocobo from a stable lender and returns `{ applied = bool, error = string }`.
Native code consumes one of the named Grand Company issuance key items, adds
the Chocobo Whistle key item when absent and records ownership in one character
transaction, then publishes the packets. A lender accepts only its own
company's issuance, and the call refuses when the player already owns a chocobo
or the name is empty, longer than 15 bytes, not UTF-8 or contains control
characters. A refusal leaves every row and the live state unchanged. The lender
step-breaks and mounts only when `applied` is true.

## Chocobo rental and barding

The lender menu receives the highest level among the player's classes and an
appearance code. `player:getChocoboAppearance()` is the stored code, 0 when none
is stored. The client does not range-check the code against the player's barding
set, so the lender sends the set's base code in place of a stored code outside
the set. The stored code does not change. A rental needs the fee and a class at
level 10, and both are checked again before the rental starts. A rental costs 800
gil and lasts 10 minutes, the figures the client's lender menu states. A city
lender warps the renter to its city exit. A lender without one, such as the
Western Thanalan stop, reloads the player at the current position and facing, a
calibration.

A rented mount is sent with grade 0, the plain chocobo, including to a player who
owns a bird. The client keeps the rental expiry and minutes, and shows its
timer, only for grade 0 (`xivl-decomp:docs/net/chocobo-rental-state.md`).

A login always arrives dismounted, from an owned mount or a rental, and ends a
running rental with no refund. A zone change or seamless crossing inside one map
server puts the rider on foot when it leaves a zone that allows riding for one
that forbids it, and the rental keeps running. Every other such move keeps the
rider mounted, so a bird lent inside a city stays under its rider. A transfer to
another map server keeps a rented rider mounted
with the remaining rental time, except that a KO character arrives as KO and a
zone that forbids riding puts the rider on foot while the rental keeps running.
An owned chocobo or goobbue is put away by that transfer. Dismounting ends the
rental.

Teleport and Return dismount a chocobo or goobbue rider before the warp, as the
client's warning states (`data/game_messages.yaml` rows 26010 and 26024, and
`xivl-client-scripts:docs/aetheryte-list-widget-contract.md`, "Teleport
confirmation result"). A refused warp leaves the rider mounted. A crystal teleport and an
accepted party teleport do not dismount for this reason. A KO also dismounts, so
a Return from KO finds no mount. That a Teleport, Return or KO ends a rental,
and that a no-ride destination dismounts instead of refusing entry, have no
retail evidence.

The barding choice returns an appearance code. The Maelstrom codes start at 1,
the Twin Adder codes at 31 and the Immortal Flames codes at 61, and a player
without a company has the Maelstrom set. The base code removes the barding and
needs no item. Base plus 1, 2 or 3 needs that company's half barding, barding or
crested barding key item. The lender saves an accepted code with
`player:setChocoboAppearance(code)` and ignores any other. A player riding a
chocobo is sent the passive state, the grade packet and the mounted state, in
that order.

## Ferry crossing

`player:ferryCommand(operation, actorClassId)` drives the scheduled ferry from a
boarding or deck NPC event and returns `{ status = string, departure = integer }`.
`departure` is the sailing's unix second, 0 when none applies. The
`actorClassId` is the boarding NPC class for `register` and is otherwise omitted.

| Operation | Statuses |
| --- | --- |
| `register` | `registered` (departure is the sailing taken), `waiting` (already registered), `refused` |
| `cancel` | `cancelled`, `none`, `refused` |
| `leave` | `left`, `refused` |

`register` needs the player at that NPC's dock, in the event of that NPC, with no
jail, instance or private area, and no earlier voyage. A registration takes the
next departure of the schedule in `scripts/data/ferry.lua`, or the one after it
inside the boarding cutoff. The call returns at once. Native code then moves the
player to the waiting pad when the event has ended, invites the departure scene
at the sailing, and carries the player to the deck, the sea announcements and
the arrival landing. `cancel` withdraws a registration before the sailing, and
`leave` sends a passenger on the deck back to the origin dock. Voyage state is
not persisted: a relog at sea resumes from the schedule, and leaving the dock
zone or warping before the sailing clears the registration.

Near a dock or deck door the client lists the Door place command (10011). The
Door entry matches 2010 retail footage of the Thanalan gate. The id comes from
the client's place-command table.
Selecting it starts the door's `pushCommand` notice. A dock entry door asks the
client's `eventIn` and registers the player on a yes. An exit door asks
`eventOut`. A yes at the dock cancels the registration and steps the player out.
A yes on the deck leaves the ship. A deck entry door ends its event without a
prompt. The 2.0 command radius in `sql/actor_class.sql` is CALIBRATION.

The dock ship, route-land and deck door animations are visual only. Ship ports
and route-land objects play their clip from the spawn hook, and
`actor:playBgAnimation(name, offsetSeconds, plainFirst)` starts it that many seconds
in for a viewer who arrives mid-cycle: an offset, zero included, sends the
client's scheduler call with the clip name and offset instead of the plain
animation, and `plainFirst` sends the plain animation before it. No offset sends
the plain animation alone. Ship ports send the call alone. Route-land objects
send both.

## Approach doors

The doors listed under `doors` in `scripts/data/approach_doors.lua` need no
script. Native code plays `open` when a player who has the door comes within its
open radius and `clos` once none remains within its hold radius for the close
delay. Everyone who has the door sees the same state, and a viewer who spawns it
while it is open is sent `open`. The server waits `settleMillis` after a viewer
first has the door before sending either. A row must name a public six-value
map-object door, or the whole table is refused.

## Coordinate travel

The coordinate-bearing world-manager call is
`changeZone(player, privateArea, privateAreaType, spawnType, x, y, z, rotation, zone)`.
Use `nil` for a public area. Destination tuples end in XYZ, rotation, and zone.
Use explicit bounds when unpacking a tuple whose private-area slot is nil.
`changeZone(player, entranceId)` remains the separate entrance form.
Same-zone and content-area helpers keep their own argument contracts.
