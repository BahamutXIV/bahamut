# Quest framework

Quest scripts live under `scripts/quests/`. Each script returns one
`Quest` entity that owns the quest logic.

Start a new quest from the file skeleton in
[quest scripting](quests.md), keeping its documented declaration
order. Quest identifiers and catalog fields come from
[`data/quests.yaml`](../../data/quests.yaml).

## Choose the dispatch model

| Model | Use |
|---|---|
| Interaction-driven | NPC offers, talks, kills, turn-ins, and repeatable content |
| Director-driven | Scripted scenes, private content, coordinated actors, and fixed progression |

Both models use the same quest entity. A director-driven quest also supplies a
director class path.

## Interaction-driven quests

An interaction-driven quest registers offers and sections. Each spec uses
generated `bahamut.zone` values as its routing buckets. The dispatcher infers
the zone from `player:getZoneId()` and matches the NPC name canonically.
Matching is case-insensitive and treats hyphens as underscores.

An offer applies when the player does not hold the quest and its acceptance
check passes. A section applies when the player holds the quest and its phase
check passes. Sections are checked before offers.

Entries in the same section or offer bucket use four semantic
`bahamut.questPriority` tiers. The higher tier wins. Omitted priority means
`DEFAULT`. Registration accepts a shared tier, and dispatch raises an error
the moment two entries of distinct quests match at the same tier for one NPC,
so loading order never selects between contenders. Two entries may share a
tier only when their checks can never both hold at once, whether they belong
to one quest or to two.

Most quests omit `priority`. A quest needs an explicit tier only when another
quest registers the same zone, NPC, and route kind. Choose `FALLBACK`,
`DEFAULT`, `OFFER`, or `ACTIVE` from evidence for which route must own the NPC
when both can match, including prerequisite and phase ordering. Never derive it
from file order or quest id. Every quest in the contested bucket declares its
tier. For example, In Plain Sight uses `ACTIVE` above the earlier Waste Not Want
Not `FALLBACK` route at Vkorolon. Private Eyes uses `OFFER` above Ring of Deceit
`DEFAULT`, while their prerequisite chains make the intended later route clear.
The Penultimate Prank and The Ultimate Prank offers are mutually exclusive by
prerequisite, but still declare `OFFER` and `DEFAULT` so the bucket remains
unambiguous by construction.

```lua
local quest          = Quest:new(bahamut.quest.side.A_WELL_BALANCED_DIET)

quest.canAcceptQuest = function(player)
    return true
end

quest:addOffer(
    {
        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            Quest_Giver =
            {
                onTrigger = function(player, npc, activeQuest, eventName)
                    quest:begin(player)
                end,
            },
        },
    })

return quest
```

The quest file names every participating NPC under its zone enum in an offer or
section. `addSection` uses the same shape as `addOffer`:

```lua
quest:addSection(
    {
        priority = bahamut.questPriority.ACTIVE,
        check = function(player, activeQuest)
            return activeQuest:getPhase() == 0
        end,
        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            Quest_Giver =
            {
                onTrigger = function(player, npc, activeQuest, eventName)
                end,
            },
        },
    })
```

The `check` function is optional. Dispatch raises an error when two entries of
distinct quests match at the same tier for one NPC, whether the tier was
explicit or the implicit `DEFAULT`.
[`quest_dispatch.lua`](../../scripts/globals/interaction/quest_dispatch.lua)
owns registration and routing.

### Event handlers

`onTrigger` handles talk and general interaction. `onPush` handles region
triggers. `onEmote` handles emote events.

Handlers receive the player, NPC, owned quest, and event name. The dispatcher
ends the routed event after the handler returns.

Push and emote routing also depend on the flags supplied to `setENpc`. Confirm
the flag meaning from the client contract rather than copying positional
values from another script.

Some registry classes cover several placed actors through `altUniqueIds`, such
as the shared objective trigger. A phase `enpcs` row with `uniqueId` arms,
routes and clears only the actor with that alias, so quests that use different
aliases of one class do not change each other's actors. A row without
`uniqueId` covers every alias that has no row of its own.

When a quest drops an actor's row, the clear broadcast returns its push to the
registry entry's `pushEnabledByDefault`. Set that flag only for a class whose
actor_class push condition ships armed, so the door keeps working without a
quest. Entries without it are disarmed again. When the quest drops an alias
row but keeps a row without `uniqueId`, that actor takes the remaining row's
values instead.

