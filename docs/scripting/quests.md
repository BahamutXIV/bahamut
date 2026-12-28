# Quest scripting

Quest work begins with evidence for the quest row, actors, objectives, phases,
and rewards. Follow the [evidence standard](../evidence.md) before changing
catalog data or script behavior.

## Authoring order

1. Identify the quest and its participating actors.
2. Update [`data/quests.yaml`](../../data/quests.yaml) when catalog fields are
   required.
3. Run `python -m tools.codegen` to refresh `bahamut.quest.*`.
4. Start from the [file skeleton](#file-skeleton) in
   `scripts/quests/<category>/<Name>.lua`, keeping the declaration order in the
   file contract. A small finished script is
   `scripts/quests/side/Call_of_Booty.lua`.
5. Reload a quest on a running server with `!reloadquest <quest>`.
6. Add tests and data validation as [test authoring](../ai_agents/test-authoring.md)
   requires. Test the route that is new, not each quest.
   `scripts/tests/quests/side/` holds the shared transition and reward specs.

## File contract

Quest scripts declare behavior on a `Quest` definition and the framework
consumes each declaration where it is written.

One quest per file, in this fixed order. A file omits slots it does not need and
never reorders the ones it has:

1. Header comment: quest name, quest ID, quest actor, wiki link
   (`https://bahamut.miraheze.org/wiki/<Title_With_Underscores>`), then one
   `-- Seq <phase>: ...` line per implemented phase. Preserve these sequence
   summaries during cleanup. Never combine phase numbers with slash-grouped
   labels. Every phase gets its own labeled comment line. The wiki page owns
   the full walkthrough, journal entries, and dialogue shown to players.
2. Constructor on one line.
3. `quest.flags`, then `quest.counters` where declared.
4. `quest.rewards`
5. Gate predicates: `quest.canAcceptQuest`, `quest.canCompleteQuest`.
   `quest:isUntaken(player)` opens `canAcceptQuest`: the quest is neither held
   nor completed.
6. `quest.contentArea` / `quest.contentAreas`, then `quest.npcAliases` where
   declared. NPC alias groups for that quest register one hook table under
   several concrete actor names.
7. Local constants (counter indexes, actor class ids, tuning values),
   `lowerCamelCase`: the `k` prefix in [conventions.md](../conventions.md) is
   C++-only and never carries into a Lua local.
8. `quest.phases`, with its `when` predicates directly above it.
9. `quest.openingTutorial` where present, helpers directly above.
10. Live hooks the runtime calls - `quest.onAbandonQuest`,
    `quest.onKillBNpc`, `quest.onNotice`, `quest.onNpcLS` (a
    `quest.npcLsFlow` declaration covers the NPC linkshell read and advance
    grammar and derives `onNpcLS`. Every advance runs inline in its read),
    `quest.onStart`, `quest.onEventStarted`, `quest.getJournalInformation`, and
    the content area pair `quest.onCreateContentArea` / `quest.main` - each with
    its helpers directly above. The quest framework doc owns the full hook
    list.
11. Shared action helpers, in phase order.
12. `quest.offers`
13. `quest.sections` last, entries in phase order, completion handlers adjacent
    to the routes they finish, then `return quest`.

- A local is earned by reuse, by action logic spanning several lines, or by a
  declaration literal that needs it defined above. A handler that fits one
  line, a predicate used once, or a value used once is written inline at its
  call site, never hoisted into a local.
- Comments in quest files outside the header are one line stating a reason not
  evident from the code, under the
  [comment policy](../ai_agents/comments-and-prose.md). Anything longer belongs
  on the quest's wiki page.
- Declarations are literals: `quest.flags`, `quest.counters`, `quest.rewards`,
  `quest.contentAreas`, `quest.phases`, `quest.npcLsFlow`,
  `quest.afterWarpDirector`, `quest.sections`, `quest.offers`. Rewards key on
  the milestone whose transition pays them, and pay once.
  `quest.afterWarpDirector` is the wire director class identifier, so it must
  name a script the client archive actually ships - the only after warp
  director it holds is `'AfterQuestWarpDirector'`
  (`xivl-client-scripts:lua/registry.json`), shared by every declaring
  quest. `Quest:kickNoticeDirector` records the kicking quest in the
  `bahamut.quest.noticeKickerVar` CharVar. The shared director clears it and
  routes to that quest when the player still holds it. An unrecorded or stale
  kicker routes to the first held declaring quest by ascending quest ID, and
  the director ends the event when no route remains. Each declaration
  registers again during hot reload because the director registration is owned
  by the reloaded quest source. `Quest:kickNoticeDirector` takes an
  `options.zoneId`. A warp whose destination zone id differs from the
  player's current zone id must pass it, and a re-zone into the same zone id
  must not. See [director-driven quests](quest-framework.md#director-driven-quests)
  for why.
- A notice that asks a client widget, such as the reward panel, first lifts the
  notice veil with `dismissNowLoadingVeil`, which delegates
  `questBaseRewardSeting`. The client method also clears the staged Notice
  target without sending EndEvent. Keep the tutorial delegate parked until its
  continuation; EndEvent destroys the active entry needed by Confirm.
  Evidence: `xivl-decomp:docs/event/notice-widget-lifetime.md`, section "Clearing the staged target through Lua".
- A content-area declaration admits a party with `maxPartySize`, an integer
  from 1 to 8 that defaults to 1. Above 1, `Quest:getContentEntrants(player,
  name)` returns the actor ids of the party members entering beside the
  leader. Call it before the join prompt and pass its list to
  `Quest:createContentArea(player, name, entrants)`. A solo player or a member
  who does not lead the party gets an empty list and enters alone. A refusal
  returns `nil` and `partyTooLarge` or `memberNotReady`. For an unready member,
  the third value is that member's actor id. The native create checks the
  party again and admits every listed member or none. An empty list is checked
  again too, so a speaker who came to lead a party during the prompt does not
  enter. Members share the leader's instance and content group, but quest
  progress and the content hooks stay the leader's. Members return to their
  entry point when the area finishes or the leader leaves.
- IDs come from the shared enums - `bahamut.quest.*`,
  `bahamut.enpcClass.*`, `bahamut.questIcon.*`, `bahamut.journalMarker.*`,
  `bahamut.bnpcClass.*`. Content never repeats a numeric quest, actor, icon,
  marker, or battle NPC class literal. An enum member aliased into a local
  follows the [style guide](../style-guide.md#lua).
- Flag names are PascalCase strings (`'OpeningTalkDone'`). Phases use the
  client's raw phase numbers, mapped once in the header, never named locals.
- Helpers read as plain English, in three shapes: a route handler is the subject
  plus its hook role (`baderonOnTrigger`, `exitDoorOnPush`, `deckAskOnFinish`),
  the role matching the hook it binds exactly
  (`OnTrigger`/`OnPush`/`OnFinish`/`OnEmote`/`OnSpawn`/...). A predicate is
  `is`/`has` plus the condition it tests (`isDrillComplete`,
  `hasMetRostnsthal`). A doer is a verb phrase (`startDeckBattle`,
  `grantStageGil`). Getters take `get`. No invented shorthand: a name a reader
  cannot parse without the file is wrong. A subject is the actor or place's own
  display name in full, never a wire token abbreviation (`whiteWolfGateOnPush`,
  not `gateTrigOnPush`). A mechanic term is the client's own word for it, read
  from the client string comments in `scripts/enum/game_message.lua`,
  `scripts/enum/ui_text.lua`, and `scripts/enum/quest_text.lua`
  (`stillgladeFaneOnPush`, not `conjurersDoorOnPush`, per
  `PURIFICATION_RITE_DIRECTIONS`), not applied as a blanket term across an
  unrelated subject. NPC speech is dialogue, never bark.
- A local that builds and returns a value takes the repo's own constructor verb:
  `new` (`newGladiatorPush`), matching `Quest:new`/`Director:new`, never `make`.
  A shared table of NPC names or crowd routes ends in `Crowd`
  (`teachSceneCrowd`, `sickroomCrowd`), never `Cast`.
- Map marker objective predicates name the marked target (`isXMarked`). Hidden
  world condition predicates name the world state instead (`areLessonsDone`,
  `isConjurerDoorOpen`).
- Journal state moves through transitions with namespaced milestones
  (`'escort:start'`). Content never names a transition cause a dispatched
  completion already carries.
- `quest.npcLsFlow` keys packs and advances by journal phase. A pack is either
  an array of text IDs or a function returning one. An advance declares `to`, a
  namespaced `milestone`, and an optional `when` predicate. It executes during
  the same read because the retail client does not send an update after an
  NPC linkshell read.
- The client's answer to a confirm arrives as the delegated event's own result:
  offer events gate acceptance with `:expect(1)`, and keyed completion handlers
  read the trailing result argument before starting anything.
- New quests complete through `quest:transition` with `complete = true`.
- Route table entries whose routes are plain delegated events order by event id.

## File skeleton

```lua
-----------------------------------
-- Quest: <Name>
-- Quest ID: <id>
-- Quest Actor: <actor>
-- Wiki: https://bahamut.miraheze.org/wiki/<Title_With_Underscores>
-- Seq <phase>: <summary>
-----------------------------------

local quest          = Quest:new(bahamut.quest.side.<NAME>)

quest.flags          = { <Name> = <bit> }

quest.rewards        = { ['<milestone>'] = { gil = <n> } }

quest.canAcceptQuest = function(player)
    return true
end

quest.phases         =
{
    -- An enpcs row with no options (no icon/when/talk/emote/push) can be a
    -- bare bahamut.enpcClass value instead of { enpc = value }. A row with
    -- any option keeps the table wrapper.
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.<ACTOR>, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.<OTHER_ACTOR>,
        },
    },
}

quest.offers         =
{
    {
        [bahamut.zone.<ZONE>] =
        {
            ['<Actor>'] = quest:sequence(
                quest:event('<offerScene>'):actor(getStaticActor('<Static>')):expect(1),
                quest:lambda(function(player) player:addQuest(bahamut.quest.side.<NAME>) end)),
        },
    },
}

quest.sections       =
{
    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.<ZONE>] =
        {
            ['<Actor>'] = quest:progressEvent('<scene>'),

            onFinish =
            {
                ['<scene>'] = function(player, npc, activeQuest, eventName, cause)
                    return quest:transition(player,
                        {
                            milestone = '<milestone>',
                            prog      = { from = 0, to = 10 },
                            journal   = { phase = 10 },
                            cause     = cause,
                        })
                end,
            },
        },
    },
}

return quest
```

The [quest framework](quest-framework.md) defines dispatch,
events, counters, rewards, and directors. General Lua rules live in the
[style guide](../style-guide.md). Verification rules and commands live in
[testing.md](../testing.md).

Quest scripts live under `scripts/quests/`. The script tree is the canonical
content index.

## Scene and step helpers

[`quest_scene.lua`](../../scripts/globals/interaction/quest_scene.lua) puts the
shared client scenes and step handlers on `Quest`. A quest file passes its own
event names, milestones, phases and hand-placed values. The method carries the
sequence. A quest that needs a different order or an extra line keeps a local
handler.

| Method | What it does |
| --- | --- |
| `delegate(player, owner, eventName, ...)` | Plays a delegated client event and returns its result |
| `delegateCompanion(player, owner, eventName, ...)` | Delegates with the companion's nickname, skin, personality, coordinate and the home town ahead of the event's own arguments |
| `delegateCompanionTopic(player, owner, eventName)` | Delegates with the companion's nickname and personality |
| `delegateChatter(player, activeQuest, classId, chatter)` | Delegates the event that `chatter` maps to the class id, and stays silent when there is none |
| `advanceTo(player, to, milestone)` | Steps from the current prog and refreshes the NPC rows when it applies. The journal phase equals `to` unless the quest declares `quest.journalByProg` |
| `advanceOwned(player, activeQuest, from, to, phase, milestone)` | Steps the run that opened a scene through that scene's handle, and answers whether it applied. A replaced run steps nothing |
| `advanceFresh(player, activeQuest, from, to, phase, milestone, complete)` | The same guard for a hook that writes through a fresh handle. A native completion that answers `queued` counts as a success |
| `advanceOnFinish(milestone, phase)` | A completion handler that advances and leaves the outcome NoAction |
| `startHook()` | An `onStart` hook that ends the routed event and takes the `quest:start` step to prog 0 |
| `eventStartedAtProg(prog)` | An `onEventStarted` hook that drops the loading veil, refreshes the NPC rows while the run still stands at `prog`, and ends the event |
| `eventStartedWhileValid()` | The same hook, refreshing whenever the fetched run is valid |
| `dutyResume(spec)` | The `onEventStarted` hook that resumes a class quest after its duty: win signal, notice continuation, aftermath event, step and return warp |
| `advanceAndEnd(milestone, phase)` | A trigger handler that steps from the current prog to `phase`, refreshes the NPC rows and ends the event |
| `sceneStep(eventName, to, milestone)` | A talk handler that plays one scene, ends the event, then steps while the run and prog that opened the scene still stand |
| `askStep(eventName, to, milestone)` | The same handler for a yes/no scene, where only a yes steps |
| `offerStep(eventName, actorName, ...)` | An offer whose yes adds the quest and takes its `quest:start` step to prog 0. Further arguments go to the event |
| `acceptOffer(eventName, actorName, ...)` | An offer whose yes adds the quest and clears the giver's marker. Extra arguments go to the event |
| `chainOffer(eventName, actorName)` | The story offer: no question, and `quest.onStart` runs on the new handle |
| `turnIn(action)` | A completion handler that completes the quest and clears the giver's marker only when `action` answers `applied` |
| `completeAfterScene(eventName, to)` | Closes the reward scene, then takes the `completion:event` milestone to `to` on the same run through its handle while the player still meets the level requirement |
| `completeInScene(eventName, to)` | The same reward with the event open while the quest completes, through a handle taken before the scene |
| `completeAndStartSequel(player, sequelId, silent)` | Completes the quest, grants `sequelId` (silently when `silent`), and runs the sequel's `quest.onStart`, which `addQuest` never runs |
| `enterContent(player, name, entry, entrants)` | Creates the named content area, binds its director and warps the player to `entry` (`{ x, y, z, rot }`). A refused create does nothing |
| `getActiveAt(player, prog)` | The held quest while it stands at `prog`, or nil |
| `flagCheck(required, excluded)` | A route predicate that wants the `required` flag set and the `excluded` flag clear. Either may be nil |
| `levelGate()` | A route predicate that wants the player to meet the quest's level requirement |
| `inZone(zoneId)` | A route predicate that wants the player standing in zone `zoneId` |
| `outOfZone(zoneId)` | The same predicate for a player standing in any other zone |
| `Quest.inPrivateArea(player)` | A route predicate that wants the player in a private area. It is a plain function, so a quest binds `quest.inPrivateArea` as it is |
| `Quest.outOfPrivateArea(player)` | The same predicate for a player in no private area |
| `Quest.highestClassLevel(player)` | The highest level the player holds in any class |
| `askDoorMove(player)` | Asks the door's yes or no through `eventDoorMoveAsk`. A no ends the event. Answers whether the player said yes |
| `companionReport(player, activeQuest, eventName, landing)` | Delegates the companion's closing report, ends the event, then takes the quest handle again. While the quest is held it sets `RewardSceneSeen`, mints the notice director for Ul'dah and warps the player to `landing` (`{ x, y, z, rot }`) there |
| `appendEnpcs(enpcs, ids, fields)` | Appends one route per id carrying `fields`, and returns the list for nesting. A push row stays a literal `enpc` row, because the quest script scan reads its icon from the source |

## Completion rewards

Declare rewards on the completion milestone and set `complete = true` on its
transition. This is the recommended form:

```lua
quest.rewards = { ['completion:event'] = { exp = 200, gil = 3000 } }

local done = quest:transition(
    {
        milestone = 'completion:event',
        prog      = { to = 10 },
        journal   = { phase = 10 },
        complete  = true,
    })
```

Use `done` as the completion handler or call it from that handler with
`done(player, npc, activeQuest)`. The direct `quest:transition(player, spec)`
form also accepts `complete = true`, alongside its explicit `prog.from` and
`cause`.

Before the first transition, every declared reward must fit in full. Company
seals must fit under the player's company rank cap. An unknown or zero cap
refuses completion. Gil must fit under its currency catalog maximum. Item
rewards share the available normal inventory slots and matching quality stacks.
A `keyItems` list of `bahamut.item` ids must fit the key item package, where an
id the player holds needs no room. A refusal for key items sends no message.
A `crystals` list of `{ itemId, quantity }` rows pays into the currency package,
where crystals are held, and refuses like other currency.
Admission uses package reads because writes can be deferred until the hook ends.
`bahamut.questReward.check(player, rewards)` exposes this check to other callers
and returns a `bahamut.invError` status, sending an existing game message when
one describes the refusal.

Quest and levequest reward EXP prints worldMaster 33921 with the class id
(`xivl-captures:studies/battle-result-backfit/derived/battle-result-rows.csv`).
Behest reward EXP takes the same line by inference. Activity EXP, including a
plain `player:addExp(amount)` call, prints the class line. An optional second
argument of `true` marks reward EXP, and `bahamut.questReward.grant` passes it.

A refused admission returns `'refused'` without changing progress, journal
state, rewards, or quest completion. An `'applied'` transition grants the rewards
with separate plain add calls, then calls `player:completeQuest` for the quest id.
An `'alreadyApplied'` transition retries completion if the quest remains active
and incomplete, without checking reward space or granting rewards again.
Both results keep their existing names. Completion writes are separate from
the milestone and rewards, so the transition result does not confirm that a
deferred completion write succeeded.

Without `complete = true`, scripts call `player:completeQuest(bahamut.quest.side.NAME)`
themselves. Such a step checks only its declared item rewards, as above, and a
full bag returns `'refused'` with the step unsaved. Its gil, seals and other
rewards grant after the applied step.
`bahamut.questReward.grant` and `bahamut.grandCompany.addSeals` return a
`bahamut.invError` status for item and currency adds. A grant returns the first
failure while continuing its separate reward calls.

### Native settlement

A quest that sets `quest.settlement = 'native'` hands its completing
transition to `activeQuest:settle(spec)` after the same admission check. The
server then checks progress and the milestone against the stored rows, writes
the rewards, EXP, the completed row and the active-row removal, and clears the
quest's CharVars in one transaction. Native settlement accepts only `exp`,
`gil`, `seal_company`, `seal_amount`, `items` and `consume` rewards. `settle`
returns `'queued'`, `'alreadyApplied'` or `'preconditionFailed'`. Completion
messages, inventory updates and the `onCompleteQuest` hook follow only a saved save. The hook
receives `settled = true` as its third argument, and the lifecycle wrapper
then leaves the quest flags alone. An active quest whose milestone CharVar is
already set completes without paying again.

`items` lists one to four rows indexed from 1 without gaps. Each row is
`{ itemId = ..., quantity = ..., quality = ... }`, with `quantity` and
`quality` optional and defaulting to 1. Only normal quality (`quality = 1`)
is supported. Items go to `bahamut.inventoryLocation.NORMAL` and are paid in
the same transaction as EXP and quest completion.

`consume` lists one to four `{ itemId = ..., quantity = ..., package = ... }`
rows that the quest takes back in the same transaction, such as a key item
handed to the quest giver. `package` is `bahamut.inventoryLocation.NORMAL` or
`KEYITEMS`, and only normal-quality stacks count. Every row must be held in
full when the server prepares the outcome, and no matching stack may be listed
for trade or bazaar. Each removed stack must still match its stored item,
quality, package and quantity, without a listing, when the transaction writes
it. Otherwise nothing
is taken, paid or completed, the quest stays at the same progress, and a later
talk can retry. Inventory updates for the removal are sent before the EXP and
completion messages.

If the save outcome is unknown, the session holds further inventory, EXP and
quest changes. The next such change reloads the character, publishes a
saved completion once, or releases the hold when nothing saved.

`player:addQuest(questId, { recruitCompany = n })` couples acceptance with the
Grand Company recruit induction for company `n` (1 to 3). The active row, the
cleared quest CharVars and the recruit rank save together. It returns `false`
when the player belongs to another company and `true` when the quest is
already active.

## Normal talk choices

An NPC can pass a default topic to `questDispatch.tryRouteEvent` to collect
eligible normal section and offer handlers beside registered topics and
held-quest hooks. Miounne uses this path. Collection does not invoke a handler.
The returned menu row is bound to its collected route, then revalidated against
the live NPC, zone, event, progress, and eligibility before execution.
Cancellation or an invalidated row does not select a replacement route.

A section's NPC handler table can mark a scripted scene `mandatory = true`.
That scene retains direct routing. Push, linkpearl, and director entry points
retain their existing routing. Completion stays attached to the selected quest
handler rather than whichever other quest currently has the highest priority.
