# Instance scripting

[Chocobo caravans](../gameplay/caravans.md) use the same content-area and Director owners
for their escort lifecycle.

Instanced duty work begins with evidence for the encounter: participants,
spawns, timers, and outcomes. Follow the [evidence standard](../evidence.md)
before changing catalog data or script behavior.

## Where instance content lives

- `scripts/instances/quests/<Zone>/<QuestName>.lua` holds one duty per
  file, named after its owning quest's name rather than the wire
  content area name. Unlike the quest file itself, the instance file
  drops the quest file's numeric order prefix. The content object it
  returns receives the runtime's lifecycle hooks.
- A normal content area first uses its explicit content script, the
  `actor` field of a quest's `contentArea` declaration or the third argument
  of `zone:createContentArea`. The value names a script path below
  `instances/quests/`, such as `<Zone>/<ScriptName>`, so several differently
  named areas can share one script. When that field is empty or names no
  file, the area name selects the script instead:
  `bahamut.instance.lookup` in `scripts/data/instance_routes.lua` maps each wire
  content area name to its script path below `instances/quests/`. An area with no
  lookup row falls back to `<Zone>/<content-area-name>.lua`.
- A present explicit script owns its dispatch. A load error, a failing hook
  or an unsafe path is reported against that script and never retried
  through the area name, and a hook it does not define is skipped.
  Guildleve content areas use their definition's script instead and never
  enter this selection.
- The same shared instance owner provides GM entry contexts:
  `bahamut.instance.entries` maps a supported catalog name to its quest,
  phase, zone, script, director, and spawn shape, and
  `bahamut.instance.outcomes` declares each duty's win signal and whether it
  can fail. `bahamut.instance.cutscenes` holds the GM cutscene entry contexts.
  Content files never register themselves.
- Directors register on `Director` from wherever their owning
  content lives (a quest, a guildleve, or a shared instance host) and carry
  the event traffic for the duty.

Entry gating happens at the quest layer before the content area exists.
`quest.canAcceptQuest`, the owning quest's phases, and its `contentArea`
declaration decide who gets in. A content file cannot refuse creation.

A talk on a battle NPC the content area spawned reaches Lua through the actor
template of its class when the area's spawn metadata declares a talk
condition for that class. The template routes the talk to quest dispatch under
the roster unique id, so the owning quest keys a section on that name. The
Calamity Cometh duty's allies are the shipped example. A duty may host
normal talk handlers on its content actors alongside a director waiting on
a signal, because client-event and background waits use separate park slots.
A signal raised while a client event is open is held until that event ends, so
a duty that finishes on a signal repeats it until the waiter takes it.

An instance raid is a party content area on a `RaidDungeonSimple` area
whose director is the client's `InstanceRaid` class. The Grand Company
quest It Kills with Fire is the shipped example: `scripts/quests/grand_company/common/it_kills_with_fire.lua`
builds the three company versions of the quest, runs the entry through
Louisoix (`askEnterInstanceRaid`), and kicks `raidPlayerNoticeEvent` on the
raid director before the warp. The quest plays the opening, the encounter's
win or failure and the clear through `bahamut.instanceRaid.runNotice`, which
takes options for what the quest route keeps of its own: the encounter's fixed
signals, no recorded raid clear, the quest guards and the closing scene. It
leaves through `bahamut.itKillsWithFire.exitRaid(area, reason, player)`. The encounter
calls the same exit with its failure reason and the content owner, so one
function finishes the area and warps the owner back to Louisoix.

The guide-entered primal raids run through `scripts/globals/instance_raid.lua`.
Their definitions and coffer loot sets live in `scripts/data/instance_raids.lua`.

Every entrant must meet the raid's level and class. A definition with
`requiresClear` asks for that raid's clear, and one with `requiresQuest` asks
for any one of the listed quests. Ifrit Hard requires a completed It Kills with
Fire of any Grand Company, so a character who cannot reach that quest cannot
enter. Ifrit Extreme requires a Hard clear. Garuda Hard has no quest gate.

