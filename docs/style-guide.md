# Style Guide

Repository style covers C++, CMake, Lua, SQL, and documentation. It does not
establish game behavior, packet semantics, schema names, content names, or
static data.

## General

- Prefer existing local patterns once they exist.
- Keep changes scoped to the subsystem being worked on.
- Use small, explicit modules before adding abstractions.
- Follow the [comment policy](ai_agents/comments-and-prose.md) for source
  comments.

### Documentation

The [documentation policy](ai_agents/README.md#documentation-policy) is
canonical for authored documentation. It applies to every documentation change.

## C++

### Language

- Use C++20.
- Prefer standard library types and algorithms when they make ownership or intent clearer.
- Use `const` where it improves correctness or documents intent.
- Avoid exceptions for normal control flow.
- Use exceptions only for paths that should never happen, data-loss risk, or third-party APIs that already throw.
- Prefer explicit types when `auto` would hide ownership, width, signedness, or iterator/value differences.
- Keep service code in `src/lobby`, `src/world`, and `src/map`.
- Keep shared code in `src/common` until a more specific shared library is justified.

Names, casing, and file placement are defined in
[conventions.md](conventions.md), including the module suffixes that mark what
a file holds.

### Formatting

- Use Allman braces.
- Use 4 spaces for indentation.
- Do not use tabs.
- Put one statement per line.
- Always brace single-statement bodies.
- Use `Type* ptr` pointer style.
- Keep includes sorted by the local convention where one exists.
- Prefer early returns when they make error handling flatter and clearer.

The repo `.clang-format` at the root encodes the mechanical parts of the rules
above. Run `clang-format -i <file>` on changed C++ files before committing when
convenient. The style guide remains the source of truth. The clang-format file
should follow it.

```cpp
if (isReady)
{
    RunService();
}
```

```cpp
Type* value = nullptr;
```

### Casts

- Use `static_cast` for safe, intentional value conversions.
- Use `dynamic_cast` for downcasts.
- Do not use `static_cast` for downcasts.
- Avoid C-style casts.

```cpp
if (auto* player = dynamic_cast<Player*>(actor))
{
    player->StartSession();
}
```

### Headers

- Use `#pragma once`.
- Include what the header directly needs.
- Forward declare only when it keeps dependencies clearer.
- Keep public headers small and stable.

### Tests

Keep tests narrow and fast. [Test authoring](ai_agents/test-authoring.md) owns
when a test is required and which fixture to use. The
[testing guide](testing.md) owns build, CTest, and execution commands.

## Lua

Naming and placement are defined in [conventions.md](conventions.md). Lua
also follows these language rules:

- Local variables by default. Reference preloaded modules and enum members
  through their published namespaces. Keep locals for derived values and state.
- Define no global shorthand aliases. A file-local alias of a module or an enum
  member is allowed when its name states a role at the use site and does not
  repeat the member name. Check reload lifetime before holding a module table
  in a local.
- Keep file descriptions inside the opening ruled header. Settings use uppercase
  file titles and ruled section headings.
- Leave at most one blank line after comments, including file headers.
- No semicolons.
- No parentheses around conditions unless required for precedence.
- Conditionals and functions that span multiple lines.
- Tables that span multiple lines use Allman style.
- Write text comments as `-- <text>` with one space after `--`.
- Use compact identity headers only for script families with a canonical
  mapping of one file to one ID. Apply the convention to the whole eligible family.
- Declare each top-level hook in the form its folder uses:
  `function obj.name(args)` everywhere except `actor_templates/`, `directors/`
  and `quests/`, which use `obj.name = function(args)`.
- Annotate the returned local of an entry script with the matching type from
  `scripts/specs/types/`, such as `---@type BahamutStatusScript`, when the type
  declares every member the script defines.

Lua formatting uses the pinned EmmyLuaCodeStyle CodeFormat 1.6.0 binary and the
root `.editorconfig`. Run `python -m tools.format_lua install` explicitly
before local formatter use. The `check` and `format` commands use all tracked,
authored Lua files. Generated outputs are outside their scope, while native Lua
fixtures remain in scope. The `format` command stabilizes output before writing
because CodeFormat 1.6.0 can adjust Allman table-call indentation on a later
pass. A lexical preflight rejects malformed strings and comments. It does not
validate the complete Lua grammar.

Lua modules namespace under `bahamut.*`, matching the C++ root namespace.
Framework classes are the exception: `Quest`, `Director`, `Guildleve`, `Actor`,
`Npc`, `Mob`, `Area`, `Status`, `Container`, `Content`, `Instance`, `Behest`,
`Caravan`, `Raid`, `GuildleveContent`, `Action`, `Event`, `Message`,
`Sequence`, `LambdaAction`, and `NoAction` are globals at the top level, not
`bahamut.*` tables. The event verbs `attentionMessage`, `kickEventContinue`,
`callClientFunction`, `dismissNowLoadingVeil`, `wait`, `waitForSignal`,
`waitForSignalOr`, and `sendSignal` are global functions from
`globals/events.lua`, and `bit` is the host's bit library. Content and system
tables still mount under `bahamut.*`, and stateless helpers live in
`bahamut.utils`.

Entry scripts that dispatch by path (`actions`, `actor_templates`, `commands`,
`effects`, `instances`, `directors`, `behests`, `caravans`, `skirmishes`,
`events`, guildleve content, quest scripts and zone actors) return their
table, registrars and tables read at startup (`enum`, `utils`, `data`, zone
`DefaultActions.lua` and the guildleve registrars) return nothing, and
`combat` and `globals` files return a table in some files and not in others.

Runtime ownership, safety for shared state, and subsystem content file contracts
live under `docs/scripting/`: [Lua runtime](scripting/lua-runtime.md),
[Guildleves](scripting/guildleves.md), [quests](scripting/quests.md), and
[instances](scripting/instances.md). State for each player never lives in shared
Lua globals.

## SQL

Names and placement are defined in [conventions.md](conventions.md).

- SQL keywords are uppercase. Column type names such as `int(10) unsigned`
  and `varchar(128)` stay lowercase.
- String values use single quotes.
- Numeric values are not quoted.
- Prefer explicit constraints over assumptions enforced only by the application.
- Do not create SQL subfolders.
- Comments follow the [comment policy](ai_agents/comments-and-prose.md).
- Do not reauthor existing table contents before an explicit data-import decision. Naming flips are not content flips.

## Tools

The [testing guide](testing.md) owns build, CTest, and gate commands.

- Name CMake targets and built executables in `lower_snake_case`, such as
  `bahamut_world` and `bahamut_map`.
- Keep repository names hyphenated, which distinguishes them from build
  targets. Directories inside the repository use `lower_snake_case`.
- Indent YAML and JSON with 2 spaces. The root `.editorconfig` sets it.
