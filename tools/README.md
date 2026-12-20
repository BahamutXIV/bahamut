# Tools

Run repository tools from the repository root. Scripts at the top of `tools/`
run by path, as in `python tools/<name>.py`. Packages and `tools/ci/` modules run
with `python -m tools.<module>`. Options belong to each tool's `--help` output
where it has one.

## Build and testing

| Command | Use |
|---|---|
| `python tools/build.py` | Configure and build |
| `python tools/build.py --launch` | Build Release services, check the database, and start the stack |
| `python tools/build.py --preset debug` | Configure and build Debug |
| `python tools/build.py --target <name>` | Build one target |
| `python tools/build.py --build-only` | Build without configuring |
| `python tools/build.py --python <path>` | Select the CMake Python interpreter explicitly |

The [setup guide](../docs/operations/setup.md#configure-and-build) owns the
build walkthrough, and `python tools/build.py --help` lists every option.

`python tools/parallel_tests.py --database <test database>` runs `bahamut_test`
as parallel native shards beside Lua file shards, each against its own database
clone, balanced by earlier durations, then runs `bahamut_unit_test` once. `--lua-shards` defaults to 3. See
[parallel runs](../docs/testing.md#parallel-runs) for selection and coverage checks.

`python -m tools.ci.sanity_checks` runs the portable repository checks. Pass a
base ref such as `origin/main` for pull-request scope. The
[testing guide](../docs/testing.md) lists the build and test commands.

Focused checks under `tools/ci/` expose Python module entry points. Their
docstrings define their exact scope. The `check_*` modules run through the
sanity checks, except `python -m tools.ci.check_script_reachability`, an
advisory report of Lua scripts no load path reaches. It exits 0 unless Git
cannot enumerate the tracked scripts, and it needs Git.

Python dependencies: `tools/requirements.txt` lists the runtime tools,
`tools/requirements-dev.txt` the pinned `ruff` and `clang-format` the sanity
checks need.

## Codegen

`python -m tools.codegen` regenerates the committed tables and reference
outputs. Add `--check` to verify them without writing.

Generators live under `tools/codegen/`. The
[Codegen policy](../docs/codegen-policy.md) defines source ownership and
review rules.

## Database

`python tools/dbtool.py` manages setup, updates, backups, restores, migrations,
accounts, and local service launch. Use `python tools/dbtool.py --help` for the
command index.

Connection settings resolve from tracked defaults, local `settings/network.lua`,
then the five
[canonical SQL environment variables](../docs/operations/configuration.md#sql-environment-and-logging-aliases).

| Command | Use |
|---|---|
| `settings` | Print redacted database settings |
| `plan` | Show SQL application order |
| `check` | Diagnose configuration, access, schema, conflicts and pending migrations without writing |
| `setup --if-empty` | Seed an absent or empty database. Leave an existing schema alone |
| `update --force` | Apply SQL and migrations while retaining player data |
| `backup` | Write a plain SQL dump under `db-backups/` |
| `restore <dump>` | Restore a dump file and refresh static content |
| `restore <dump> --raw` | Restore without a content refresh |
| `refresh` | Reconcile migrations and reseed SQL content while retaining protected player rows |
| `migrate` | Run idempotent migrations |
| `reseed <table...>` | Reseed selected data tables |
| `reset --yes` | Back up, then drop and reseed the database |
| `launch` | Start built local services after occupancy checks and confirm fresh startup readiness |
| `create-account <username>` | Securely prompt for a new account password |
| `ban-account` | Ban an account |
| `unban-account` | Remove an account ban |
| `list-accounts` | List accounts and bans |
| `reset-lockout` | Clear login lockout state |
| `show-lan-ip` | Print this machine's LAN address for launcher and firewall setup |
| `defender-exclusions` | Add Windows Defender exclusions for the repository and service processes |

Launch configuration, ownership, readiness signals and failure cleanup are
documented in the [live stack runbook](../docs/operations/live-stack.md#start-services).

For non-interactive account provisioning, pass the password on standard input
with `create-account <username> --password-stdin`. Passwords are never accepted
as command-line arguments.

Read [database maintenance](../docs/database/maintenance.md) before destructive
operations. Migration contracts live in
[`tools/migrations/README.md`](migrations/README.md).

## Other tools

| Tool | Use |
|---|---|
| `python -m tools.format_lua {install,check,format}` | Install the pinned Lua formatter, then check or apply formatting on authored Lua |
| `python -m tools.ci.docker_checks {accept,external-smoke}` | Accept the loaded Docker candidates in an isolated stack, as the container workflow does |
| `python -m tools.ci.native_test_db --state <file> {prepare,cleanup}` | Create and remove the dedicated database for a hosted native test job |
| `python -m tools.ci.lua_binding_inventory --stats` | Print unique-name counts of the Lua registrations in C++ that the binding checks consume |
| `python tools/generate_ipc_stubs.py <build dir>` | Regenerate `ipc_stubs.h`, which CMake otherwise generates during configure |
| `tools/deploy.sh` | Deploy host script that pulls registry images and restarts the stack, described in [deployment](../docs/operations/deployment.md) |
| `python tools/service_log.py`, `tools/settings.py`, `tools/database.py` | Shared helpers for log reading, Lua settings text and database connections, not commands |

## Runtime checks

`python -m tools.ci.startup_checks` checks service startup and logs.
`python -m tools.headless_client` exercises the headless protocol client.

The [live stack guide](../docs/operations/live-stack.md) defines when to use these tools
and how to interpret their results.