A definition with a `timerSlot` locks its raid when a run ends: 15 minutes
after a win and 5 minutes after a wipe or the time limit (CALIBRATION). The
15 and 5 minutes for Ifrit come from the Patch 1.19 notes
(`xivl-captures:studies/lodestone-dev-patch/derived/timer-announcements.md`)
and those for the other raids from a community table
(`xivl-captures:studies/elemen-instanced-content-entry-rules`). The content
script reports the outcome and `player:settleRaidLockout` saves the timer in
the raid's `chara_timers` column for the owner and every member ever admitted,
online or not. A longer running timer stays. The entry gate refuses a party
with a locked member, and the client receives each running timer at zone-in
(`0x0193`, sub-op equal to the slot). Quest raids set no lockout.

Once the boss has spawned, the content script names the loss timer with
`player:armRaidLockout`. A run abandoned before an outcome sets it on the same
characters: the owner disconnects, logs out or in again, or warps out of the
arena, which also closes the run. A failed spawn or a GM abort sets none, and
neither does a session the map ends because it lost World.

A raid whose definition sets `coffer` leaves two content actors beside the
arena centre when it is won: an `InstanceRaidTreasureBox` coffer and an
`InstanceRaidExit`. Their spawn records are curated in
`FindContentActorSpawnMetadata` for areas whose director is an
`InstanceRaid/` class. The coffer pays the clear and the reward key item once
to each player who opens it. It also holds two different weapons drawn at the
clear from the definition's `lootSet` (`ifrit` or `garuda`). Each open calls
`player:releaseCofferLoot(itemIds)`. The map releases a coffer's loot once,
through the normal loot path a mob drop takes. In a confirmed party the items
go to loot lists, each to one random member in the area and in range of the
coffer. Solo they go to the opener's loot list. While the opener's party is
unconfirmed by world, they are dealt in turn among the members in the area.
Later opens release nothing. The exit asks `askExit` and warps out only the
player who answers Yes. The owner gets `clearEvent` first. Sixty seconds after
the win the owner's notice event finishes the area, which returns the
participants still inside, and warps the owner if the owner is still there.
The clear signal carries a serial for each notice event, so a resend held
after an owner left early cannot end a later run.

A quest can register an item-use hook with `bahamut.itemUse.register` and
gate its behavior on the player standing inside the duty's private area.
`scripts/commands/client/ItemCommand.lua` receives the client's Use command
and dispatches to the registered handler for the item.

## Authoring order

1. Identify the duty, its owning quest, and the actors it spawns.
2. Add or update the `bahamut.instance.lookup` and
   `bahamut.instance.outcomes` rows. Add an `entries` row only when the duty
   has a supported GM entry context.
3. Start from the file skeleton below, keeping the declaration order in the
   file contract.
4. Add tests and data validation as [test authoring](../ai_agents/test-authoring.md)
   requires.

## File contract

One duty per file, in this fixed order. A file omits slots it does not need and
never reorders the ones it has:

1. Header comment: content name, owning quest and phase, zone, wiki link to the
   owning quest's page, and a one-line encounter summary.
2. `local contentObject = {}`
3. Local constants (text ids, tuning values), `lowerCamelCase`. Derive
   durations (`<n> * 60`) instead of writing precomputed seconds.