A push row states its icon explicitly. Bahamut assigns HIDE to normal push
rows and NONE to icon-less exits. Rows that omit the icon derive NONE and are
pinned by the static quest-script check.

### Transitions and derived state

`Quest:transition` has two forms. The explicit player/spec form applies an
immediate or conditional journal change. An optional third argument is a
quest handle taken before an event wait. If that run was abandoned and
replaced during the wait, a native settlement through it returns
`'preconditionFailed'`. A step that issues items or advances after a scene
first checks `bahamut.quest.isSameRun(quest, player, activeQuest, prog)` with
the handle and progress that opened it. The declaration form accepts one spec
and returns a completion action for `onFinish` tables and coroutine flows. That
action takes its owned quest and cause from the dispatcher. Content does not
invent completion provenance.

`Quest:advance` also has two forms. A numeric phase returns the declaration
form above. A `{ from, to }` range returns a player action and requires an
explicit `eventFinish`, `coroutineComplete`, or `immediate` cause because no
dispatch record owns that call.

A transition that lands on a key in `quest.phases` must set the same
`journal.phase`. That declaration drives both ENpc state and journal markers,
so advancing only quest progress would split the phase visible to the client from the
phase the script uses. Intermediate progress values with no phase declaration
do not have this requirement.

Completion records are per character and are consumed by the first transition
that uses them. Milestone rewards run only when the transition result is
`applied`. Replayed completions do not pay again.

In a handler that warps, end the routed event first, record the transition,
and warp last. A rejected transition aborts the rest of the action batch, so
this order keeps a rejection from leaving the client inside the scene.

### Spawn graphics

`onSpawnGraphic` is a static value, not a callback. Put it on the offer or
section that owns the visible state.

Use separate sections when one phase has more than one visible state. Abandon
handling restores the offer graphic and clears graphics owned by active
sections.

A matching section hides the offers on the same actor, marker included. An actor
that passes `allowChoices` to `applySpawnGraphic` lists offers beside held
quests, so there a section with no marker leaves the offer marker in place. A turn-in section on
such an actor must declare `onSpawnGraphic`, or an offer marker covers it.

The offer and section marker declared by `onSpawnGraphic` reaches the client
only through an actor script's `onSpawn`, which calls
`bahamut.questDispatch.applySpawnGraphic`. The map runtime calls the hook when actors enter the stream in public zones
and private content, including the actors a content script spawns onto its
roster. It also refreshes the streamed roster on seamless
crossings and zone-in completion, except when the session already belongs
to a content group. A teleport, a Return, or any other zone change that
leaves content releases the area's content group, even while the area still
runs, so the next landing refreshes. Quest completion, abandonment, class level changes, and
class or job swaps schedule another refresh at the end of the request.
Those markers follow the triggering action's packets. A rejected marker
action is logged without failing the request. A class level change, a class
or job swap, or a GM level set also re-derives every owned quest's registered
ENpcs in that same end-of-request pass, before the marker refresh, so a push
row or icon gated on the character's level arms without a zone change.

The registered-ENpc icon is a second producer of the same `SetActorQuestGraphic`
packet on the same actor. Three paths build it for the registered ENpcs of an
owned quest: the quest ENpc broadcast, the zone-in completion re-establish,
and the continuous stream overlay for actors streamed into range after the
zone-in burst. The re-establish rehydrates every owned quest and rebroadcasts
its ENpcs. The zone-in burst itself carries only an actor's class-default
conditions. A quest overlay interleaved with the spawn blocks was the one
difference between a zone-in the client acknowledged and one it never did,
so enables and graphics wait for the re-establish. That is why an `onSpawn`
hook must never clear a marker it does not own: pass `false` as
`applySpawnGraphic`'s `clearUnmatched` argument so an actor with no matching
offer or section is left alone rather than being sent a `NONE` graphic that
would erase the owned-quest ENpc icon on the same actor.

### Quest-gated placements

