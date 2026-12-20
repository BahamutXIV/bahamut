# SQL

The top-level `sql/*.sql` files define the schema and seed data for a fresh
database. Each table has one SQL file containing its DDL and any seed rows.

Gathering definitions and policy are authored in `data/gathering.yaml`.
Fishing definitions are authored in `data/fishing.yaml`. Ordinary stock
is authored in `scripts/data/shops.lua`; GC stock is generated from
`data/gc_seal_shop_items.csv`. The
[trade guide](../docs/gameplay/trade-transactions.md) describes the runtime
owners.

Table names, column names, service ownership, and transaction rules live in
the [schema guide](../docs/database/schema.md).

Generated seed sections carry a source marker and ordinary zone headers where
the source is partitioned by place. Regenerate them from the owning manifest
and leave the surrounding hand-authored DDL intact. Authored coordinates and
rotation use the repository's [three-decimal convention](../docs/conventions.md#position-coordinates).
Name files and tables for the
domain records they contain. Provenance stays in source markers and manifests.

A fresh install applies the files in this directory and any enabled module SQL,
with no migration. A schema or data change needed by existing installations
must also include an idempotent migration under `tools/migrations/`. Read the
[migration rules](../tools/migrations/README.md) before changing a table.

Database setup and operations are covered by
[setup.md](../docs/operations/setup.md) and
[maintenance.md](../docs/database/maintenance.md).
