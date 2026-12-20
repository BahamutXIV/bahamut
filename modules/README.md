# Content modules

Content modules add optional Lua, SQL, or C++ content to the map service.
Enable a module by listing its directory name in `modules/init.txt`.

Modules live in this tree and are off by default. A module may add custom
content, such as a new class or job, that is outside the retail behavior the
core server targets. Core never depends on a module, and a build that lists no
module is the retail server.

## Manifest

`modules/init.txt` accepts one module name per line. Blank lines and `#`
comments are ignored. A trailing slash is accepted.

The ignored `modules/init.local.txt` uses the same format for local toggles.
The effective list is the `init.txt` order followed by the `init.local.txt`
entries in file order, and a duplicate keeps its first occurrence. Lua loading,
hot reload, `tools/dbtool.py`, the content descriptor generator and the C++
source and test selection all read this list. Either file may be absent.
Docker images exclude `init.local.txt`.

The list is read once at startup, so hot reload never enables a module and a
manifest edit needs a restart. A change to the C++ modules or to a
`module.yaml`, including one made through `init.local.txt`, needs a configure
and build.

A listed module may contain Lua, SQL, C++, or any combination. SQL and C++
only modules do not need `init.lua`. Missing or empty module entries are logged
and skipped.

A Lua module enters through `modules/<name>/init.lua`. SQL files apply after
the base SQL tree. C++ files compile into the map service and require a
configure and build cycle.

```text
modules/
  init.txt
  init.local.txt
  <name>/
    README.md
    module.yaml
    init.lua
    actions/
    commands/gm/
    sql/
    cpp/
    tests/
```