4. Declarative run data as literals: the spawn roster with one trailing
   `-- <Name>` comment per bnpc id, dialogue tables, waypoints, and a small step
   enum for runs with multiple stages instead of bare step numbers. A roster
   `id` is a zone `mobs.yaml` spawn ID, a different id space from
   the actor class the slot spawns, so it keeps its literal and trailing
   comment. A script that instead names a battle NPC's actor class directly
   (matching a spawned handle's class id, or `spawnActor` with a pooled class)
   uses `bahamut.bnpcClass.*`. `contentArea:spawnActor(classId, uniqueId, x,
   y, z, rot, motionPack)` takes an optional seventh argument for the
   spawned actor's idle motion pack, the `animation_id` column of
   `actor_spawn_locations`. Omit it or pass 0 to keep the class default.
   `getWorldManager().spawnBattleNpcById(id, contentArea, actorClassId,
   displayName, level)` takes three optional trailing arguments. The actor class
   replaces the pool's and must be a companion class,
   `kSnpcCompanionClassFirst` through `kSnpcCompanionClassLast` in
   `src/map/actor/character_state.h`. Any other class drops the spawn and
   the call returns nil. The display name replaces the class name on the
   nameplate and the party list. The companion preset's weapon selects its
   combat class, and the spawn binds the ally skill list or spell list
   seeded at row 7000 plus that class job id. A preset without a seeded list
   keeps the pool's auto-attack. The level replaces the spawn row's level and
   clamps to 50. Omit it or pass nil to keep the row's.

   `bahamut.duty` (`globals/duty.lua`) holds the ally rules of a scripted duty.
   `bahamut.duty.new()` makes a duty, and `duty:update(now, players, mobs,
   allies)` runs once a tick with the run clock `area.runElapsedSeconds`.
   CALIBRATION: no retail capture states the values in `bahamut.duty.rules`.

   - `duty:spawnAlly(spawnId, area, options)` spawns a roster ally and gives it
     `options.damagePercent` (modifier `AUTO_ATTACK_DAMAGE`, a percent change of all
     damage the actor deals) and `options.hpFloor` (`MINIMUM_HP_LOCK`).
     `options.level`, `classId` and `displayName` ride the spawn. It returns
     nil when the spawn is refused. `duty:spawnEnemy` spawns a foe the same way.
   - `duty:spawnEscort(spawnId, area, leader, gap, options)` spawns an ally
     that never swings or casts and walks behind `leader` at `gap` yalms, 5
     by default and at least 1. `duty:setEscortFollow(escort, leader, gap)`
     retargets it, and a leader that is itself an escort chains the follow.
   - `duty:setAllyAggressive(false)` stops allies picking a foe nobody has
     hit. An ally that is not an escort and not engaged takes the nearest
     hurt or engaged foe, then the nearest foe within 40 yalms when aggressive.
     When a foe falls, idle allies turn on the nearest foe left.
   - `duty:setTank(ally, seconds)` names the ally the pack turns on. The
     first foe hit sends the whole pack onto the tank at 5000 enmity, and
     after `seconds` the hit foe takes four times that and the tank engages it.
   - `onAllyDeath(duty, entry)` in `bahamut.duty.new` options runs once for a
     registered ally that leaves the roster after it was seen on it.
   - `bahamut.duty.new({ opening = true, tankClassId = class })` runs the
     opening battle on the roster's allies: they hold their swings and spells
     until a player lands the first blow, deal half damage and keep 1 HP.
     `bahamut.ally.updateSkirmish` drives it for the three opening skirmishes.

   `getWorldManager():despawnActor(id)` removes a battle NPC that one of the
   caller's unfinished content areas spawned, without a kill. The roster
   member counts as defeated, no kill hook or signal runs, and no corpse
   remains. The call still refuses a player and a monster that no unfinished
   content area of the caller holds.

   `mob:setAttackable(false)` takes a battle NPC out of the fight without
   removing it. The NPC must belong to one of the caller's unfinished content
   areas, as for `despawnActor`. It drops its enmity and every enmity held on it,
   returns to idle, and disengages any player attacking it. Until
   `setAttackable(true)`, no attack, battle command or monster skill can
   target it, and damage leaves it unchanged. Use `despawnActor` to remove it.
   `mob:setAttackable(false, true)` does the same but keeps the mob's enmity
   table and engagement, for a boss that vanishes between moves and comes
   back on the same enmity.

   `actor:setSubStatMode(mode)` sets the mode byte of an actor's
   SetActorSubStat (0x0144) on a battle NPC or actor that one of the
   caller's content areas spawned. The bits select effects of the actor's
   model, such as a ground circle or an aura. The value stays on the actor,
   so a player who streams the actor in later sees the same mode, and the
   actor's cast chant keeps it. Pass 0 to clear it.

   `actor:playAction(commandId, animationId, textId, effectId)` makes a
   battle NPC or actor that one of the caller's content areas spawned play a
   command result on itself, such as a phase line or a vanish motion. It
   sends one CommandResultX01 (0x0139) whose single row targets the actor.
   `textId` is the world-master text shown in the log, and `textId` and
   `effectId` default to 0. The action deals no damage and changes no state.

   `mob:useSkillAt(commandId, x, y, z, windupMs, facing)` aims a weapon skill
   at a ground point. The mob need not be fighting, and an unattackable mob
   can still strike, so a hidden emitter fires where the script aims it. The
   skill's catalog area decides who it hits: a circle round the point, a cone
   from it along `facing`, or a line `aoe_range` long and `range_width` wide
   ahead of it. `facing` defaults to the mob's rotation. A positive windup
   sends the catalog readies and its chant. A strike that finds nobody still
   plays, as one result row on the caster with effect 1.

   Encounter choreography also has `actor:warp(x, y, z, rotation)` (an
   instant SetActorPosition, where `moveTo` walks), `actor:setTargetable(bool)`
   (`charaWork.property[0]`, whether players can select the actor),
   `actor:setSubStatGuard(guard)` and `actor:setChant(chant)` (the guard and
   chant bytes of SetActorSubStat, kept with the mode byte), and
   `actor:playAnimation(animationId)` (0x00DA). `mob:addAutoAttack(commandId,
   animationId, potency, weight)` gives a monster its own swing set, each swing
   picked by weight and scaled by its potency in percent of the normal swing.
   `mob:clearAutoAttacks()` returns the normal swing. Mob modifier `NO_MOVE`
   holds a monster in place, and `MINIMUM_HP_LOCK` above 1 holds its HP at that
   value. `setMod(DEFENSE, value)` replaces a monster's defense.
   `setMod(AUTO_ATTACK_DAMAGE, percent)` scales everything the actor deals by that percent
   (-50 halves it) and a second call replaces the first. The opening duties call
   `bahamut.ally.applyStoryStats(ally)` on each story ally: `AUTO_ATTACK_DAMAGE` -50 and
   `MINIMUM_HP_LOCK` 1. There is no retail capture of either value.
5. A one-line comment stating the run state's field shape. The state itself
   lives on the content base, keyed by `area.runId`.
6. `contentObject.onCreate` runs `contentObject:begin(area, state)`, the roster
   spawn loop, the `director:addMember` sequence, and
   `director:startContentGroup()`.
7. `contentObject.onDestroy` where the duty has teardown beyond the default.
8. Tick helpers directly above `onUpdate`, each above its caller.
9. `contentObject.onUpdate` is the only heartbeat: timers, reminders, failure
   detection, and win detection all live here.
10. `contentObject.onAbort` where the duty can be left during a run, guarding a nil
    state, then `return contentObject`.

The [Quest file contract rules](quests.md#file-contract) for locals, comments,
helper naming, and enum ids apply unchanged.

## File skeleton

```lua
-----------------------------------
-- Content: <ContentName>
-- Quest: <owning quest> phase <n>, zone <zone>
-- Wiki: https://bahamut.miraheze.org/wiki/<Owning_Quest_Title>
-- <one-line encounter summary>
-----------------------------------

local contentObject = Instance:new({ name = '<ContentName>' })

local questActorId  = <n>
local retryPhase    = <n>
local tickSeconds   = <n>
local failSeconds   = <n> * 60 -- <n> minutes

-- Battle npc ids from the zone's spawn catalog. Allies precede enemies.
local spawnRoster   =
{
    { id = <n>, ally = true }, -- <Ally Name>
    { id = <n> },              -- <Enemy Name>
    { id = <n> },              -- <Enemy Name>
}

-- Run state: { ownerId, done, tickCount, <fields> }

function contentObject.onCreate(starterPlayer, contentArea, director)
    contentObject:begin(contentArea, { ownerId = starterPlayer.actorId, done = false, tickCount = 0 })

    director:addMember(starterPlayer)
    director:addMember(director)
    for _, spawn in ipairs(spawnRoster) do
        local npc = getWorldManager().spawnBattleNpcById(spawn.id, contentArea)
        if spawn.ally then
            starterPlayer.currentParty:addMember(npc.actorId)
        end

        director:addMember(npc)
    end

    director:startContentGroup()
end

local function failDuty(state, area, owner)
    state.done = true
    area:setQuestPhase(questActorId, retryPhase)
    area:contentFinished()
    getWorldManager():warpToPublicArea(owner, <x>, <y>, <z>, <rot>)
end

function contentObject.onUpdate(starterPlayer, area)
    if not area then return end

    local state = contentObject:runOf(area)
    if not state or state.done then return end

    state.tickCount = state.tickCount + 1
    if state.tickCount * tickSeconds >= failSeconds then
        failDuty(state, area, starterPlayer)
        return
    end

    if #area:getMobs() == 0 then
        state.done = true
        sendSignal(bahamut.instance.outcomes.<ContentName>.winSignal)
    end
end

function contentObject.onAbort(player, contentArea, director)
    local state = contentObject:runOf(contentArea)
    if state and not state.done then
        failDuty(state, contentArea, player)
    end
end

return contentObject
```

The file reads data first, logic second: constants, then the declarative
literals the run consumes (spawn roster with one trailing name comment
per id, dialogue tables, waypoints, a small step enum for runs with multiple stages),
then the state shape, then the hooks. A reader should know what the duty
contains before reading how it plays out.

The runtime calls exactly four content hooks: `onCreate`, `onDestroy`,
`onUpdate`, and `onAbort`. `onUpdate` is the only heartbeat, so timers,
reminders, and failure detection all live there. There is no separate time
limit or failure callback. A win sends the duty's declared `winSignal` and lets
the director drive the outcome. A failure tears down
directly: reset the retry phase, finish the content area, warp the party
out. A failure detected by a script and an external abort run the same
finisher, which is why the skeleton names one.

`onDestroy` runs once for every live area of every family, before its actors
and slot go: on finish, on a failed `onCreate`, and on session end. A kept
Guildleve run is the exception. A hook error is logged and never blocks the
teardown. Phase writes, messages and spawns recorded there are dropped, so the
hook is for Lua run state only. The default clears the run. A duty overriding
it calls `contentObject:clearRun(run)` itself.

## Content base

`scripts/globals/interaction/content.lua` defines `Content`, with `Instance`
(private-area duties), `GuildleveContent`, `Raid`, `Caravan` and `Behest` as
subclasses. Native looks hooks up as raw fields on the returned table and calls
them without a receiver, so write them as `contentObject.onUpdate(player, area)`
and use `contentObject:` for base methods.

Run state is keyed by `area.runId`, which native assigns once per run and keeps
across a Behest host transfer. `contentObject:begin(area, state)` records it and
`contentObject:runOf(area)` reads it back. A state with an `ownerId` makes the
run that owner's newest of this content name, and `runOf` returns nil for an
older run, so an area left open by an earlier attempt stays inert. The state
lives in `bahamut.content`, so a reloaded duty chunk finds the runs its
predecessor began. Only script-local values reset on reload.

`contentObject:track(run, actorId)` and `Content.actorRun(actorId)` map an actor
back to its run, `contentObject:ownerPresent(player, area)` asks whether the owner
is still in the duty, and `contentObject:raiseWithResend(run, field, signal,
elapsed)` repeats a signal until its waiter takes it.

Duty helpers on the base take the run state table and read the world services
at call time:

- Lines: `Content:sendLine(area, messageId, ...)` sends one system line from the
  world master. `sendEntryLines(run, area, elapsed, lines)` sends a list of
  `{ messageId, arg, ..., at = seconds }` as system lines from the world master,
  once each, in order, with `at` counted from its first call. `sendReminders(run, area, elapsed, reminders)`
  does the same from the start of the run, and defaults to the 20, 10 and 5
  minute cadence. `sendWaveObjective(area, wave)` sends the 51003 objective of
  a wave.
- Leash: `Content:checkLeash(run, area, offset, limit, ticks)` counts the
  consecutive ticks the owner stands `offset` beyond `limit` in
  `run.awayTicks`. The first tick away sends the leaving-the-instance line, and
  a tick within `limit` resets the count. It returns whether the owner is away
  and whether they have been away for `ticks` ticks, and the caller decides what
  expiry costs.
- Run close: `closeIfOwnerGone(player, area)` is true when the owner has left
  the duty and closes the area only when they stand in no private area.
  `finishRun(run, area, player, landing)` marks the run done, sends the unbind
  line, finishes the area and warps to `landing` when there is one.
  `Instance:failRun(run, area, player, eject)` restores the quest phase while
  the run still holds its quest, then calls `finishRun` with `publicEject` when
  `eject` is set. It reads `questActorId`, `retryPhase` and `publicEject` from
  the content object.
- Abort hooks: `content.onAbort = content:failOnAbort()` (also
  `Instance:failOnAbortUnlessGone()` and `Content:clearOnAbort()`) assigns a shared
  closure over the content object, because native calls hooks without a receiver.
- Roster: `spawnActive`, `firstPlayer`, `selectMobs`, `findMob` and `mobsById`
  spawn an active mob, pick the area's first player and filter `area:getMobs()`
  by actor id.
- Waves on `run.members`: `spawnWave`, `sendNextWave`, `presentMembers`,
  `waveDefeated`, `engageMembers` and `engageWave` track `{ seen, engaged }`
  per actor id, and a wave counts as defeated once a member was seen or a
  grace period has passed.
- Targets on `run.targets`: `spawnTargets` and `targetsRemain` track kill
  targets by actor id in `run.defeated`.
- Keyed roster members on `run.members`: `spawnMember`, `readRoster`,
  `markArrivals` and `anyPending` track `{ key, seen, engaged, spawnedAt }`.
  `markArrivals` returns false for a spawn that never reaches the roster inside
  its grace window.
- Encounters on `run.timers`: `takeDueTimers(run, now)` splits off the
  `{ at, ... }` entries that are due, so a step may schedule more without
  disturbing the pass. `spawnGuarded` spawns a battle actor that joins the
  director, takes a guard and mob modifiers, and is tracked by the run.
  `makeHelper` makes a spawned actor an untouchable helper that neither attacks
  nor moves. `listOf(roster)` turns an `area:getPlayers()` or `area:getMobs()`
  answer into a list, and `livePlayers(area)` keeps the players with a live
  position.

`Content.declare(areaName, { script, exclusive, tickBeforeArrival, noTrusts })`
declares the traits native reads from `bahamut.content.declared` when it creates an area
of that name. A declared `script` is used as given, ahead of the selection
above. `exclusive` refuses the area while another one holds the player, and
`tickBeforeArrival` ticks it before the owner arrives. `noTrusts` dismisses
the owner's trusts when the area opens and refuses new ones until it finishes.
`area.runElapsedSeconds`
counts from the area's first tick. `area.admitted` turns true once the create
has committed and its party is registered, so an `onDestroy` from a rolled-back
create sees it false.

A Behest run declares its script through `globals/behest.lua`. Native keeps the
schedule, sign-up, roster, timers, contribution and payout gate. The script's
`onCreate` reads `player:getBehestSite()`, which returns the host's
`{ wardenClassId, recommendedLevel, participants, averageLevel, x, y, z }` with
the roster frozen at the start, and rolls the run with `Behest.roll`. It spawns
the first wave with `player:spawnBehestWave(wave)`, and `onWaveCleared` spawns
the next wave or calls `player:completeBehest()`, which credits the paid
participants and raises the completion warp point. A target keeps the loot of
the zone placement it copies. A species the zone does not place with loot rolls
its actor class's row in `data/content_mob_drops.yaml`. Only roster members
receive the drops. When the target's claimant has left the roster, the roster
member who killed it rolls them. A wave lists up to 16 mobs, each
`{ objective, x, y, z, level }`, with an optional `marker` and `hpScale`. The
first wave also names up to four `objectives` as `{ classId, count }`.
Native closes the encounter when `onWaveCleared` does neither.

Directors implement only the hooks the runtime calls on them:
`onEventStarted`, `onEventUpdate`, and `onUpdate`. A hook the runtime never
calls is dead weight, not documentation.

General Lua rules live in the [style guide](../style-guide.md). Shared content
authoring rules live in the [Quest file contract](quests.md#file-contract).
Verification rules and commands live in [testing.md](../testing.md).