The ENpc registry and a quest's `enpcs` lists change what an already streamed
actor shows, never whether it streams. An actor in a shared private-area key
reaches every character in that key. `actor_spawn_quest_gates` keeps a
quest-owned placement from characters who do not hold the quest. Author the
gate as the placement's `quest_gate` record in its zone's `spawns.yaml`, beside
the placement and its optional `replay`. `quest_id` takes one quest id or a
list such as `[110061, 110062]` for a placement several quests share, which is
visible while the character holds any of them. `python -m tools.codegen.build_zone_spawn_seeds`
writes the three spawn seeds. See
[`docs/database/schema.md`](../database/schema.md) and
[`docs/server/seamless-streaming.md`](../server/seamless-streaming.md).

### Kill counters

Set `onKillBNpc` on the quest entity when a mob class advances an
objective. The runtime calls it for each quest held by the player.

Read counters through `getCounter` and queue changes through `incrementCounter`.
Counter reads keep the snapshot from script entry, so threshold checks include
the queued increment.

[`A_Well_Balanced_Diet.lua`](../../scripts/quests/side/A_Well_Balanced_Diet.lua)
shows the offer, kill phase, counter, and pattern for turning in the quest.

### Rewards

Use
[`bahamut.questReward.grant`](../../scripts/globals/interaction/quest_rewards.lua) for
experience, gil, seals, items, key items, command grants, and NPC linkshell grants. An
`npcLinkshells` list names `bahamut.npcLinkshell` members, and each grant
prints the client's own linkpearl line. Reward delivery does not complete the
quest.
Call `completeQuest` after a successful grant.

Declarations under `quest.rewards` key each reward by its namespaced transition
milestone. The transition layer pays that declaration with the first applied
milestone before returning control to content.

Reward values require evidence under the
[repository evidence policy](../evidence.md).

### Journal requests

A journal data or map request that fails on the server still answers the
client. The command logs the failure once, replies with the phase alone or
with the quest id and no markers, and calls `player:blockInformationRequests`
for ten seconds. The client renders its own "Map failed to unfurl" dialog for
any request inside that window. The blocked field is
`playerWork.requestBurstBlocker` in the
work field inventory (xivl-decomp:docs/net/work-field-inventory.md).

### Private areas

`getWorldManager():warpToPrivateArea` enters a private area owned by the current
zone. Use `changeZone` for a public destination.

A private area seeds at most one fence object (actor classes 1290001 to
1290003), because each fence draws its own minimap circle and fires its own
caution and exit pushes. An area with no fence is legal and leaves only
through a script warp.

A warp that follows a talk after a delay waits inside the talk coroutine with
`wait(seconds)` after `player:endEvent()`, which parks as a time wait.
The Prog transition records after the wait, since a transition recorded before
the coroutine parks is refused. On resume the handler resolves the quest
again, re-checks the run with `bahamut.quest.isSameRun` and re-reads the
player's zone and private area, because the player may have left, logged out
or replaced the run. A run that is no longer the same still warps out when the
player stands in the area, with no transition. A matching run records the
transition, sets any flag its landing notice reads, calls
`Quest:kickNoticeDirector` and warps last. A second talk during the wait ends
the event with no dialog. An open dialog holds every time wait until it closes,
and the slot that time wait parks in holds one.

## Director-driven quests

Use director dispatch when progression depends on a coordinated scene or
content area lifecycle.

The quest entity and director hooks live in the same quest file. Pass the
director class path to `Quest:new`. The constructor registers the entity by
quest id and director class path.

```lua
local quest          = Quest:new(
    bahamut.quest.mainScenario.SUNDERED_SKIES,
    'Quest/QuestDirectorExample')

quest.init           = function()
    return '/Director/Quest/QuestDirectorExample'
end

quest.onEventStarted = function(player, actor, triggerName)
end

return quest
```

Director callbacks may create content, react to state changes, coordinate
actors, wait for client signals, and advance quest phases. The Lua runtime
resolves those callbacks from the cached quest entity.

The zone-in projects an owned director, and binds the login director into
the player's init, only when the director's zone matches the destination
zone. A director for a warp into another zone must be created there,
through `getWorldManager():getArea(zoneId):createDirector(...)`.

A session holds three coroutine park slots. Client-event waits park in the
foreground slot. Signal and time waits park in the background slot, except a
time wait that arrives while a signal waiter holds it, which parks in a timed
slot so a command's wait(...) runs beside a duty's waiter. A fresh
client event dispatches while a background waiter stays parked, so a talk on
a content actor works while a director waits on a signal. Ending a client
event clears the foreground slot and keeps a background waiter, unless that
waiter parked inside the same event. A signal raised while a client event is
open is held and delivered once that event ends. A client EventStart resumes
the foreground waiter only when its owner is the parked event's owner or an
actor the step that parked it kicked. Any other EventStart, except a command
actor's, is dropped or ended without its hook and the waiter stays parked, so
`kickEventContinue` must kick the actor whose EventStart continues the
coroutine.

