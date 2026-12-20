# Test authoring

A test earns its place by catching a defect that no cheaper check would catch.
Runtime and source volume are costs. Count them before adding a scenario.

## When to add a test

Tests are required for:

- Wire and byte layouts. Retail-shaped wire output, packet order, and teardown
  sequence need exact assertions.
- Persistence and transactions. Test the failure paths of a durable mechanism
  once, such as commit, rollback, lost acknowledgement, retry, receipt, and
  replacement-session fencing.
- Regressions for demonstrated bugs. Add the narrowest test that fails without
  the fix.
- One representative test per framework path.

A Lua change that meets this bar gets one test at the cheapest tier that can
fail for the defect. A change to the native and Lua boundary, such as bindings,
coroutines, or reload, also needs real-sol2 integration coverage.

Content such as quests, encounters, and catalog rows gets data validation plus
a representative sample. It does not get a test for each entry.

## When not to add a test

Do not add a test when:

- An existing test already reaches the same mechanism with the same
  assertions. A second content ID, class, city, or profile through identical
  code is not a new scenario.
- The only new input is another catalog row. Validate it in a data test, not
  by booting a game for each one.
- The assertion restates the implementation, such as an expectation computed
  from the registry or function under test.
- A guard returns before the code under test runs, such as a class that the
  command refuses before its handler starts. Enumerate applicable inputs
  instead of registering combinations that do nothing.
- The test would only enforce repository shape.

## Choose the cheapest fixture that proves the claim

Pick the first level that can fail for the defect in question:

1. A pure function or decoder test with literal inputs.
2. A data test that loads authored tables once and checks every row against
   independent expected values.
3. A LuaHost or runtime interface fixture without a full application.
4. A `TestApplication` or `bahamut.test.newApplication()` with the shared
   immutable static baseline.
5. A fresh application with its own inputs. Reserve this for startup,
   alternate script roots, changed inputs, initialization failure, and
   isolation behavior itself.

[Application lifetime](../testing.md#application-lifetime) owns the baseline
rules. A full application costs far more than a function or data test.
Repeating it per catalog row is the main source of slow suites.

## Content validation and representative tests

Validate authored content as data. Choose representative scenarios by
framework path and distinct mechanism, not by the number of rows: cover each
distinct route, lookup mode, target shape, size boundary, and each ID with its
own special case. Name in a comment what each representative covers.

When a change removes a test case, name the surviving test that covers it in
the pull request. Keep every demonstrated-bug regression.

Apply each fault once per distinct mechanism. A lost acknowledgement on one
quest proves the settlement path. Repeat it on another quest only when that
caller settles differently.

Tests follow their source owners. A shared filename prefix alone does not
justify merging fixtures.

## Scaffolding

Use shared helpers from `src/test/tests/harness`. Do not copy assertion
helpers, fixture builders, or fakes into each test file. Put nontrivial fake
implementations in a source file, not a header included by many tests.

Register several root cases for a long family rather than one giant case.
Native parallel shards balance whole `TEST_CASE`s, and a `SECTION` reruns its
case body from the start.

Keep expected values and hand-placed literals. They are the specification,
not scaffolding.

## Lua specs

[Parallel runs](../testing.md#parallel-runs) group whole spec files into
separate processes, so a spec cannot rely on enums or globals loaded by another
spec file. `dofile` each `scripts/enum` or `scripts/globals` module the spec
uses. Framework helpers bootstrap automatically. Keep each spec independent of
file order.

### Worked example

This spec logs a GM in, runs `!togglegm`, and checks that the badge packet
reaches the caller. It follows `scripts/tests/commands/gm/togglegm.lua`. Save a spec like it
under `scripts/tests/<area>/`:

```lua
-----------------------------------
-- Spec: GM Badge Packet
-----------------------------------

describe('GM togglegm command', function()
    it('sends the badge packet to the caller', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer({ sessionId = 0x100, gmLevel = 1 })
        assert(player:login().succeeded, 'login should succeed')
        assert(player:sendChat('!togglegm').succeeded, 'chat should process')
        local sends = player:drainPendingSessionSends().clientSends
        local found = false
        for i = 1, #sends do
            found = found or sends[i].opcode == 0x0145
        end
        assert(found, 'togglegm should send opcode 0x0145')
    end)
end)
```

`describe` and `it` come from the test framework. The application and player
fixture is the fourth tier above. Send lists are host userdata, so index them
and do not iterate. Run the spec with `--file "<name>[.]lua$"` as the
[testing guide](../testing.md#focused-tests) shows.