Every entry is optional. The `sql/`, `cpp/` and `actions/` folders are
conventions. The map service reads `commands/gm/` (see
[Module GM commands](#module-gm-commands)). Module SQL and C++ files are
discovered recursively anywhere under the module directory, except that C++
files under `tests/` never compile into the map service.

## Module rules

- A module holds server content only. Client files, installers and launcher
  patches do not belong in this repository; the
  [asset boundary](../docs/scope.md#asset-boundary) applies to modules too. A
  module that needs client files links, from its `README.md`, a launcher
  overlay package that its author hosts.
- A module changes core only through the surfaces on this page. A change a
  module needs in core is its own pull request.
- Module SQL describes the final state and can be applied repeatedly. It
  creates and seeds the module's own rows and tables. It does not rewrite
  player data; a one-time correction of player rows is a `tools/dbtool.py`
  migration.
- A module does not require another module unless its `README.md` says so.
- Tracked `modules/init.txt` lists no module. Enable one locally in
  `modules/init.local.txt`.

Modules load in manifest order. Lua overrides also stack in that order.
Overrides cached for dispatch can reload, while actor template overrides may
require a service restart. SQL and C++ changes do not use Lua hot reload.

`module_utils.lua` loads explicitly before the loop over enabled modules. Each
`init.lua` stages its module objects and overrides in isolation. Successful
execution publishes the complete stage. Failed initial loads and reloads publish
nothing. Reloading a working module replaces its records only at commit, and
cached targets rebuild before their next dispatch.

## Lua overrides

`bahamut.module` replaces a supported hook while preserving the earlier
implementation as `super`.

```lua
local example = bahamut.module.new('example')

example:override(
    'commands/client/LogoutCommand.lua',
    'onEventStarted',
    function(player, command, triggerName)
        super(player, command, triggerName)
    end)
```

For an action script that does not define `onAbilityPrepare`, `onAbilityStart`,
`onMagicPrepare`, `onMagicStart`, `onWeaponSkillPrepare` or
`onWeaponSkillStart`, `super()` returns 0, matching how the dispatcher treats a
missing hook. For an ability, spell, weapon skill or mob skill leaf that does not
define `onBattleCommand` or `onMobBattleCommand`, `super()` runs the shared
action runner. `super()` for any other missing function returns nil.

Override paths may omit the leading `scripts/` and trailing `.lua`. A target
that loads lazily receives the override when it enters the script cache.
The name passed to `bahamut.module.new` identifies the module and need not
match its folder name.
Overrides do not replace `bahamut.npc`, `bahamut.quest`, or `bahamut.director`
registry entries.

Paths are normalized to forward slashes, reject absolute and `.` or `..`
segments, and use a lowercase key for script cache lookup. Actor template lookup
retains the path's original case. A replacement function can be used only once because `setfenv`
binds its `super` environment in place.

## Module GM commands

A module adds a GM command as `modules/<name>/commands/gm/<command>.lua`,
written like the core files in `scripts/commands/gm/`. The map service loads
the core commands first, then each listed module's folder in manifest order.
The command name is the file name without its extension, lowercased. A name
that two files share, including a module file named like a core command, fails
the load, so a module can never shadow a core command. A module's commands
load only while the module is listed.

## Player hooks

Two optional hooks run on `globals/player`: `onZoneInComplete(player)` and
`onClassLevelChanged(player)`. A module overrides them like any other hook, and
core carries an empty stub for each, so `super` always resolves. The
[Lua runtime](../docs/scripting/lua-runtime.md#player-hooks) page describes when
each runs.

## Content descriptor

An optional `modules/<name>/module.yaml` declares the identities a module
adds. `tools/codegen/build_module_content.py` validates the descriptors of
listed modules during the build and generates the tables that
[`module_content.h`](../src/common/data/module_content.h) exposes to every
service. With no module listed the tables are empty.

```yaml
schema_version: 1
classes:
  - id: 44
    name: Example Class
    symbol: EXM
    growth_class: 3
    equipment_class: 3
    preview_class: 3
    max_level: 50
    hp_base: 300
    hp_per_level: 30
    mp_base: 150
    mp_per_level: 20
actions:
  - id: 26000
    class_id: 44
    level: 1
    family: ability
    script: modules/example/actions/example_action
```

`schema_version: 1` is required and every section is optional. The
[`example` descriptor](example/module.yaml) shows each field.

| Section | Fields |
|---|---|
| `classes` | `id`, `name`, `symbol`, `growth_class`, `equipment_class`, `preview_class`, `max_level`, `hp_base`, `hp_per_level`, `mp_base`, `mp_per_level`; optional `equipment_job`, `attribute_growth_multipliers`, `job_stone` |
| `classes[].job_stone` | `item_id`, `icon_id`, `name`, `minimum_level`, `unlock_quest_id`; optional `job_id`, which defaults to the class id |
| `actions` | `id`, `class_id`, `level`, `family` (`ability`, `spell` or `weaponskill`), `script`; optional `job_id` |
| `traits` | `id`, `class_id`, `level` |
| `rating_traits` | `class_id`, `level`; optional `attack`, `accuracy`, `critical_power` |

The generator rejects a descriptor, and fails the build, when:

- the module's folder name uses anything but letters, digits, `_` and `-`;
- a key is unknown at any level;
- a class or job id is outside 1 to 52 or is a retail class or job, or
  `max_level` is outside 1 to 50;
- `growth_class`, `equipment_class` or `preview_class` is not a retail class,
  or `equipment_job` is not a retail job of the equipment class;
- an attribute growth multiplier is outside the range above 0 up to 2;
- an action or trait id is outside 26000 to 30095, or any id repeats across
  the listed modules;
- a job stone `item_id` is outside 2000000 to 2999999 or is a retail stone;
- a level is outside 1 to its class's `max_level`, or a row names a class or
  job that no listed module declares;
- an action `script` is not `modules/<its own module>/<path>` without an
  extension, or a path segment uses anything but letters, digits, `_` and
  `-`.

Each error names the descriptor file and the field. The descriptor range for
actions and traits also holds retail ids, and the generator does not yet
compare against them; choose ids no retail action or trait uses.

Core does not consume these tables yet. Every row is validated and generated
for the core change that first reads it, and module action scripts are not
dispatched until then.

## Module tests

A listed module's `modules/<name>/tests/CMakeLists.txt` is added to the test
build, so the module owns its test targets and registers them with
`add_test`. The [`example` tests](example/tests/CMakeLists.txt) show the
shape. Hosted CI compiles one build with `example` listed; a module's
behavior stays its author's to test.

## C++ hooks

A C++ module subclasses
[`CppModule`](../src/map/cpp_module.h) and registers with
`BAHAMUT_REGISTER_CPP_MODULE`.

| Hook | Use |
|---|---|
| `OnInit` | Observe map runtime startup |
| `OnMapTick` | Observe map ticks |
| `OnIncomingSubPacket` | Observe client packets |
| `OnOutgoingSubPacket` | Observe server packets |

Packet hooks only observe traffic. C++ modules compile against internal headers
without an ABI stability guarantee. The
[`example` module](example/cpp/example_module.cpp) shows registration and hook
shape.

General Lua loading rules live in the
[Lua runtime guide](../docs/scripting/lua-runtime.md). The
[authoring guide](../docs/scripting/authoring-guide.md#content-module-override)
shows how to start a module.
