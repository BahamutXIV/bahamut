# Lua API reference

The generated LuaLS declarations under `scripts/specs/` are the reference for
the native Lua surface. They list every function and field the C++ host
registers, with parameter and return types.

## Where the surface is defined

C++ registers each binding on the table a script reaches through `bahamut.*`
or a handle such as `player`. Most registrations sit in
`src/common/lua/lua_host.cpp`, `src/map/lua/lua_player_bindings.cpp` and
`src/map/lua/lua_host_runtime.cpp`.

[`data/lua_bindings.json`](../../data/lua_bindings.json) describes that
surface for editors. Its `classes` list names each LuaLS class, the runtime
table it stands for, its scope, and its output file. Its `bindings` list gives
one entry per member with `owner`, `name`, `kind` (`function` or `field`),
the C++ `source` file, and the signature.

`tools/codegen/build_lua_specs.py` renders that file into declarations:

| Path | Contents |
|---|---|
| `scripts/specs/generated/` | Production bindings, one file per class |
| `scripts/specs/test/generated/` | Test harness bindings |
| `scripts/specs/core/`, `scripts/specs/types/` | Hand-written records and the hook signatures a script returns, such as quest and player callbacks |
| `scripts/specs/test/` | Hand-written test framework declarations |

Generated files say so in their header and are never edited by hand. The
hand-written files have no runtime effect.

## Add or change a binding

1. Register the function or field in C++.
2. Add or edit its entry in `data/lua_bindings.json`. The `source` must be the
   file that registers it, and the generator fails when it finds no matching
   registration.
3. Regenerate and check:

```text
python -m tools.codegen.build_lua_specs
python -m tools.codegen.build_lua_specs --check
```

`python -m tools.codegen --check` runs the same check with every other
generator. `python -m tools.ci.sanity_checks` also runs a binding usage check.
It matches colon-call method names against every registered or Lua-defined
name, so it does not check the receiver type. By default it scans only a short
list of production-reachable paths, such as `scripts/quests/side/`, and skips
the rest of `scripts/`, including `scripts/actions/`. Run
`python -m tools.ci.sanity_checks.lua_binding_usage . --all` to diagnose every
script and `src/test`.

## Logging from scripts

`bahamut.log.debug`, `info`, `warn` and `error` each take one string and write
it to the service log of the running process, at the matching level. A
script uses them instead of `print`, which writes to standard output and
bypasses the log files, level gates and line format. Use `warn` for a
refused or skipped step the server recovers from and `error` for a failure
a script caught. See [logging](../logging.md#logging-from-lua).

## Editor completion

Open the repository root in an editor with the Lua Language Server. The spec
files begin with `---@meta`, so the server reads them as declarations and
offers completion and signature help for `bahamut.*` tables and handles in
`scripts/`. The runtime is LuaJIT, so set the server's runtime version to
LuaJIT. A local `.luarc.json` holds that setting and is ignored by Git.

```json
{
  "runtime": { "version": "LuaJIT" }
}
```

The specs describe bindings for editors only. Runtime behavior is defined by
the [Lua runtime guide](lua-runtime.md) and the pages it links.
