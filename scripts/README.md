# Scripts

The `scripts/` tree contains server-side Lua behavior and content for the
map service.

Startup tiers load in a fixed order. Dispatch families and zone content load
on demand and are cached by script path. The
[Lua runtime guide](../docs/scripting/lua-runtime.md) defines that contract.

Directory placement, names of returned tables, and file names follow
[conventions](../docs/conventions.md). Lua style and rules for shared state live in
the [style guide](../docs/style-guide.md).

## Layout

| Path | Contents |
|---|---|
| [`actions/`](actions/README.md) | Typed action entry points: abilities, spells, weaponskills, mob skills, gathering, and autoattacks |
| [`actor_templates/`](actor_templates/README.md) | Shared actor class behavior |
| `behests/` | Behest content scripts |
| `caravans/` | Chocobo caravan escort content scripts |
| `combat/` | Shared combat calculations |
| [`commands/`](commands/README.md) | Client command actors and GM chat commands |
| `data/` | Runtime Lua lookup data, including `mob_behaviors.lua`: the mob class behavior declarations (cohort, commands, selection), read once at startup |
| `directors/` | Director scripts for raids and caravans |
| `effects/` | Status-effect scripts. A `script: modifier` row in `data/status_effects.yaml` runs its `onGain` and `onLose` for the `holders` it names (player by default, mobs too when listed), and a `damage_taken` row runs its `onDamageTaken` |
| [`enum/`](enum/README.md) | Lua constants and identifier tables |
| `events/` | Server calendar, decoration, and population policy for seasonal events |
| `globals/` | Shared systems and interaction helpers. `globals/mobs/` registers one behavior per file into `bahamut.mobBehaviors.behaviors` (restart to apply) |
| `guildleves/` | Guildleve definitions and shared Director behavior |
| `instances/` | Instance lifecycle scripts, grouped by category then zone |
| `quests/` | Quest and director content |
| `specs/` | Declaration-only LuaLS metadata |
| `tests/` | Lua specifications run by `bahamut_test` |
| `utils/` | Low-level Lua helpers |
| `zones/` | Zone actors |

`tools/codegen/build_lua_specs.py` generates declaration-only LuaLS metadata
from `data/lua_bindings.json`. Production declarations live in
`scripts/specs/generated/`. Test-harness declarations live in
`scripts/specs/test/generated/`. These separate namespaces describe bindings
for editor tooling. The [Lua API reference](../docs/scripting/lua-api.md)
explains how to regenerate and use them. The
[authoring guide](../docs/scripting/authoring-guide.md) has recipes for adding
content.

Quest authors should begin with the
[quest scripting guide](../docs/scripting/quests.md). Optional content belongs
under `modules/` and follows the
[module contract](../modules/README.md).

Test requirements and fixture selection follow
[test authoring](../docs/ai_agents/test-authoring.md). The
[testing guide](../docs/testing.md) owns the commands.

## Comments and identity headers

Comments follow the [comment policy](../docs/ai_agents/comments-and-prose.md).
Shared conventions for a script domain live in that domain's `README.md`, such
as [`actions/README.md`](actions/README.md), or under `docs/scripting/`.

Ability, spell, and weaponskill scripts use a compact identity header with the
command ID from its [subsystem SQL definition](actions/README.md):

```lua
-----------------------------------
-- Ability: Blindside
-- Command ID: 27101
-----------------------------------
```

The separator follows the established header shape for content and is not a text
comment. Add headers to another script family only as a deliberate migration of
the whole family, backed by a canonical mapping of one file to one ID. Keep
detailed client callback contracts in
[`docs/scripting/client-event-functions.md`](../docs/scripting/client-event-functions.md).

Every other family opens with a ruled block in the form most of its files
already use. A new file takes its family's form:

| Family | Title line | Further header lines |
|---|---|---|
| `actions/` | `-- Ability: Name`, `-- Spell:`, `-- Weaponskill:` or `-- Mob Skill:` | `-- Command ID: <id>` (`-- Command IDs: <first>-<last>` for gathering) |
| `actor_templates/` | `-- Template: Name` | Optional description |
| `commands/client/` | `-- Command: Name` | Optional description |
| `commands/gm/` | `-- func: name <arguments>` | `-- desc: text` |
| `directors/` | `-- Director: Name` | Optional description |
| `effects/` | `-- Effect Name` | Optional description |
| `instances/` | `-- Content: name` | `-- Quest: name`, `-- Wiki: url`, optional description |
| `quests/` | `-- Quest: Name` | `-- Quest ID: <id>`, `-- Quest Actor: <actor>`, `-- Wiki: url` |
| `zones/` | `-- NPC: Name`, `-- Mob: Name`, or `-- Zone: Name` for `Zone.lua` and `DefaultActions.lua` | Optional `-- Actor Class ID: <id>` |
| `tests/` | `-- Spec: Title` | Optional description |
| `behests/`, `caravans/`, `combat/`, `data/`, `enum/`, `events/`, `globals/`, `guildleves/`, `utils/` | Plain title | Description; generated files add `-- GENERATED from <source>` |

A header carries no date, author, or history.

Label other opaque numeric IDs at the use site with `Trait`, `Status`, `Item`,
`Message`, or `Command`. Named Lua constants do not need a second label.
