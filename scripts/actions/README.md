# Action scripts

Action scripts implement abilities, spells, weaponskills, mob skills,
gathering actions, and auto-attacks. Typed native owners load their family from
[`actions.sql`](../../sql/actions.sql). Files start with a compact Command ID
header.

Mob skills finish through `onMobWeaponSkill`. Gathering enters through
`onGatheringAction`, which invokes the script's `onUseAbility` effect callback.
Player and mob spells share `actions/spells` with
actor-context validation in native code. Synthesis effects belong to the
existing `commands/client/CraftCommand.lua` session.

A leaf returns a local named for its family, annotated with the matching
type from `scripts/specs/types/action_callbacks.lua`: `abilityObject`
(`BahamutAbilityScript`, or `BahamutGatheringScript` for gathering leaves),
`spellObject`, `weaponskillObject` or `mobskillObject`. `auto_attack.lua`
keeps `commandObject`.

Define only the callbacks a script uses. The dispatcher skips a missing
Prepare, Start, Combo or Positional hook, so an empty `return 0` stub adds
nothing. The relevant hook is `onBattleCommand` for abilities, spells and
weaponskills, and `onMobBattleCommand` for mobskills. When it is absent, the
cached loader installs a default calling `bahamut.actions.run(<object>,
source, target, command)`, except on the player-family `default.lua`
fallbacks. The loader is `LuaHost::LoadScriptCached`. The dispatcher and module
overrides use it. A plain `loadfile`, `dofile` or `require` does not. Define
the hook only to do something else, such as gate the command or pass a context
table to the runner.

Declare per-action targeting, area, recast and cost metadata as top-level
`<object>.<field> = <literal>` lines. `python -m tools.codegen` generates
them into the typed catalog. The
[combat commands guide](../../docs/gameplay/combat-commands.md#lua-routing)
lists the fields.

Follow the [shared script rules](../README.md) for comments and identity headers.
