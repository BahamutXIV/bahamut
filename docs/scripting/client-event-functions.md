# Client event functions

`callClientFunction` invokes functions implemented by the game client. Their
names do not fully describe their parameter order, return values, or UI
effects, so this page records selected contracts used by Bahamut scripts. It
is not a complete client ABI catalog. Parameter names describe only facts
established by current calls. Unresolved slots remain neutral.

## Open-world keyed coffers

`scripts/actor_templates/object/treasurebox/PublicTreasureBox.lua` invokes
`callClientFunction(player, 'askUseKey', keyItemId, 1)`. The current event
owner is the coffer instance. The 0x0130 call carries that owner and the
player trigger, with only the key item ID and quantity 1 as typed arguments.
PublicTreasureBox forwards both arguments to the retail key question and
returns the widget result unchanged. Only numeric 1 (Yes) attempts
`player:openWorldCoffer()`. Other replies finish the event without opening.
Aborted or mismatched waits cannot open a coffer.

CALIBRATION: PublicTreasureBox, talkDefault, the key precheck and the A1/A2
values are selected server policy. Missing keys receive the existing 25084
refusal without a prompt. Native opening still checks range, key, inventory
and contention after confirmation. Numeric actor class 1200161 and its
appearance are unbound for PublicTreasureBox. The initializer uses that class,
Boolean false for both superclass gates, and zero for both common counts.
The client contract is
`xivl-client-scripts:docs/keyed-treasure-box-registration.md`.

## Guildleve warp point

`eventGuildleveReward` opens the guildleve reward dialog. The active server
call passes these client slots:

```text
eventGuildleveReward(
    glId,
    completionTimeSec,
    completeReward,
    difficultyBonus,
    faction,
    gil,
    factionBonus,
    rewardId1,
    rewardAmount1,
    rewardId2,
    rewardAmount2,
    difficulty
)
```

An aetheryte parent or child has no `eventGuildleveReward`. A claim there
calls `eventGLReward` with the same slots in the same order.

`eventTalkGuildleveWarp(returnAetheryteId1, returnAetheryteId2)` opens the
choice menu for return aetherytes and returns the selected choice value.

The active server calls are in
`scripts/actor_templates/object/GuildleveWarpPoint.lua`. Outside a guildleve
the same point serves a cleared Behest. See Request wardens.

## Instance raid exit

`askExit(contentId)` on an `InstanceRaidExit` asks 52042, whether to end the
duty in the raid, with 52043 Yes and 52044 No. It returns true on Yes.

The active caller is `bahamut.instanceRaid.useExit` in
`scripts/globals/instance_raid.lua`, reached from
`scripts/actor_templates/object/InstanceRaidExit.lua`.

## Retainers

The active callers are
`scripts/actor_templates/retainer/OrdinaryRetainer.lua`,
`scripts/actor_templates/object/RetainerFurniture.lua`, and
`scripts/globals/retainer.lua`.

```text
eventTalkRetainerMenu(mode, hasPossessions)     Current calls pass 1 or (false, false).
eventTalkRetainerMannequin(mode)                1 while bazaar modeling is on, else 0.
eventTalkRetainerItemTrade(operationCode)       The shared helper uses 1, 2, and 3.
eventTalkRetainerItemList(operationCode)        The shared helper uses 1, 2, and 3.
eventReturnResult(resultCode, saved)            True when the change was saved.
eventTalkSelectBazaarStreet(wardChoiceLimit)    The furniture caller passes 20.
```

The mannequin method asks to disable bazaar modeling in mode `1` and returns
`2` on Yes. In mode `0` it asks to enable and returns `1` on Yes. Any other
answer returns the mode unchanged. The choice is stored per retainer. It does
not change how the retainer looks.
Source: `xivl-decomp:docs/script/retainer-menus-hire-and-transfer-gates.md`,
"Modeling toggle".

The open step returns `0` when the client could not open its widget, and the
trade helper then skips its selection loop.

An item list result of `13` is a discard of the selected item. It deletes the
whole stack from the retainer's normal package, refusing a listed item or a
slot that no longer holds the displayed item. After `eventReturnResult` a saved
discard keeps the list open and republishes the retainer's package, which the
widget waits for. A refusal closes the list.
Source: `xivl-client-scripts:docs/bazaar-retainer-client-contracts.md`,
"Retainer item discard".

The furniture caller also invokes `eventPushStepOpenRetainerMenu()` and
`eventRingBell()` before spawning the selected retainer.

