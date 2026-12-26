# Guildleve definitions

Each region contains one `<guildleve_id>.yaml` definition per Guildleve.
SQL supplies catalog metadata. These files supply Bahamut calibration for
placement and objective mappings. `data/guildleve_rewards.yaml` holds the
per-leve gil amounts; the reward rules are in `docs/scripting/guildleves.md`.

Every value in these files is Bahamut calibration: server-authored data that
does not authenticate retail placement or rewards.

The native loader checks the full definition set against the SQL catalog,
native item and actor-class catalogs, and global Aetheryte camp/zone data
before publishing an immutable snapshot. It retains every optional field and
ordered aim, marker and stage entry. In a plain roster, a roster or marker ID
without a spawn row is allowed and spawns nothing, so such a run keeps its
aims open until its time limit or an abandon. Staged, runner, reveal, point
and defense blocks require their spawn rows. Catalog
mob display IDs remain distinct from actor classes and projection IDs.

Live use requires its own strict Map ownership, population and gathering
bindings. Definition loading does not create actors, accept an attempt,
grant items or rewards, or enable Fieldcraft. Existing explicit Lua
registration and the generic Guildleve path keep their own admission rules.

Optional director blocks (`aim_includes_earlier`, `stages`, `stage_markers`,
`runner`, `runners`, `reveal`, `adds`, `allies`, `drops`, `points`, `supply`
and `survive`) extend a battle
placement. Each is checked against the placement's
objective mode, aim projections and catalog aims; a placement without them is
a plain roster. Lua indices published from them are 1-based.

An optional `clear_credit_aim` (0 to 3) names an item aim without a roster.
The clear credits it once every other aim is complete.

An optional `held_back: true` keeps a placed Guildleve out of every publisher
offer and refuses its accept and start, for a leve whose enemy has no usable
actor class. Every placement whose aims use the placeholder leve dodo class
9111237 (the client's dummy rows) carries it. The placement and its spawn rows
stay loaded, an attempt accepted earlier can still be abandoned, failed or
claimed, and removing the key releases the leve.

An `adds` rule with `credit_aim` (0 to 3) counts an item row the catalog stores
no target for. The server sets the target to the number of rules that credit
it when it attaches the placement.

A regional placement without a `faction` block needs a catalog row with no
credit requirement, a time limit and a level of 1, 5, 10, 20, 30 or 40, or a
level-100 row with an `encounter_level` of 1 to 50. An optional `faction` block marks a faction Guildleve:
`id` (1 Brotherhood of the Broken Blade, 2 Azeyma's Shields, 3 Horn and Hand;
it must be the faction of the catalog authority), `credit_reward` (0..9999,
default 10, paid once on the first claimed completion; a regional placement
without the block pays 10
credits to the faction matched by its catalog objective or authority, as calibration) and `credit_cost`
(0..9999, taken by a fresh accept; defaults to 0 below catalog level 50 and to
the catalog credit requirement from level 50). Only `kill_all` and
`kill_for_items` accept it, and the catalog row must be a class-type-1 row of
level 20, 30, 40 or 50 with a time limit. A regional placement without the
block that still needs credits fails to load.

`data/guildleve_bonus_chests.yaml` accepts two optional lists. Each
`leve_gil_overrides` row (`guildleve_id`, `gil_min`, `gil_max`, optional
`items` of `{item, quantity}`) replaces the tier gil of that leve with a
uniform draw in the range and, when it lists items, replaces the level-band
item pick. Each `faction_pools` row (`guildleve_id` inside a faction id range,
1 to 16 `entries` of `{item, min_quantity, max_quantity, weight}`) sets the item
table of a faction chest; an entry with item 0 stands for the level-band pool.
Both lists are checked against the catalogs at startup, and empty lists leave
the chest as it was.

Level 30 and 40 battle placements and the faction placements carry
Bahamut-authored battlefield positions and ring rosters sized by the catalog
aims. A faction placement pays a flat credit reward.
