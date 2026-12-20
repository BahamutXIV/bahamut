# Database migrations

The top-level `sql/*.sql` files define a fresh database. Migrations carry an
existing database to the same shape. Schema or data changes made after the
SQL tree was published are numbered migrations starting at `001`.

## Change contract

A schema or data transition lands with both the updated `sql/*.sql` file and
an idempotent migration. Retiring a table removes its top-level seed file.
Fresh setup and reset apply the top-level SQL tree and the SQL of enabled
deployment modules, and run no migration.
Update, refresh, and a non-raw restore also run migrations. A change that
moves a row an earlier migration asserts on also extends that migration's
accepted shapes in the same change, so its `needs_to_run` keeps answering no
on the new `sql/` shape.

Refresh runs every migration before it applies the SQL tree and again after.
The first pass is where a rename lands: `CREATE TABLE IF NOT EXISTS` on the
new name, or a content reseed under it, would otherwise create an empty
table beside the old one and the rename would find both. The second pass is
for a migration whose preconditions are only met once the tree has created a
table or seeded rows. Write `needs_to_run` so that either pass answers no on
the target shape. `sql/` is that shape.

Migration files use `NNN_description.py`. Numbers only move forward. Do not
rename or remove a migration after it has been shared.

## Idempotency

There is no migration ledger. Each migration inspects the database and decides
whether its change is needed.

`check_preconditions` verifies dependencies. `needs_to_run` detects the target
shape. `migrate` applies the change. Imports, `check_preconditions`, `needs_to_run`
and their helpers must remain read-only. Check calls these paths without
running `migrate`. They may read local sources and SELECT/SHOW metadata or
rows, and may reject a named conflict. They must not write or begin a
transaction. A repeated run against the target shape
must do nothing.

A raised error stops the runner. Fix the cause and run the command again.

## Template

```python
"""Add `chara.example_flag`."""

TABLE = "chara"
COLUMN = "example_flag"


def migration_name() -> str:
    return "add chara example flag"


def check_preconditions(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.tables "
        "WHERE table_schema = DATABASE() AND table_name = ?",
        (TABLE,),
    )
    return cur.fetchone() is not None


def needs_to_run(cur) -> bool:
    cur.execute(
        "SELECT 1 FROM information_schema.columns WHERE table_schema = DATABASE() "
        "AND table_name = ? AND column_name = ?",
        (TABLE, COLUMN),
    )
    return cur.fetchone() is None


def migrate(cur, db) -> None:
    cur.execute(
        f"ALTER TABLE `{TABLE}` ADD COLUMN `{COLUMN}` tinyint(1) NOT NULL DEFAULT 0"
    )
```

Add the same column to the matching `sql/*.sql` file in the same commit, and a
test that the migration is idempotent next to the existing dbtool tests.