`eventTalkSelectBazaarStreet(count)` returns `(region, placeKey)` after
confirmation, or `(0, 0)` on exit. Regions `202`, `204`, and `205` select
district bases `1261`, `2261`, and `3261`, respectively. District keys span
`base..base+count-1`. Neither result is a position or zone ID. The server
validates the pair through `bahamut:scripts/globals/market.lua`, then ends
the bell event without travel or retainer relocation because the bell has no
such path.
Source: `xivl-decomp:docs/actor/retainer-ward-districts.md`.

## Grand Company officer

The primary caller is
`scripts/actor_templates/populace/PopulaceCompanyOfficer.lua`. Related
company scripts also use the welcome, pre-join, exclusive, and talk-break
callbacks.

```text
eventTalkWelcome()                              The officer caller passes no arguments.
eventTalkPreJoin()                              Current company callers pass no arguments.
eventTalkExclusive()                            Current company callers pass no arguments.
eventTalkJoined(currentRank, nextRank, canAfford, showPromotion)
eventDoRankUp(joinStatus, rankEffect)           The officer passes saved newRank in both slots.
eventRankUpDone(joinStatus, sealBalance)        The officer passes saved newRank and balance.
eventTalkJoinedOnly()                           The officer caller passes no arguments.
eventTalkStepBreak()                            The officer caller passes no arguments.
eventRankCategoryUpBefore(nextRank)             The officer passes 21 or 31 after a medal payment.
eventRankCategoryUpAfter()                      Follows the scene above.
eventTalkQuestUncomplete()                      Rank 27 with the required quest incomplete.
```

A payment that leaves the rank unchanged plays the two category scenes in place
of the rank-up callbacks. Other values than 21 and 31 select the Maelstrom rows.

The officer obtains current rank, next rank, cost, affordability and admission
from `player:quoteGrandCompanyPromotion(company)`. Affordability is the boolean
third argument to `eventTalkJoined`. Duty gates and the rank cap suppress its
promotion option through the fourth argument. A numeric choice of 1 calls
`player:promoteGrandCompany(company, expectedRank)`, which revalidates the
native state and saves seals and rank together. Inventory publication and
the complete GC snapshot precede both success callbacks.

The result contains `applied`, `refusal`, `rank` and `balance`. Only a native
`insufficient_seals` refusal uses the NPC's local insufficient-seals text row:
39 for Maelstrom, 40 for Twin Adder and 41 for Immortal Flames, in bank 6797.
These are NPC text-sheet rows, not WorldMaster game-message IDs.
Stale rank or company, unavailable or trade-blocked sessions, unsaved writes
and unresolved outcomes send no seal text. Unresolved reload publishes the
authoritative state without replaying the success callbacks.

Official enlistment runs from each company's seventh quest. After the officer's
start event returns 1, `player:enlistGrandCompany(company)` accepts and completes
the quest, sets the allegiance and rank 11, and pays the quest's seals and EXP
in one native transaction, returning the same result fields. Any refusal leaves
no change and the quest stays offered.

## Grand Company supply officer

`eventQuestItemMenuSelect` returns a success flag, the chosen quantity, the
item name index, the materia count and an item reference. A confirmed hand-in
calls `player:deliverGrandCompanySupply` with the request, its unit prices and
cap, the normal package slot and the quantity. The result contains `applied`,
`refusal`, `quantity`, `delivered` and `seals`. Refusals are `quota_filled`,
`seal_cap`, `item_unavailable`, `not_saved`, `unknown` and `unavailable`.
`player:getSecondsToWeeklyReset()` supplies the remaining time shown by
`showSupplyLimit` and `pESuppylMaxErrKeyWait` as hours and minutes.

## Grand Company levequest publisher

The active callers are
`scripts/actor_templates/populace/PopulaceCompanyGLPublisher.lua`,
`scripts/actor_templates/populace/PopulacePassiveGLPublisher.lua`, and the
aetheryte scripts under `scripts/actor_templates/object/aetheryte/`.

```text
talkOutsider()                                  The company publisher passes no arguments.
talkOfferWelcome(player, unknown1)              The passive publisher passes player, 1.
talkOfferWelcome(allowances)                    Company publisher form.
eventGLDifficulty(glId)                         Returns the selected difficulty.
eventGLStart(
    guildleveId, difficulty, factionId, areaFactionStanding,
    factionCreditRewardEstimate, warning1, warning2, warning3, warning4
)
eventGLPlay(
    guildleveId, canLeveLink, factionId, areaFactionStanding,
    factionCreditReward, currentGuardianFavor, guardianAspectFavorCost,
    currentDifficulty, guildMarkClassId
)
finishTalkTurn()                                The company publisher passes no arguments.
```

