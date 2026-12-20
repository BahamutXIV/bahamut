---@meta
-----------------------------------
-- Spec: Test Collector Framework
-- Bahamut-owned declarations for the pure-Lua test collector framework.
-- These annotations describe the test DSL and do not provide runtime globals.
-----------------------------------

---@alias BahamutTestCallback fun()

---@param name string
---@param callback BahamutTestCallback
function describe(name, callback) end

---@param name string
---@param callback BahamutTestCallback
function it(name, callback) end

---@param callback BahamutTestCallback
function setup(callback) end

---@param callback BahamutTestCallback
function teardown(callback) end

---@param callback BahamutTestCallback
function before_each(callback) end

---@param callback BahamutTestCallback
function after_each(callback) end

-- Inputs accepted by bahamut.test.newApplication():newPlayer().
---@class BahamutTestQuestSeed
---@field id integer Quest identifier.
---@field phase? integer Initial quest phase.
---@field flags? integer Initial quest flag bitfield.
---@field counters? integer[] Initial quest counters, in index order.

---@class BahamutTestPlayerOptions
---@field sessionId? integer Session identifier.
---@field zoneId? integer Starting zone identifier.
---@field name? string Character name.
---@field mainSkill? integer Main skill identifier.
---@field gmLevel? integer GM level.
---@field mp? integer Initial MP.
---@field mpMax? integer Maximum MP.
---@field quests? BahamutTestQuestSeed[] Quests seeded before login.
---@field privateArea? string Current private-area name.
---@field privateAreaType? integer Current private-area type.

---@class BahamutTestMobSpec
---@field actorId? integer Mob actor identifier.
---@field classId? integer Mob class identifier.
---@field zoneId? integer Mob zone identifier.
---@field homeX? number Home position X coordinate.
---@field homeY? number Home position Y coordinate.
---@field homeZ? number Home position Z coordinate.
---@field homeRotation? number Home facing rotation.
---@field roamRadius? number Roam radius.
---@field hp? integer Initial HP.
---@field hpMax? integer Maximum HP.

---@class BahamutTestScriptActorSpec
---@field actorClassId? integer Script actor class identifier.
---@field uniqueId? string Script actor lookup key.
---@field zoneId? integer Actor zone identifier.
---@field x? number Position X coordinate.
---@field y? number Position Y coordinate.
---@field z? number Position Z coordinate.
---@field rotation? number Facing rotation.
