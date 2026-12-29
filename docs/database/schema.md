# Database schema

The top-level `sql/*.sql` files define the database used by a fresh setup. Each table has one
SQL file containing its schema and any seed rows.

## Ownership

Account tables belong to auth and lobby. Character tables hold persistent
player state shared by world and map. World, map, and content tables use names
for the domain records they contain. Tables named after client sheets contain
decoded client data.

The SQL file is canonical for a table's columns, keys, and seed shape. C++ and
Lua consumers should follow that contract instead of maintaining another
schema description.

Shop stock is owned by `scripts/data/shops.lua` and the generated
`scripts/data/gc_seal_shop_items.lua`. Neither stock catalog is a database
table. Item metadata and saved inventory/currency mutations keep their
database owners. See the [trade guide](../gameplay/trade-transactions.md) for
stock authoring and purchase rules.

Gathering points and land reward catalogs are owned by
`data/gathering.yaml`. Fishing areas, pools, fish entries and bait rules
are owned by `data/fishing.yaml`. These static catalogs have no database
tables. Shared fish/spear point definitions remain in the gathering product.
Accounts, progression, inventory, bait and equipment remain saved player data.

`chara_appearance` stores exactly one row per character. Its `character_id`
primary key owns that one-to-one relationship.

`chara.head_hidden` and `chara.main_hand_hidden` hold the player's `/display`
choices. `chara_appearance` keeps the worn graphics whatever these columns say.
`chara.action_queue_enabled` holds the `/actionqueue` choice and defaults to on.

The `chara.content_return_zone_id`, `content_return_x`, `content_return_y`,
`content_return_z` and `content_return_rotation` columns hold the public
position a character held before entering a content area such as a trial or a
quest battle. A NULL zone means no return point. The map server writes them
with the character position on entry and clears them when the character
returns to the public area. While they are set, the save that ends the map
session writes the return zone to `destination_zone_id` when no transfer is
pending, so the world routes the next login to the map that hosts it. Saves
made while the session runs leave `destination_zone_id` alone, because the
world reads it again for a repeated session-ID frame of a live session. A content area
ends with its session, so a login or reconnect that finds a return point sends
the character back to it.

`seamless_zone_change_bounds` holds the same-region boxes that flip the active
zone in place. Each box may carry a height band in its two nullable height
columns, and a band needs both bounds. `zone_lines` holds the crossings between
two zones in different regions, which take a loading screen instead. Both
tables name the second horizontal axis of a box `z` and hold world z there. The
height columns hold world y. The Grand
Company offices (232, 233 and 234) exit to their cities through `zone_lines`
rows rather than actors.

`actor_spawn_quest_gates` binds a spawn placement to a scenario quest by
`spawn_location_id` and `quest_id`, its composite key. A placement may have one
row per quest. A bound placement streams only to a character whose in-progress
quests include at least one of them. A placement without a row is visible to
every character in its zone and private area. The gate is authored as the
placement's `quest_gate` record in `data/zones/*/spawns.yaml`, from which
`python -m tools.codegen.build_zone_spawn_seeds` writes the seed. An installed
database may hold other spawn ids. Migrations resolve placements by unique id,
class, zone, private area name and level.

Ambient mob client class paths come from the nonempty `actor_class.class_path`
value for the pool's `actor_class_id`. The profile's YAML `client_class_path` is a
fallback only when that catalog value is blank. Keep a fallback path when the
catalog has no mapping. Do not use it to override a canonical actor_class path.

## Map writer ownership

[`map_writer_ownership`](../../sql/map_writer_ownership.sql) stores the last
writer token for each logical Map endpoint. Production Map startup acquires a
MariaDB named lock on its database connection before initializing the runtime.
All Map database calls stay on that owning thread and connection. The lock
remains held through shutdown saves and runtime destruction.