The company publisher greets an enlisted member of the officer's company with
`talkOfferWelcome` and offers no leves. Recruits, members of another company and
unenlisted players hear `talkOutsider`. Its argument is inferred to be the
allowance count the greeting row prints, read through
`player:getGuildleveAllowance()`.

The aetheryte callers pass nine slots to both `eventGLStart` and
`eventGLPlay`. `bahamut.guildleve.playMenuPayload` names the `eventGLPlay`
slots. Guardian's Favor and the guild-mark class have no persisted owner and
send zero, so the menu offers no Guardian's Aspect. A zero `currentDifficulty` hides the difficulty choice.

## Market entrance

The active caller is
`scripts/actor_templates/object/MarketEntrance.lua`.

```text
eventPushChoiceAreaOrQuest(
    exitPlaceName,
    wardPlaceName,
    gcHQPlaceName,
    questAreaName,
    showItemSearchCounter,
    itemSearchId
)
eventPushStepPrvMarket(startingWard, wardCount, excludeWard)
```

`eventPushStepPrvMarket` returns the selected place key from the inclusive
range `startingWard..startingWard+wardCount-1`, excluding `excludeWard`.
Zero and negative results pass through unchanged and return the server to
the entrance menu. The server offers twenty named districts per city and
uses its existing single ward zone for each city. Mercantile-house choices
`1519`, `2534`, and `3533` show the menu again because their destination is
unbound. Source:
`xivl-decomp:docs/actor/retainer-ward-districts.md`. A nil, `0` or `-3` reply
from `eventPushChoiceAreaOrQuest` closes the menu.

The caller resolves the city from the player's market ward zone when it stands
in one, then from the actor class, so the ward exit classes shared by all three
cities land the player in their own city.

