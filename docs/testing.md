# Testing

Run tests from the repository root. Hosted CI is the acceptance surface. Local
commands provide focused feedback before a pull request.

## Complete local suite

The registered suite includes native, Lua, Python, headless protocol, and
MariaDB tests. Set the
[canonical SQL connection variables](operations/configuration.md#sql-environment-and-logging-aliases)
to a dedicated test schema before running it. The database account needs
schema creation and normal data access.

```powershell
$env:BAHAMUT_NETWORK_SQL_DATABASE = "bahamut_test"
python -m pip install -r tools\requirements.txt -r tools\requirements-dev.txt
python -m tools.format_lua install
python tools\dbtool.py setup --if-empty
cmake --build --preset default
ctest --test-dir build -C Release -j 4 --output-on-failure
python -m tools.ci.sanity_checks
```

The native harness loads tracked map data through the production queries and
creates disposable character rows for integration cases. Database tests remove
their own fixture rows. The Python seed suite creates and drops a scratch schema
for its process. Do not point the suite at a production database.

## Test layout

`bahamut_test` is the main native test executable and CTest entry. It runs
the Catch2 cases first, then the Lua/runtime suites. A native failure stops
before Lua execution. The [Lua behavior harness](../src/test/tests/harness/README.md)
describes how script and content cases run against repository fixtures.

`bahamut_unit_test` is the second native executable and CTest entry. It
holds Catch2 cases for pure logic: no database, map, world, harness or Lua
runtime. It compiles only the production sources its cases call, links
Catch2's own `main`, and reads no settings. A case that needs any of those
belongs in `bahamut_test`. Each case lives in exactly one of the two
executables: add a pure case's source file to `bahamut_unit_test` in
`src/test/CMakeLists.txt` and leave it out of
`BAHAMUT_NATIVE_TEST_SOURCES` in `src/test/tests/CMakeLists.txt`. Run it
from the repository root, with an optional Catch2 test spec:

```powershell
build\bin\Release\bahamut_unit_test.exe
ctest --test-dir build -C Release -R "^bahamut_unit_test$" --output-on-failure
```

The remaining CTest entries are Python and headless protocol helpers. Use
`ctest --test-dir build -C Release -N` to inspect the configured inventory.
`bahamut_test` and `mariadb_seed` carry the `needs-db` label because they
connect to the test database. `ctest -LE needs-db` runs every other entry,
including `bahamut_unit_test`, without one.
On Windows, a missing LuaJIT runtime DLL stops configuration.

The test sources sit in these places:

- `src/test/framework` is the test runner library: case registration, filters,
  reporters, and the loader and runner for the Lua suites.
- `src/test/tests/<area>` holds the native cases for each service or subsystem
  (`auth`, `common`, `data`, `integration`, `lobby`, `map`, `world`), with
  `src/test/tests/fixtures` for their input files.
- `src/test/tests/harness` is the simulation harness that native and Lua cases
  share.
- `src/test/python` holds the Python tests registered with CTest.
- `scripts/tests/<domain>` holds the Lua suites, one directory per domain:
  `actions`, `commands`, `effects`, `framework`, `quests`, and `systems`.
  `scripts/tests/helpers` holds shared fixtures and loads before every other
  directory.
- `src/test/manual` holds tools that are not part of the registered suite. The
  `bahamut_party_loot_process_loss` target (Windows only, excluded from the
  default build) builds the party-loot process-loss tool, which a Python
  coordinator runs as disposable child processes.

Hosted CI runs `bahamut_unit_test` through CTest and `bahamut_test`
through `tools/parallel_tests.py`. Pull request checks test Debug builds, and the Tests workflow
tests Release builds after Builds completes:

```powershell
python tools/parallel_tests.py --database <database> --exe build\bin\<configuration>\bahamut_test.exe -- --keep-going --retry 5
```

Visual Studio and Ninja Multi-Config put the executable in
`build/bin/<configuration>`. Single-config generators use
`build/bin/bahamut_test.exe`. Pass the built configuration to CTest.
`--retry` applies only to Lua/runtime cases. Catch2 cases always run once.

Check that the build succeeded before running tests. A failed build can leave
stale binaries. The [build wrapper](operations/setup.md#configure-and-build) does not run
tests automatically. CMake's selected Python also runs the registered Python
helpers.

Run the focused wrapper fixtures without a database:

```powershell
python src/test/python/build_tool_tests.py
```

`--output` writes a CTRF JSON report of the Lua/runtime results. Native Catch2
counts are reported separately. The CTRF schema is the field reference. A test
that ran more than once adds `retries`, a test that passed after a retry adds
`flaky = true`, and server log lines captured during the test are listed in
`extra.logs`.

Lua/runtime cases can read an existing setting with
`bahamut.test.getSetting(key)` and temporarily replace it with
`bahamut.test.setSetting(key, value)`. The harness updates both C++ settings
reads and `bahamut.settings`, then restores test-attempt changes after
`after_each` and suite changes after `teardown`. Nested suites and retries
restore the value inherited from their enclosing scope.

## Application lifetime

`bahamut.test.newApplication()` and native fixtures that pass the shared
baseline get a fresh engine, Lua host and runtime over one immutable native
baseline per process. Default `TestApplication` and `MapEngine` constructors,
and explicit script or placement roots, load native inputs afresh; use them
for startup, catalog-editing and changed-input tests. A baseline is valid only
for its unchanged schema and input tree. Production startup always uses the
normal loader and validators. `ProductionMapStaticData()` and `Reset()` are
declared in `src/test/tests/harness/test_application.h`.

## Focused tests

Select Lua/runtime cases with `--file` and `--filter`, and exclude files with
`--no-file`. Selectors are regular expressions.

```powershell
$env:BAHAMUT_TEST_SKIP_NATIVE = "1"
build\bin\Release\bahamut_test.exe --file "quest_transition[.]lua$" --keep-going
Remove-Item Env:BAHAMUT_TEST_SKIP_NATIVE
```

Set `BAHAMUT_TEST_SKIP_NATIVE` only for a focused Lua run. It is not used by
CTest or hosted CI.

Select native cases with `BAHAMUT_TEST_NATIVE_FILTER`, using Catch2 test
specification syntax. Set `BAHAMUT_TEST_SKIP_LUA` to `1` to stop after the
native cases. Lua selectors remain independent:

```powershell
$env:BAHAMUT_TEST_NATIVE_FILTER = "map/zone/navmesh*"
build\bin\Release\bahamut_test.exe --file "wander[.]lua$" --keep-going
Remove-Item Env:BAHAMUT_TEST_NATIVE_FILTER
```

Clear the native selection and skip variables before running the complete suite.
An unset or empty native filter runs every native case.

Guildleve camp-entry, item-roster and private Fieldcraft cases include their
content ID in the name, for example `(id 3400)`. A family-prefix filter such as
`Guildleve camp entry consumes an owned private roster*` selects every ID in
that family. An exact case name selects one ID. The camp's two terminal paths
and each family's outcome combinations run inside the selected ID case.

List the selected native cases without initializing the database or Lua by
setting `BAHAMUT_TEST_NATIVE_LIST=1` and `BAHAMUT_TEST_NATIVE_REPORT` to an
absolute `.xml` path. List mode takes precedence over
`BAHAMUT_TEST_SKIP_NATIVE` and `BAHAMUT_TEST_SKIP_LUA`, but cannot be combined
with `BAHAMUT_TEST_NATIVE_SHARD`. `BAHAMUT_TEST_NATIVE_CASES` selects the
cases named in a file instead of a filter, in both list and test modes. It
cannot be combined with `BAHAMUT_TEST_NATIVE_FILTER` or
`BAHAMUT_TEST_NATIVE_SHARD`. The parallel runner's preflight also sets
both skip flags and passes `--native-inventory-only` so older executables exit
before settings or Lua initialization. Without list mode, the report variable adds
Catch2 XML results beside the console output. Clear both variables before a
normal run.

Select a CTest helper by its registered name:

```powershell
ctest --test-dir build -C Release -R "^headless_client_packets$" --output-on-failure
```

## Parallel runs

`python tools/parallel_tests.py --database <test database>` runs native
Catch2 shards beside Lua shards grouped by source file. Each process gets its own
clone of the named database, its own temp directory and a console log under
`out/parallel-tests/`. `logs/test-server.log` stays shared. The clones are
dropped afterwards unless `--keep-databases` is set. `--shards` sets the native
process count, `--native-filter` selects native cases, and `--lua-shards` sets
the Lua process count, defaulting to 3. Use 1 for a single Lua process, or 0
or `--no-lua` to disable Lua. Arguments after `--` go to each Lua process.
Passthrough `--output` is refused because each shard owns its report.
Each process holds about 1 GB. `--part K/N` runs one of N disjoint parts, so
separate machines can share the suite.

The runner also runs `bahamut_unit_test`, found beside `--exe`, once without a
clone. It balances shards by an earlier run's durations (`--timings`); a Lua
file stays wholly within one shard. The run fails unless every selected case
reports exactly once and every process succeeds; an empty selection also
fails. `python tools/parallel_tests.py --help` lists the options.

`BAHAMUT_TEST_LUA_LIST` names a JSON path that receives the current Lua
selection before the run exits without initializing the database.
`BAHAMUT_TEST_LUA_FILES` names a file list that further restricts the Lua
selection; the runner sets it per shard. Clear both before a normal run.

Run the runner's coverage and failure-propagation fixtures without a database:

```powershell
python src/test/python/parallel_tests_tests.py
```

Use `--exe` to select the built executable when its path differs from
`build/bin/Release/bahamut_test.exe`.

## Sanity checks

`python -m tools.ci.sanity_checks` runs the repository checks used by CI. Pass
a base ref to limit diff-scoped checks. When `BAHAMUT_PR_TITLE` is set, as it is
in the pull request workflow, the pull request title is validated. Otherwise
that section is skipped:

```powershell
python -m tools.ci.sanity_checks origin/main
```

The command expects its dependencies to be installed. It does not install
tools or silently skip requested checks.

## Startup checks

`python -m tools.ci.startup_checks` launches all four game services, checks
their startup boundaries and logs, and performs the headless login protocol
smoke. The checker may seed its fixed test account and character only when it
can prove that it owns the existing identities.

Credentials are read from environment variables. Service logs append across
runs, so the checker scans only content written after each startup boundary.
Retail client and deployed host validation remain manual.

Run the full checker on an isolated, provisioned stack. Its default protocol
fixture creates a test account and character, while `dbtool.py launch` runs
startup checks only. Use `--no-protocol-smoke` for service readiness without
login and `--scan-only <dir>` to scan existing logs. The command help owns the
full option list.

Pass credentials through environment variables:

```powershell
$env:BAHAMUT_HEADLESS_PASSWORD = '...'
python -m tools.ci.startup_checks --smoke-username example-user
```

For an existing session:

```powershell
$env:BAHAMUT_HEADLESS_SESSION_ID = '...'
python -m tools.headless_client --phase=c --username=example-user
```

Password and session values are rejected on command-line options.

## Harness scope

The pure-Lua suites cannot drive event scripts that yield through
`callClientFunction`. Test those event and director paths through a C++ fixture that exercises
`ProcessMapBackendSubPacket`.
Pure Lua tests cover bindings, data tables, and hooks that do not yield.

The [harness README](../src/test/tests/harness/README.md) states what the
shared helpers touch, including the test database. Fixture directories carry
their own evidence notes. The
[command identity fixtures](../src/test/tests/fixtures/commands/README.md) hold
the synthesis and gathering command identities, and the
[World party chat fixtures](../src/test/tests/fixtures/world_party_chat_00c9/README.md)
hold synthetic `0x00C9` subevent bytes.