A busy lock is awaited for two seconds, up to three attempts. If another
connection still holds it, startup exits and logs that connection's id. The
holder is a live duplicate Map or a half-open connection from a crashed one
that the server has not timed out through `wait_timeout`. Check `SHOW PROCESSLIST`
and end the connection yourself once it is confirmed stale; Map never ends
connections.

Ownership is validated when a connection opens, so a reconnect proves it
before any statement runs, and every five seconds from the Map tick. Statements
are not validated individually. After connection loss, the same runtime can
resume only while its stored token is current. A replacement changes the token
under the lock, so an older runtime cannot resume writing after takeover. A
superseded token fences the writer at once. Three consecutive failed periodic
validations, about fifteen seconds, fence it too. A fenced writer refuses every
statement and Map exits through its normal shutdown. Dbtool preserves these
rows during refresh. There is no expiry that proves a writer has stopped.

The endpoint is the configured zone owner and IPC routing token. Map does not
bind a listening socket, and `BAHAMUT_BIND_HOST` does not change this identity.
Separate endpoints can write independently. See
[MariaDB named locks](https://mariadb.com/docs/server/reference/sql-functions/secondary-functions/miscellaneous-functions/get_lock)
for the connection lifetime and transaction behavior of the lock.

## Character sessions

[`chara_sessions`](../../sql/chara_sessions.sql) holds one row per logged-in
character: its id and the 16-byte random key of the zone registration that
owns it. World writes the row, with a zero lock wait, before each new zone
registration starts, and deletes it with a key match when that registration
ends. A Map reads the key under the row lock when it loads the character
for admission. Inventory transactions and session saves then recheck it under
the same lock, so a writer retained from an older login, or from one that has
ended, cannot commit after a replacement starts.

## Guildleve and airship character state

These tables hold per-character state that must survive a relog or crash and
commit in the same transaction as inventory, allowance or reward changes. Every
row is keyed by `character_id`, so each table is in the character delete list.
Guildleve definitions and placements are not here. Static content lives in
`sql/guildleve.sql`, `data/` and `scripts/guildleves/`. Live actors and area
slots are runtime memory. `src/map/guildleve_journal.{h,cpp}` reads and writes
the guildleve tables, and `src/map/inventory/guildleve_items.cpp` handles item
receipts and claims. `dbtool update` creates every table here from `sql/`.

| Table | A row is |
|---|---|
| `chara_faction_credits` | A character's faction credits with one of the three guildleve factions, capped at 9999. Debited when a faction leve is accepted and awarded once per leve by the claim transaction (faction leves and regional leves matched to a faction). |
| `chara_guildleve_allowance` | The character's remaining allowance and the last 12-hour boundary applied. One row per character. |
| `chara_guildleve_offer` | The guildleve currently offered in one publisher, category, pack and slot, and the cycle generation that chose it. |
| `chara_guildleve_offer_cycle` | The last 12-hour boundary and generation processed for one publisher and category, so a missed cycle selects once. |
| `chara_quest_guildleve_regional` | An accepted regional guildleve in one slot, with attempt state, objective progress, reward and the percent a history bonus leve adds to it. |
| `chara_quest_guildleve_history` | A completed or failed regional attempt and whether its reward was claimed. |
| `chara_quest_guildleve_local` | An accepted local commission in one slot, with its variant, attempt state and attempts remaining. |
| `chara_quest_guildleve_local_crafts` | One craft submitted for a local attempt, with its token, outcome and quality. |
| `chara_quest_guildleve_local_appraisals` | One successful local craft with the appraisal already scaled by `LOCAL_GUILDLEVE_APPRAISAL_MULT`, so a later setting change never rescales past work. |
| `chara_quest_guildleve_local_terminals` | A local commission that was delivered or abandoned, copied out of the local table with the reward granted, so a repeated turn-in applies once. |
| `chara_quest_guildleve_item_acquisition` | An item granted when an objective mob dies in a kill-and-collect guildleve, with its inventory instance and `consumed_at`. |
| `chara_quest_guildleve_evidence` | One ordered stage receipt, with the item that stage granted. |
| `chara_quest_guildleve_gather_action` | One gathering step receipt for a gathering guildleve, with the item it granted. |

Evidence rows are the stage receipts of interaction, tutorial and item
collection objectives. A stage that grants no item has `item_id` 0, and those
rows are deleted when the attempt ends. Item acquisition and gather action
rows work the same way for mob drops and gathering. All three name the exact
inventory item instance so the attempt can claim or remove it after a disconnect.

`chara_airship_bookings` holds one row per character for the current airship
booking, created from `sql/chara_airship_bookings.sql`. The row stores the
quoted route, scenes, exit position and fare, the payment actually taken as
gil or a specific ticket instance, and the refund results. A version and operation id make a retried or
uncertain save resolve the existing booking instead of charging twice. The
booking saves with the inventory or gil debit. Native code in
`src/map/transports/airship_persistence.{h,cpp}` reads and writes it.

## Armoire storage

`chara_armoire` stores a character's set of catalog item IDs. Its primary key
is `(character_id, item_id)`. Rows have no instance, quality, quantity or inn
identity. An empty set has no rows. Dbtool protects entitlements during update and refuses
reseed.

The lobby's character delete removes entitlements with the other character
rows.

## Retainer storage

`retainer_inventory` is the retainer's counterpart of `chara_inventory`. A row
links one `item_instances` row to a retainer, a package and a slot. Both owner
tables share `item_instances`, so a stack moves between a character and a
retainer by changing which table links it. The key on `item_instance_id` lets
one owner hold an instance at a time, and the key on retainer, package and slot
keeps slots unique. `retainer_id` references `retainers.id`.

A retainer owns three packages. Normal (package 0) holds 150 slots, the gil and
crystals package (99) holds 320 and the Bazaar package (7) holds 10. Gil is
catalog item 1000001 in package 99, as for players. The capacity table lives in
`src/map/inventory/item_package.cpp`.

`src/map/inventory/retainer_storage.{h,cpp}` loads and saves these rows. A
transfer between a character and a retainer writes both owners in one
transaction. It detaches before it attaches, creates a new `item_instances`
row for a split stack, merges into an existing stack where the item allows,
deletes a source instance that merged away once no owner row links it, and
persists slot compaction on the source side. Working state changes only
after a confirmed save. A save without an acknowledgement stays
unknown until the stored rows decide it.

## Character deletion

A delete from character select is a hard delete. The lobby removes the `chara`
row and every row keyed by that character id in one transaction, after proving
the character belongs to the requesting account. The `(server_id, name)` name
is free again afterwards. The delete list is `kDeleteCharacterDependentSql` in
`src/lobby/character/chara_make_handler.h`. It covers the `chara_*`
tables, `world_admission_credentials`, the friend and blacklist rows of other
characters that target the deleted one, and the item rows reached through the
inventory and equipment rows. An item another character still holds is kept.
Shared rows are never deleted. Linkshell membership rows go, and
`linkshells.master` resets to 0. The character's `chara_retainers` rows go. The
retainers they name go with their `retainer_inventory` rows and item
instances unless another character is linked to the same retainer, which then
keeps its row, inventory and items until its last owner is deleted.

Only `chara_jail`, `chara_sessions` and `world_admission_credentials` have
foreign keys to `chara`. A new table keyed by `character_id` must join the
delete list, and a lobby test fails until it does.

## Changes

Schema and seed changes belong in the matching `sql/*.sql` file. A change
that must update an existing installation also needs an idempotent migration
under `tools/migrations/`. A fresh install applies `sql/` and enabled module
SQL and runs no migration.

Use transactions when several writes form one gameplay or account operation.
Do not leave a partially applied operation visible after failure.

Read [`sql/README.md`](../../sql/README.md) for file shape and
[`tools/migrations/README.md`](../../tools/migrations/README.md) for migration
rules. Setup is covered by [setup.md](../operations/setup.md). Ongoing operation is
covered by [maintenance.md](maintenance.md).
