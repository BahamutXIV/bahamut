# Conventions

Repository placement, identifiers, and naming use one canonical home per fact.
The source tree remains the canonical inventory of files and folders.

## Service tree

Keep `auth`, `lobby`, `world`, and `map` separate under `src/`. Shared
infrastructure belongs under `src/common`. Tests mirror source ownership under
`src/test`.

Third-party libraries stay behind wrappers owned by Bahamut. The
[C++ architecture guide](server/architecture.md) owns service boundaries.

## Script tree

Lua code lives under `scripts/` by role. The
[`scripts/` directory map](../scripts/README.md#layout) defines the top-level
homes.

Do not add empty organizational folders. A new role earns a folder with its
first real file.

## Static data

One fact has one canonical home. Placement follows the consumer and lifecycle.

| Home | Use |
|---|---|
| `data/` | Codegen sources, manifests, and provenance |
| `scripts/data/` | Runtime Lua lookup tables |
| `scripts/enum/` | Symbolic Lua constants and identifier maps |
| `sql/` | Bulk data loaded by C++ services |
| `settings/default/` | Operator configuration |

Mob population YAML under `data/` is loaded directly at map startup.
The [codegen policy](codegen-policy.md) identifies generated catalogs.

A table extracted from a client sheet keeps the sheet's words in singular
`snake_case`, such as `item`, `armor`, and `recipe`. Other SQL names describe
the domain records they contain. Character state uses the client's `chara`
taxonomy.

Curated behavior close to Lua belongs in `scripts/data/`. Large queryable data
loaded by C++ belongs in SQL. A split system may keep bulk rows in SQL and NPC
wiring in Lua.

Do not copy a fact by hand from SQL or root data into a second Lua table. Expose
the canonical value through generated output or the owning runtime.

Authored data table modules use plain nouns, such as `shops` and
`teleports`. Do not add `_catalog` or `_repository` suffixes to these
modules. Generated tables also stay plain nouns rather than separate enum
modules.

## Position coordinates

Lua position tuples put XYZ first, followed by rotation and zone ID when the
caller needs them. Do not add placeholder fields to make every position the
same shape. Native bindings keep their declared parameter order.

Write authored position coordinates and rotation with exactly three decimal
places throughout the repository: YAML, SQL, Lua, native defaults, and position
fixtures. This includes warp destinations, path points, and spatial bounds.
Generators preserve the same format. Round authored values to the nearest
0.001. Keep IDs and non-position gameplay values in their own formats.

Runtime movement and protocol calculations retain their floating-point
precision. The convention describes authored positions, not quantization of
every movement update. External evidence retains its source precision.

## Combat actor terminology

Use `mob` for server-owned combat actors, including hostile creatures, humanoids,
and allied battle NPCs. Pools are shared mob profiles. Zone templates and spawns
place them. NPC remains the broader non-player actor category.

Preserve client class paths, wire identifiers, game titles, source citations,
and persisted keys exactly as supplied. These identifiers are independent of
server filenames and type names.

## Identifier layers

A shared game concept has three distinct identifiers:

| Layer | Rule |
|---|---|
| Wire | Numeric ids are immutable |
| Lua dispatch | Use clear constants or lookup strings |
| File path | Organize content for navigation |

Wire identifiers include quest, zone, actor, content, effect, item, and spell
ids. Changing a Lua name or file path does not change the wire value.

Names follow this order:

1. The authentic 1.x client name for the same concept, taken from the
   [evidence](evidence.md), in repository casing.
2. Otherwise, an established game-development term.
3. An invented or vague name is a rename candidate. A widely known established
   name stays over a less familiar client name.

Name concepts internal to the server for the operation they perform.

Wire identifiers, generated pins, SQL identities, dispatch keys, and client
class paths never rename by style alone.

Server file paths and symbols name domains and operations. They carry no
campaign, evidence-confidence, or reference-project names. A qualifier stays
when it identifies a distinct role or resolves a real name collision. A rename
covers includes, build registration, loaders, require keys, generated
producers, tests, selectors, and documented commands. Do not leave forwarding
files.

NPC server lookup keys, including scripted content casts, use capitalized
segments separated by underscores, such as `Hob`, `Tefh_Moshroca`, and
`Man0u1_Stairs_Trig`. Use the established script and quest spelling for names.
NPC filenames use that same spelling, with a private-area suffix when needed.
The script resolver matches filenames
without regard to case. External source and wire identifiers retain their
original casing.

Spawn `unique_id` values are server lookup keys. Use bare NPC names when the
zone and private-area scope already distinguish their copies. Use a quest or
scene prefix when it identifies a distinct role or behavior. Do not add one
solely because an NPC participates in a quest. Keep one script per distinct
behavior instead of adding forwarding-only files for naming variations.

This rule covers every authored population spawn, including ambient mobs. Keep
zone and ordinal suffixes when they distinguish ambient copies, and use the
established actor spelling rather than a catalog slug. Population `pool`,
`template`, and `script` fields are lower_snake_case internal profile and
script references, not actor lookup names. `slot_key` and `link_group` remain
lowercase grouping identities. For example, `Path_Companion` is the actor
lookup key while `path_companion` remains the pool and script reference.
Opaque `Map_` placement aliases capitalize only that lookup prefix and preserve
their source hash suffix.

Keep spawn keys, quest routes, NPC scripts, exact actor lookups, and quest ENPC
registry identities consistent. A key change includes those consumers and, for
persisted SQL identities, the database migration. Lua dispatch folds case and
hyphens, but exact native
lookups do not strip quest prefixes or infer aliases.

## Namespace and casing

Lua modules live under `bahamut.*`. PascalCase members represent entity classes.
lowerCamelCase members represent modules, registries, and caches.

| Pool | Convention |
|---|---|
| C++ types and scoped enum values | `UpperCamelCase` |
| C++ functions in named namespaces and class methods | `UpperCamelCase` |
| C++ variables, local callables, and functions in anonymous namespaces | `lowerCamelCase` |
| C++ internal constants | `kUpperCamelCase` |
| C++ plain enum values | `UPPER_SNAKE_CASE` |
| C++ files | `lower_snake_case` |
| SQL tables and columns | `lower_snake_case` |
| Lua functions, modules, and locals | `lowerCamelCase` |
| Lua folders | `lower_snake_case` |
| Lua files | the PascalCase spelling of a client class or data key (`GuildleveCommon.lua`, `content/Battlecraft.lua`); otherwise `lower_snake_case` |

Spellings required by external APIs, generated interfaces, and wire contracts
stay as supplied. C++ names do not rename Lua binding keys, setting keys, SQL
identities, or dispatch keys.

The [style guide](style-guide.md) owns language formatting.

## Module suffixes

A suffix is optional and must describe the code present. A file with no suffix
holds a plain type or a namespace of related functions. A suffixed file's
principal type carries the same suffix in `UpperCamelCase`. A function-only
module does not need an owner type to match its file name.

| Suffix | Role |
|---|---|
| `_registry` | Registers and looks up definitions or entries by identity |
| `_manager` | Coordinates domain operations, transitions, and owned lifecycle |
| `_container` | Owns a collection with one defined owner and lifetime |
| `_loader` | Builds objects or modules from a source, then hands them off |
| `_handler` | Handles a request, packet, event, or named event lifecycle |
| `_runtime` | Executes or coordinates operations during service or script execution |
| `_service` | Owns a service-wide facility and its operating lifetime |
| `_cache` | Retains reusable results under a defined invalidation or lifetime contract |
| `_state` | Holds a runtime state snapshot |
| `_state_machine` | Owns the transitions of a state |
| `_parser` | Turns text or bytes into a value type |

A new suffix earns its place by describing a role that recurs, not a single
file.

A helper module of related operations uses plural `_utils`, as in
`class_utils/` and `job_utils/`. A module that owns gameplay operations takes
a domain name instead.

Database access has its own rule. A domain owner issues its own prepared statements
rather than delegating to a class for each table, so persistence code gets no
interface of its own. The [C++ architecture guide](server/architecture.md) owns that
boundary.

Infrastructure that serves a whole service takes the service name as a prefix,
which separates transport, engine, and lifecycle code from the gameplay
subsystems beside it.

Large runtime types delegate rather than accumulate. State that belongs to a
collection moves to a container, static data moves to a data module with a plain noun
module, and lookups move to a registry, which keeps the owning type
responsible for identity and sequencing.

## Zones

Create one flat folder under `scripts/zones/` for each place name. Zone ids
sharing a place name and layout share that folder. Use the cryptic zone id only
when the zone data has no place name. Remove apostrophes rather than replacing
them, so `Ul'dah` becomes `Uldah`. Display names keep their punctuation.

`kZoneLayoutMap` in `src/map/lua/lua_host_runtime.cpp` maps each zone code to
its folder.

Mob population follows the same readable folder rule under `data/zones/`.
Each `mobs.yaml` may contain multiple zone ids when those ids share a place name
and layout. Its group and spawn identities use `zone_id * 1000 + local_id`.

A zone folder may contain `Zone.lua`, `DefaultActions.lua`, and actor folders.
Files in `npcs/` and `mobs/` stay flat within each folder.

Instance lifecycle scripts live under `scripts/instances/<category>/<Zone>/`
instead of the zone folder. Categories are plural and grow with content:
`quests/` today, `trials/`, `raids/`, and `dungeons/` as that content arrives.

An actor from private content still belongs to its parent zone actor folder.
Add a suffix derived from the class only to resolve a name collision.

## Actor templates

Shared actor behavior belongs under the client class-path grouping in
`scripts/actor_templates/`.

Mob families use one PascalCase file per family. Retainer, map object,
object, and populace templates stay in their matching class-path subtree.

Use a zone actor file when behavior belongs to one actor placement.
Use an actor template when behavior belongs to the shared actor class.

## Quests

Quest display names use `Title_Case_With_Underscores.lua`. Remove apostrophes
and markup from file names. Use the actor label only when no translated display
name exists.

Quest scripts are grouped by taxonomy under `scripts/quests/`. Main scenario
city arcs use a city folder. Side quests remain flat under `side/`.

Use an order prefix for a quest chain. Add the client disambiguation suffix
when quests share a display name.

Keep one quest entity per file. Quest flags, interaction sections, director
hooks, and quest logic stay with that entity.

The [quest framework](scripting/quest-framework.md) owns authoring behavior.

## Actions and commands

`scripts/actions/` holds battle and gathering action scripts. Abilities,
spells, weaponskills, mobskills and gathering leaves live under their
respective family directories. The shared auto-attack script is
`scripts/actions/auto_attack.lua`. `scripts/commands/`
holds client command actors under `client/` and GM chat commands under `gm/`.

Client command entry points use PascalCase because class-path dispatch
selects them directly. Registered battle actions execute through their typed
native owner. Unsupported client command fallbacks close the event. Action-family leaves use
lower_snake_case (`aegis_boon.lua`, `breath_of_the_dragon.lua`), including the
`default.lua` fallback. The battle-command registry maps command IDs to their
exact leaf paths.

The file casing distinguishes a dispatched game entity from organizational
code. Do not normalize that distinction.

## Other script placement

Modules for game systems live under `scripts/globals/`. Helpers for each class
live under `scripts/globals/class_utils/`. Guildleve definitions and director lifecycle
scripts live under `scripts/guildleves/`. Reusable icon and animation helpers
live in `globals/guildleve.lua`.

Actor-named entity files use PascalCase. Action leaves, organizational Lua,
data leaves, effect scripts, and tools use lower_snake_case.

## Callback names

Keep established callback names when moving a callback from a global function
to an entity table. Changing storage shape does not rename the runtime
contract.

Action helpers and bound handle methods use lowerCamelCase. Job helpers name
the operation they perform, such as `useBenediction` or `castEsuna`, rather
than the callback phase that called them.

## C++ operation names

C++ runtime methods describe the server operation. Packet constants, builders,
and receiver types describe the wire.

Rename an operation when its current name is wrong about the behavior or the
[naming order](#identifier-layers) makes it a rename candidate. Verify the
behavior through the packet structure, parameters, and evidence before changing
the public method and matching enum values.