Some EventStart types start no event and run no hook:

- Types 100 and 101 are the client asking to end the named event. When the
  owner and name match the open event, the server answers with an EndEvent that
  keeps the start's type and name and carries teardown selector 1. A type-100
  request also stops a coroutine parked on a time or signal wait, so the rest of
  the script does not run. The trade and gathering command scripts are not
  stopped, because they close their trade offer or gathering session after a
  wait. A coroutine waiting for a client reply or a kicked EventStart stays
  parked and ends its own event, as does any parked coroutine under a type-101
  request. An unmatched request gets no reply, because the
  client matches an EndEvent by name only. The reply and its selector are
  inferred from the client keeping its record after a cancel and from its
  EndEvent routines (`xivl-decomp:docs/script/command-admission-records.md`,
  `xivl-decomp:docs/event/npcsay-window-chain.md`). Retail sent no reply to a
  type-101 request for an event it had already ended, and used selector 1 for
  starts it did not run
  (https://github.com/XIVLegacy/xivl-captures/blob/da54bfcf069cfa9166a20ccccd7483869a19451a/docs/end-event-selector-observations.md).
  No capture holds a type-100 request.
- Type 50 is a staged command with no arguments. The server admits it, and the
  command runs from the type-0 start that follows. A parked script removes it
  instead, unless that script kicked the same command.
- Types 75 to 80 with one Boolean report a refused kick of kind type minus 75.
  The parked wait for that kind and event name is released without resuming the
  script, so the rest of the script does not run.

An EventUpdate carries a kind word. A nonzero kind is logged and the script
still resumes. Kind 1 is inferred to mean a cancelled or refused client
function (`xivl-decomp:docs/event/event-update-producers.md`, Kind word). The
server does not end the event for it. `player:isSceneCancelled()` reports it,
and `callClientScene` calls a client function and returns
`bahamut.sceneCancelled` in that case. `callClientFunction` returns what the
reply carried, which is nothing for a cancel.

Finishing or failing a content area clears both slots and pending signals
while its owner stands in that instance. A late finish or failure of an area
the owner already left, as after a Return, clears only the parks last made
inside that instance. The abandoned run's waiter goes, so a relaunch can park
its own, and whatever the owner has parked since elsewhere stays. A failing
Guildleve area keeps every park.

## NPC fallback

The standard populace template tries quest dispatch first. If no section or
offer handler matches, it calls the NPC's registered `defaultTalk` callback and
then ends the event. This makes an unmatched quest interaction deterministic.

After sections and offers, a held quest with declared `phases` answers the
actor classes its current phase lists. A push takes that route only when the
row's `push` gate is open, so a closed gate leaves the push to the actor's
template. `bahamut.questDispatch.registerTopic{ actorClassId, staticActor,
check, onTrigger }` adds a talk topic an NPC class offers without a held
quest. A talk to that class gathers the held quest's route and every topic
whose `check` passes. A held quest alone runs directly. Any set that carries
a topic opens the client's `switchEvent` topic list. The list shows four rows
a page and names each row from the quest name of the actor passed. A quest can set
`quest.isTalkTopicOffered(player, activeQuest, npc)` to stay off a list that
has topics.

Put shared default talk in the zone `DefaultActions.lua`. Files for individual
NPCs are direct child hook scripts. They do not populate the default talk registry. Keep
a dedicated NPC file only when that actor owns behavior beyond the shared
fallback.

A delegated event name is a method of the client class it is delegated to. The
client has no method to run for any other name. An NPC whose default talk class
has no line for it gets no entry, and its talk ends without dialogue.
`python -m tools.ci.check_client_dialogue` checks zone default talk entries and
literal event names against
[`data/client_quest_methods.json`](../../data/client_quest_methods.json). The
[tool](../../tools/ci/check_client_dialogue.py) states its scope.

Quest authoring starts in the [quest scripting guide](quests.md).
The [testing guide](../testing.md) owns test commands and Lua coverage
requirements.
