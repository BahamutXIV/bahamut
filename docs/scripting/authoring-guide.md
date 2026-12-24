# Authoring guide

Short recipes for common content changes. Each one names the files to touch,
a real small script to copy, how the change reaches a running server, and the
check to run. The owning page has the full contract.

Run every Python command from the repository root. Content changes also follow
the [evidence standard](../evidence.md) and the
[naming rules](../conventions.md#identifier-layers).

## Reload rules

Two switches decide how a Lua edit reaches a running map service.

- Set `BAHAMUT_LUA_HOT_RELOAD=1` in the environment before the map service
  starts. Saved Lua edits then reload. Without it, restart the map service.
- A GM can reload one file on the map process that ran the command with
  `!reloadquest`, `!reloadcontent` or `!reloadglobal`. See
  [GM commands](../operations/gm-commands.md).

Data read at startup needs a restart whatever the switch. That covers
`data/**/*.yaml` population files, SQL content, and the native action and
gathering catalogs. The [Lua runtime guide](lua-runtime.md#load-order-contract)
lists what reloads.

## NPC or event script

Files: `scripts/zones/<Zone>/npcs/<unique_id>.lua` and, for a new placement,
a record in `data/zones/<zone>/spawns.yaml`.

1. Pick the actor class from `sql/actor_class.sql` and add a spawn record with
   a unique `id`, the `actor_class_id` and a `unique_id`. Copy the `Pepeli`
   record in `data/zones/central_shroud/spawns.yaml`.
2. Name the script after the `unique_id`. It replaces the actor class's script
   under `scripts/actor_templates/`, so add one only when this NPC differs from
   its class. Copy `scripts/zones/Central_Shroud/npcs/Pepeli.lua`:

```lua
-----------------------------------
-- NPC: Pepeli
-- Actor Class ID: 1000670
-----------------------------------

---@type BahamutActorScript
local entity = {}

function entity.onEventStarted(player, npc)
    bahamut.npc.delegateTalk(player, 'DftFst', 'defaultTalkWithPepeli_001', 20)
    player:endEvent()
end

return entity
```

3. Regenerate the seeds with `python -m tools.codegen.build_zone_spawn_seeds`.
   It rewrites `sql/actor_spawn_locations.sql`, `sql/spawn_actor_replays.sql`
   and `sql/actor_spawn_quest_gates.sql`. Commit them with the YAML.
   Then apply them with `python tools/dbtool.py reseed actor_spawn_locations`.
   No C++ rebuild is needed.
4. Restart the map service. A script-only change on an existing NPC reloads as
   described above.

Check with `python -m tools.codegen --check`. Ordinary repeated content such as
one more NPC needs no test of its own. A demonstrated bug or a new framework
path does. See [test authoring](../ai_agents/test-authoring.md).
[Client event functions](client-event-functions.md) and
[`data/zones/README.md`](../../data/zones/README.md) own the details.

## Item

Files: `sql/item.sql`, `data/enums/item.yaml`, and optionally a use handler.

1. Add a row to `sql/item.sql`. The column list is at the top of the file.
   Copy a row of the same category.
2. Add a reviewed `NAME: item_id` pin to `data/enums/item.yaml`. A new row
   without a pin fails generation. See the
   [codegen policy](../codegen-policy.md).
3. Run `python -m tools.codegen` to refresh `scripts/enum/item.lua`, then
   `python tools/dbtool.py reseed item`. The build also generates a C++ item
   header from `sql/item.sql` and the pins, so rebuild the map service.
   A food or medicine also needs a profile in `data/consumable_effects.yaml`,
   which the generator checks against `sql/item.sql`. A medicine that a
   native use path handles (resource, attribute, tonic, harmful, cleanse,
   protect or enmity) names that path with `use_family`, and every other
   medicine states `use_family: none`. An attribute medicine
   also names its `attribute_family_status_id`. The generator checks the effect
   rows against the family and emits the C++ rule table, so no native code
   names the item id. A `chance_based` raise states `success_chance`, which
   must equal the item's `effect_magnitude`. A row states
   `hq_effect_multiplier_percent` only when its equipment sheet column 78
   differs from the rules default.
4. For custom use behavior, call
   `bahamut.itemUse.register(bahamut.item.<NAME>, function(player, itemReference, target) ... end)`
   at load time from the owning script. The `EARTHBREAKER` registration in
   `scripts/quests/grand_company/twin_adder/05_Their_Finest_Hour.lua` is the
   model.
5. Restart the map service.

Check with `python -m tools.codegen --check`.
[Schema guide](../database/schema.md) and [sql/README.md](../../sql/README.md)
cover existing installations.

## GM command

File: `scripts/commands/gm/<name>.lua`. The file name is the command name.

```lua
-----------------------------------
-- func: dalamud <0|1>
-- desc: Selects Dalamud sky scene state 0 or 1.
-----------------------------------

local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 'i',
}

local fail             = bahamut.gmCommands.usageReporter('dalamud', '<0|1>')

function commandObject.onTrigger(player, state)
    -- validate state, call fail(player, message) on bad input
end

return commandObject
```

The `func:` line is the usage and the `desc:` line is the description. The
[command reference](../operations/gm-commands.md#command-reference) is built
from these headers. `permission` is the GM level and `parameters` is the
argument specifier string described under
[Input names](../operations/gm-commands.md#input-names). The map service scans
the directory at startup, so restart it after adding a file. Add the command to
the reference table.

Copy `scripts/commands/gm/dalamud.lua` for a command with arguments and
`scripts/commands/gm/getinfo.lua` for one without. For a test, see the worked
example in [test authoring](../ai_agents/test-authoring.md#worked-example).

## Zone file entry

Files: `data/zones/<zone>/*.yaml`. Each record type has its own file and its
own generated SQL. The
[zone data guide](../../data/zones/README.md) lists the files and their
consumers.

1. Add the record to the zone's file, such as an entrance in
   `entrances.yaml` or a crossing in `zone_lines.yaml`. Copy a neighboring
   record and keep `id` unique.
2. A new zone needs a directory with `zone.yaml` and a pin in
   `data/enums/zone.yaml`.
3. Regenerate with `python -m tools.codegen`. It rewrites the matching
   `sql/*.sql` seed, and for a new zone `scripts/enum/zone.lua`. Commit them
   with the YAML. Then reseed the affected table with
   `python tools/dbtool.py reseed <table>`.
4. Restart the map service. The zone family has no C++ header, so no rebuild
   is needed.

Check with `python -m tools.codegen --check`. Authored positions use three
decimal places.

## Mob

Files: `data/mob_pools.yaml`, `data/zones/<zone>/mobs.yaml`, and
`sql/mob_skill_lists.sql` for skills.

1. Add a pool to `data/mob_pools.yaml` at the highest existing `id` plus one.
   Copy the `bloodthirsty_wolf` pool.
2. In the zone's `mobs.yaml`, add a template that names the pool, then a spawn
   with `at`, `level`, `template` and `unique_id`. Template and spawn ids use
   `zone_id * 1000 + local_id`. `data/zones/gridania_206/mobs.yaml` is a
   complete small file.
3. For skills, add rows to `sql/mob_skill_lists.sql` under the pool's
   `skill_list_id` and run `python tools/dbtool.py reseed mob_skill_lists`.
   A new skill itself is an action script, which needs the
   [action recipe](#action-script) including a rebuild.
4. Restart the map service. The YAML is read at startup with no codegen or
   rebuild, and startup fails with the file path on a bad field.

Check with `python src/test/python/spawn_population_tests.py`. The
[mob population guide](../gameplay/mob-population.md) owns every field.

## Action script

Files: a row in `sql/actions.sql` and a script under `scripts/actions/<family>/`.
Families are `abilities`, `spells`, `weaponskills`, `mobskills` and `gathering`.
The ID-to-script routes are compiled into the map service, so this recipe needs
a rebuild.

1. Add the `actions` row. Its first column is the command id and its `family`
   column selects the owner. The `name` column is a label and does not route.
   Command `22310` is named `refill` in the SQL but routes to `arrow_stock`.
2. Create the script in the directory for that family. It needs exactly one
   `-- Command ID: <id>` header, or `<first>-<last>` for a range. The header
   is the route. The generator rejects a header whose id belongs to another
   family or is already routed. An id with no script header gets an empty
   route.
3. Define the family callbacks. The entry hook is optional for abilities,
   spells, weaponskills (`onBattleCommand`) and mob skills
   (`onMobBattleCommand`): a leaf that omits it runs the shared action runner.
   Define it only to gate or wrap the command. Gathering enters through
   `onGatheringAction`. Copy
   `scripts/actions/abilities/battle_voice.lua`, or for a mob skill
   `scripts/actions/mobskills/aerial_blast.lua`:

```lua
-----------------------------------
-- Ability: Battle Voice
-- Command ID: 27227
-----------------------------------

---@type BahamutAbilityScript
local abilityObject = {}

function abilityObject.onUseAbility(caster, target, params, action, actionContainer)
    bahamut.jobUtils.bard.useBattleVoice(caster, target, actionContainer)
end

return abilityObject
```

4. Run `python -m tools.codegen`. It rewrites the committed
   `src/map/*.generated.inc` definition files from `sql/actions.sql`, the
   script headers and any `abilityObject.<field>` (or the family's object name) metadata lines. Commit them with the change.
5. Rebuild the map service, run `python tools/dbtool.py reseed actions`, and
   restart the map service. Later edits to hook bodies reload as described
   above.

Define only the hooks the action uses. The
[action scripts page](../../scripts/actions/README.md) and the
[combat commands guide](../gameplay/combat-commands.md) own the contract.
Check with `python -m tools.codegen --check`.

A rule that changes damage, healing, enmity, status accuracy or a command's
start for one ability belongs in the owning class or job module, registered at
load: `bahamut.actionRules.begin(module)`, `add(stage, order, name, rule)` for
each rule, then `commit()`, after `require('globals/action_rules')`. Read enums
inside the rule, not at load.
The stages and their shapes are in the
[combat commands guide](../gameplay/combat-commands.md).

## Quest

Files: a row in `data/quests.yaml` and `scripts/quests/<category>/<Name>.lua`.
Follow the [quest authoring order](quests.md#authoring-order).

[Quest framework](quest-framework.md) defines dispatch, events and rewards.
[Instances](instances.md) and [Guildleves](guildleves.md) cover the other
content types.

## Content module override

Files: `modules/<name>/init.lua` and a line in `modules/init.txt`. Use a module
when content should stay optional or replace a hook without editing the core
script.

Copy `modules/example/init.lua`. Its override call is shown commented out:

```lua
local example = bahamut.module.new('example')

example:override('commands/client/LogoutCommand.lua', 'onEventStarted',
    function(player, command, triggerName)
        super(player, command, triggerName)
    end)

return example
```

List the module name in `modules/init.txt`, or in the ignored
`modules/init.local.txt` for a local toggle. The list is read once at startup,
so restart the map service after editing it. Actor template overrides can also
need a restart. SQL and C++ module files do not hot reload. See
[modules/README.md](../../modules/README.md) for the module rules, the
`module.yaml` content descriptor and module tests.

## Test

Put a Lua spec at `scripts/tests/<area>/<name>.lua`. The runner finds specs in
that tree. Choose the cheapest fixture that can fail for the defect, as
[test authoring](../ai_agents/test-authoring.md) describes. It includes a
worked example.

Run one spec file without the native cases:

```powershell
$env:BAHAMUT_TEST_SKIP_NATIVE = "1"
build\bin\Release\bahamut_test.exe --file "togglegm[.]lua$" --keep-going
Remove-Item Env:BAHAMUT_TEST_SKIP_NATIVE
```

The [testing guide](../testing.md#focused-tests) owns the selectors, the test
database setup and the full commands.