The caller passes the city's quest area place name for `questAreaName` when
the city's `questAreaRoutes` row in `MarketEntrance.lua` names a quest that
offers the area to the player, and `0` otherwise. It passes `0` for `excludeWard` and `true` for
`showItemSearchCounter`, which offers the
[item search](../gameplay/trade-transactions.md#item-search). The trigger box and warp table data is actor
configuration, not a client event contract, so it is kept in the script rather
than repeated here.

## Negotiation judge

The active caller is `scripts/commands/client/NegotiationCommand.lua`. It
reaches the static actor `NegotiationJudge` through `delegateCommand`. The
client draws the Parley board and reports clicks. Every rule of the game runs
on the server in `scripts/globals/parley.lua`.

The first slot after the method name is an anchor that the judge never reads.
The command passes the player there.

```text
openListWidget(anchor, negotiationRow, showAnswer1, ..., showAnswer10)
                                                Returns the answer 1 to 10, or -1.
openAskWidget(anchor, negotiationRow, difficultyStars, desiredItemId, requiredItemId)
                                                Returns 1 for Parley, or -1.
openNegotiationWidget(
    anchor, negotiationRow, titleItemId, turnCount, turnTime,
    ability1, ability2, ability3, ability4, ability5
)
inputNegotiationWidget(anchor, turn, hold, resume)
updateNegotiationWidget(anchor, code, p2, p3, p4, p5, p6)
closeNegotiationWidget(anchor)
negotiationEmote(anchor, schedulerId)             Runs the scheduler on the player.
```

The list widget shows an answer only when its flag is exactly `true`. The
command shows answer 1 alone. The ask widget prints `-` for a `0` item, and the
command passes `0` for both items. A `0` title item hides the widget's title
icon. The five ability slots are booleans that the client compares with
`== false`, so a numeric `0` does not disable an ability.

`inputNegotiationWidget` returns the tile 1 to 12, 13 when the turn timer runs
out, 15 to 19 for abilities 1 to 5, and -1 when the player abandons the parley.
With `resume` true it only resumes the paused timer. With `hold` true it enables
nothing, and only cancel can answer. The command always passes `false` for
`hold`. It passes `true` for `resume` only after an ability answer.

The command sends these update codes:

```text
1 to 12  (key, icon, value)                     Sets that tile and shows it.
13       (slot, side, nil, blink)               Hides a tile. Side 0 plays the player's sound.
14       (maximum, value)                       Parley gauge.
15       (maximum, value)                       Achievement gauge.
19       (index, icon)                          History row. Index 6 or above scrolls it.
20       (ability1, ..., ability5)              Ability flags. All false disables the Ability button.
21       (nil, nil, nil, leftArrow)             true shows the left arrow.
25       ()                                     Time-up sound. Closes the ability list.
26       (destination, source)                  Moves a tile. The source slot is hidden.
27       (nil, nil, nil, double)                true doubles every tile value, otherwise halves it.
```

Codes 13, 21, and 27 read the fourth payload value, so the slots before it keep
their positions. Code 20 never enables the Ability button. The next
`inputNegotiationWidget` enables it from the flags. The client ignores codes
outside 1 to 29.

## Logout command

`scripts/commands/client/LogoutCommand.lua` reaches the static actor
`LogoutCommand` through `delegateCommand`. The client contract is
`xivl-client-scripts:docs/logout-command-contract.md`.

```text
eventConfirm()                                  Returns 1 to exit, 2 for the character screen.
eventCountDown()                                Returns true, 1 on completion, true, 2 on cancel,
                                                or false when the widget fails.
```

Any other `eventConfirm` answer ends the event and stays in game. An engaged
player who confirms gets `eventCountDown` next and leaves only on `true, 1`.
Running the countdown for an engaged player is CALIBRATION. A knockout during
the count does not cancel it. A zone change ends the event without a logout.

## Rowena exchange

The active caller is `scripts/actor_templates/populace/PopulaceNMReward.lua`.
The client contract is
`xivl-client-scripts:docs/nm-reward-exchange-talk-contract.md`.

`eventTalkStep0(player, mode)` runs the whole menu and returns a number. Results
101 to 112 are runestone armor and 201 to 221 are primal weapons. The server
takes the payment the client states and adds the item. `eventTalkStep0_1(player)`
refuses a short payment. A full package or a held unique item keeps the payment.
Every other result ends the talk. The caller sends mode 0, which hides the
Soiled Promissory Note option.

That the server charges the stated payment and refuses a shortfall with
`eventTalkStep0_1` is inferred.

A player listing in
`xivl-captures:studies/gamerescape-tables/derived/npcs.csv` also names crafted
materials for each runestone piece. The server takes the runestone alone, as the
client states. Whether retail asked for more is not established.

## Request wardens

The selected client contracts are
`xivl-client-scripts:docs/request-warden-event-contract.md`, Recruitment and
cancellation and Terminal dialogs, and
`xivl-client-data:docs/request-warden-operation-text.md`, Menu and retry text.

`eventTalkRequestCancel(seconds)` takes one scalar.
`eventTalkRequestGiveUp()` takes none.
`eventTalkRequestEnd(A1, A2)` forwards both values to its transportation text.
Join and Cancel retry internally on raw result 3. End keeps talk open for
result 1. GiveUp always finishes talk. The methods return the first widget
result unchanged. No retained Warden interaction authenticated a server
admission policy or a UI label/result join.

`eventTalkRequestJoin(A1, A2, A3, A4, A5)` rounds A1 into a minute count,
does not consume the computed A2 value, and forwards A3/A4 to worldMaster.
A5 equal to numeric zero selects one text branch.

CALIBRATION: the Join A2-A5 producers and ranges remain unresolved. Bahamut
supplies zero, the site's place-name row, its party minimum level, and zero.
The requestId-to-row key join remains unresolved. The site's camp aetheryte
ID is a calibrated requestId operand, not an authenticated native request row.
The inherited initializer uses calibrated display Director ID 0x4e25 and
Guildleve row 1 as separate operands. Its location comes from the existing
Guildleve aetheryte location table, including location 6 for aetheryte 1280002.
Objective selectors follow the site's request target order, using its empty
slot 16 when an objective class has no binding. No additional client rows
are required.

CALIBRATION: the UI label/result join remains unresolved and acceptance is
server-defined. Join and GiveUp accept numeric 1 or boolean true. Cancel
accepts numeric 2 or boolean true. End supplies the return aetheryte and zero
for its formatting operands. End result 1 collects and returns to camp free
of travel costs, result 2 collects and remains, and other results leave the
reward available. Each native operation rechecks the schedule and membership.
Withdrawal also checks the phase captured when its dialog opened.
The native reward owner saves once the gil and active-class EXP amounts the
warden script passes to `endBehest`. `globals/behest.lua` computes them from
the rules in `scripts/data/behests.lua`: the site's gil, and the EXP tier for a
clear within ten minutes adjusted for the player's level against the suggested
level. Both gain five percent per consecutive uncleared cycle. A roster below
eight loses four percent per missing participant. Each pair beyond eight adds
two percent EXP. End reports reward collection separately from a failed return
to camp.

The native Behest lifecycle uses the existing Director and content-area
records. Sign-up retains the Map and World registration generations and a
schedule token. Each participant signs up independently, including members of
a social party.

The warden initializer ends with the retained child suffix `0, 1, "TEST", 3,
town` after the two gates. Class 1500038 sends town 2; other wardens keep the
authored band by class id. The RequestDirector initializer sends marker code 5,
a 32-yalm objective circle, in the location slot. The Halatali camp sends
code 6, the 64-yalm circle.

CALIBRATION: each public warden anchors a site. `scripts/data/behests.lua`
lists each camp's objective pools and the exact spawn points of its stage
areas. The Behest content script `scripts/behests/standard.lua` rolls a pool,
up to four objectives and their counts, routes the stage areas nearest-first
from the camp, and spawns each stage's share of targets in waves. It answers
the wave-cleared hook with the next wave or the completion. Targets take the
class's placed definition in that zone, or its species template, and fight the
participants only. Enemy level is the suggested level raised to the roster's
mean level, plus one for four participants or four for eight, capped nine
levels above the suggested level, and the final wave is one level higher, even
at the cap. An objective with a fixed level scales from that level instead.
Larger rosters add targets and HP. See
`xivl-captures:docs/skirmish-behest-content-evidence.md`, Behest announced
timing and phase evidence.

The cycle lasts 30 minutes and entry lasts 3 minutes. Battle lasts up to 30
minutes and reward collection 5 minutes, both past the next cycle's rollover:
the camp recruits the next cycle beside a running encounter. A participant of
that encounter talks to the warden about it until leaving it, and an early
sign-up still held by it at the rollover gets its timer back instead of a
place. Sign-up for the next cycle opens 5 minutes before it starts. The
personal cooldown lasts 25 minutes from sign-up, is saved in the character's
Behest timer and is restored when the sign-up is withdrawn before the battle,
an early sign-up is dropped, or the battle fails to start. A restore that does
not save stays pending, and each map tick retries it until it saves. A newer
saved timer replaces it. Admission requires a combat class, a level no more
than four below the suggested level plus nine, no KO and no cooldown. It
allows 32 participants and uses a 50-yalm warden interaction radius. Only participants can fight the targets: a target drops enmity toward
anyone else and neither deals nor takes their damage, and its kill EXP and
loot go only to participants. Rewards require a successful clear, an admitted
participant who is not knocked out, and damage of at least five percent of the
spawned targets' total HP. A damage-over-time pulse counts toward that share
for the players who applied its statuses, split by each status's part of the
pulse. A clear also advances Behest achievements for the paid participants: the
total tiers, the camp's own achievement, and the region metas 1065, 1073, 1081,
1089 and 1090, raised to what the saved camp progress shows. A credit that does
not save stays pending and each map tick retries it. One whose save reply was
lost is not counted again. KO keeps the place, and a knocked-out participant's
Return goes to the camp aetheryte while the encounter runs in that zone.
Departure removes a participant. When the run owner departs a running battle,
the encounter moves to the earliest remaining participant and continues. The
battle closes when no participant remains. During reward collection the owner's departure tears down the
encounter and preserves the remaining participants' claims until expiry.

A clear raises a guildleve warp point (class 1200040) where the host stands.
It stands in the public zone, visible to everyone there, until the reward
window closes. A participant who talks to it claims an unclaimed reward as at
the warden, sees `eventGuildleveReward` with the camp's fixed plate leve from
`bahamut.behests.rewardGuildleves`, then `eventTalkGuildleveWarp`. Choice 3
returns to the camp, also for a participant with nothing left to claim. Other
players get no dialog. The warden's End remains available.

A participant below the admission level who talks to the warden sees the
Warden bank's row 157, the place and its recommended level, the same line
the Join dialog shows.

RequestDirector is projected to each participant through the existing
Director and content-group owners, with separate social-party membership.
Its initializer retains requestId for article 50090 and declares four
aimNpcBoss entries. Its inherited objective, start-time and signal work
drives the request UI. The start time is offset so the client's 20-minute
countdown ends with the battle. See
`xivl-client-scripts:docs/request-warden-event-contract.md`, Initialization
and Normal/company timer scalar, and
`xivl-client-scripts:docs/content-director-ui-contracts.md`, Guildleve and
request directors.

The normal and company timers use separate 0x0193 suboperations 0x10 and
0x11. Each non-sentinel scalar is a relative whole-second offset added to
the game-header clock, producing the absolute endpoint read by StatusWidget.
CALIBRATION: normal availability combines the personal cooldown with the
next entry or early sign-up window. Company availability retains the
character's independent saved endpoint, or sends the clear sentinel when
undiscovered. Zone-in completion sends both while either saved endpoint is in
the future, so the Status window keeps the timer after a relog.
