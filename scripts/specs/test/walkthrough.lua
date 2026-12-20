---@meta
-----------------------------------
-- Spec: Walkthrough DSL
-- Bahamut-owned declarations for the executable walkthrough DSL.
-- The implementation remains in scripts/tests/helpers/walkthrough.lua.
-----------------------------------

---@alias BahamutWalkthroughEventKind integer|string

---@class BahamutWalkthroughEventKinds
---@field command integer Command event kind (0).
---@field talk integer Talk event kind (1).
---@field push integer Push event kind (2).
---@field emote integer Emote event kind (3).

---@class BahamutWalkthroughScenario
---@field sessionId? integer Session identifier.
---@field zoneId? integer Starting zone identifier.
---@field mainSkill? integer Main skill identifier.
---@field quests? BahamutTestQuestSeed[] Quests seeded before login.
---@field privateArea? string Current private-area name.
---@field privateAreaType? integer Current private-area type.
---@field gmLevel? integer GM level for chat commands.

---@alias BahamutWalkthroughStartOptions BahamutWalkthroughScenario

---@class BahamutWalkthroughTriggerAction
---@field actor integer Trigger actor identifier.
---@field event string Event trigger name.
---@field kind? BahamutWalkthroughEventKind Event kind name or numeric value.
---@field param? integer Optional event integer parameter.
---@field owner? integer Optional owner actor identifier.

---@class BahamutWalkthroughAdvanceEventAction
---@field returnValue? integer Optional event return value.

---@class BahamutWalkthroughDriveSignalAction
---@field signal string Signal used to resume the parked coroutine.

---@class BahamutWalkthroughAdvanceTimeAction
---@field seconds number Elapsed event time in seconds.

---@class BahamutWalkthroughTickAction
---@field ms integer Elapsed event-coroutine time in milliseconds.

---@class BahamutWalkthroughEmptyAction

---@alias BahamutWalkthroughExpectation { [1]: string, [2]?: any, [3]?: any, [4]?: any }

---@class BahamutWalkthroughStep
---@field step? string Human-readable step label.
---@field trigger? BahamutWalkthroughTriggerAction Trigger an event.
---@field advanceEvent? BahamutWalkthroughAdvanceEventAction Resume the active event.
---@field driveSignal? BahamutWalkthroughDriveSignalAction Resume a signal park.
---@field advanceTime? BahamutWalkthroughAdvanceTimeAction Advance event time.
---@field tick? BahamutWalkthroughTickAction Tick event coroutines.
---@field tickContentUpdate? BahamutWalkthroughEmptyAction Tick content updates.
---@field drain? BahamutWalkthroughEmptyAction Drain pending session sends.
---@field expect? BahamutWalkthroughExpectation[] Assertions after the action.

---@alias BahamutWalkthroughResult BahamutTestEventCallResult

---@class BahamutWalkthrough
---@field app BahamutTestApplication Test application that owns the runtime.
---@field player BahamutTestPlayer Test player used by the scenario.
---@field last BahamutTestEventCallResult|nil Result from the most recent action.
---@field directorActorId? integer Last seeded director actor identifier.
---@field trigger fun(triggerActorId: integer, eventName: string, kind?: BahamutWalkthroughEventKind, param?: integer, ownerActorId?: integer): BahamutWalkthrough
---@field advanceEvent fun(returnValue?: integer): BahamutWalkthrough
---@field seedDirector fun(scriptPath: string): integer
---@field findDirector fun(scriptPath: string): integer
---@field seedContentArea fun(directorActorId?: integer, areaName?: string): integer
---@field driveSignal fun(name: string): BahamutWalkthrough
---@field advanceTime fun(seconds: number): BahamutWalkthrough
---@field tick fun(deltaMs: integer): BahamutWalkthrough
---@field tickContentUpdate fun(): BahamutWalkthrough
---@field drain fun(): BahamutWalkthrough
---@field addTp fun(delta: integer): BahamutWalkthrough
---@field engage fun(targetActorId: integer): BahamutWalkthrough
---@field advanceActionTick fun(deltaMs: integer): BahamutWalkthrough
---@field registerMob fun(spec: BahamutTestMobSpec): BahamutWalkthrough
---@field damageMob fun(actorId: integer, amount: integer): BahamutWalkthrough
---@field assertWaitSignal fun(name: string): BahamutWalkthrough
---@field assertWaitTime fun(seconds: number): BahamutWalkthrough
---@field assertHasPendingSends fun(): BahamutWalkthrough
---@field expectEventFn fun(name: string): BahamutWalkthrough
---@field expectNoEventFn fun(name: string): BahamutWalkthrough
---@field expectDelegatedEvent fun(name: string): BahamutWalkthrough
---@field expectNoDelegatedEvent fun(name: string): BahamutWalkthrough
---@field expectEnd fun(): BahamutWalkthrough
---@field expectOpcode fun(opcode: integer): BahamutWalkthrough
---@field expectQuestGraphic fun(actorId: integer, icon: integer): BahamutWalkthrough
---@field expectSucceeded fun(): BahamutWalkthrough
---@field assertHasQuest fun(questId: integer): BahamutWalkthrough
---@field assertNoQuest fun(questId: integer): BahamutWalkthrough
---@field assertPhase fun(questId: integer, phase: integer): BahamutWalkthrough
---@field assertFlag fun(questId: integer, bit: integer, expected?: boolean): BahamutWalkthrough
---@field assertCounter fun(questId: integer, index: integer, value: integer): BahamutWalkthrough
---@field assertQuestEnpc fun(questId: integer, actorClassId: integer, flag: integer): BahamutWalkthrough
---@field assertZone fun(zoneId: integer): BahamutWalkthrough
---@field assertPrivateAreaType fun(privateAreaType: integer): BahamutWalkthrough
---@field eventFunctions fun(): string[]
---@field steps fun(rows: BahamutWalkthroughStep[]): BahamutWalkthrough

---@class BahamutWalkthroughModule
---@field start fun(opts?: BahamutWalkthroughStartOptions): BahamutWalkthrough
---@field EVENT_KIND BahamutWalkthroughEventKinds Event-kind names accepted by trigger().
