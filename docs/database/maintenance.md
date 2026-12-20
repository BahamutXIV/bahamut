# Database maintenance

Operator procedures for the live server database: resetting quest progress,
clearing characters, and avoiding an accidental full wipe.

## Connecting

The server uses a MariaDB database named `bahamutdb`, reachable at
`127.0.0.1:3306` by default in local Docker hosting. Deployed Compose does not
publish the database port. Its services and tools connect as `bahamutadmin`,
using the password in the deploy host's `.env`. Only the MariaDB service
receives the root password.

For a native installation, configure `SQL_LOGIN` and `SQL_PASSWORD` in
the ignored local `settings/network.lua`, or use the supported
`BAHAMUT_NETWORK_SQL_LOGIN` and `BAHAMUT_NETWORK_SQL_PASSWORD` environment
overrides. The [configuration guide](../operations/configuration.md) lists
the complete canonical override names.

For programmatic access, use `tools/database.py`:
`database.LoadDatabaseSettings()` followed by `database.Connect(settings,
settings.database)`. The connection uses the `mariadb` python package. There is no
subcommand for arbitrary queries. Write a small script against these two calls
for maintenance needed only once.

## Check and refresh

`python tools/dbtool.py check` reports a masked target, state, concrete cause
and one next action. Check reads configuration, connects to the selected
database, checks table metadata and calls migration preconditions and pending
predicates. It never creates a
database, applies SQL, runs a migration, refreshes content, backs up or writes
player rows.

Check reports the first failing state, from configuration through pending
migrations, and never reports an unreadable database as absent. Ready means
required tables exist and no migration is pending; it does not validate rows.

Refresh is the normal reconciliation path for an existing schema. It reseeds
content tables, keeps structure-table rows, and leaves protected account,
character and runtime rows and custom tables in place, subject to each
migration's stated domain changes. Source-owned content and event rows may be
replaced. Refresh rejects local content files that would seed protected player
tables.

A successful Check is not a promise that a later write is conflict-free.
Operation-time guards can stop a migration at a named row or schema conflict.
Inspect that cause and preserve conflicting rows before retrying. Earlier
autocommit statements and DDL may remain after a later failure; transaction
rollback applies only where the migration explicitly owns a transaction.
Preserved custom content can continue to appear pending after reconciliation.
Do not use reset as a remedy for either condition.

## Key tables

| Table | Key or role |
|---|---|
| `chara` | Character id |
| `chara_*` | Character id in child rows |
| `chara_quest_scenario` | Quest phase, flags, data, and counters |
| `chara_vars` | Named character values and expiry |

The three opener quest ids for starting cities are 110001 (Limsa), 110005
(Gridania), and 110009 (Ul'dah).

## Discipline for any mutation

Stop the map service before touching character or quest rows. An in-memory
player session overwrites the database on save.

Run `python tools/dbtool.py backup` before mutating data. It writes a plain
SQL dump under `db-backups/`. Restart map after verifying the mutation.

## Recipe: reset quest progress, keep characters

```sql
UPDATE chara_quest_scenario
SET current_phase = 0,
    quest_flags = 0,
    current_counter_0 = 0,
    current_counter_1 = 0,
    current_counter_2 = 0,
    current_counter_3 = 0,
    quest_data = '{}'
WHERE character_id = ?;
```

Leave `quest_id` untouched. The affected characters replay their openers from
the start. Character records remain.

## Recipe: delete all characters, keep accounts

Deleting a character from character select already removes the `chara` row
and every row keyed by its character id. See
[schema.md](schema.md#character-deletion). Use this recipe only for bulk
removal outside the client. Delete the target character's rows from every
`chara%` table by `id` / `character_id`, leaving the `accounts` rows alone.
Effect: character select comes up empty for that account, but the account can
still log in and create new characters.

## Full-reseed warning

`python tools/dbtool.py reset` backs up the database, then performs a full
drop and reseed, which also destroys accounts. If a backup cannot be created,
the reset stops before dropping anything. `--no-backup` is the explicit
emergency escape hatch. Do not use reset to clear only characters. Use the
focused recipes above.

## Restore a dump

`python tools/dbtool.py backup` writes one plain SQL dump,
`db-backups/<database>_<stamp>.sql`. Restore it with
`python tools/dbtool.py restore db-backups/<database>_<stamp>.sql --yes`.
Restore refuses before it drops the database unless the path is a file, the
file is not empty, and its last non-blank line is the dump tool's
`-- Dump completed` trailer, which a truncated dump lacks. It then drops the
database, loads the dump, and reconciles it against the current `sql/` tree
the same way refresh does. Pass `--raw` to load the dump exactly as written
instead. Stop the four services first.

In Docker, the [Docker database commands](../../docker/README.md#database-operations)
mount `db-backups/` into the tools container, so the automatic backup survives
after the temporary container exits.

## Schema evolution

[`tools/migrations/README.md`](../../tools/migrations/README.md) owns the
migration convention and the module template. `update --force` runs migrations
before and after reapplying the SQL tree, preserving protected account,
character and runtime tables. `reset` drops and reseeds from `sql/` directly
and runs no migration.

See [live-stack.md](../operations/live-stack.md) for starting and stopping the live stack.
Initial database setup is in [setup.md](../operations/setup.md).
