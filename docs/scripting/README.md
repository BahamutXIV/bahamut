# Scripting

The Lua runtime and the content tree that drives quests, Guildleves,
instances, and modules.

- [Lua runtime](lua-runtime.md): the `LuaHost` state used by the map runtime and its available libraries.
- [Client event functions](client-event-functions.md): selected contracts for functions implemented by the game client.
- [Quest scripting](quests.md): evidence and authoring order for quest work.
- [Quest framework](quest-framework.md): where quest scripts live and how each returns a `Quest` entity.
- [Guildleve scripting](guildleves.md): evidence, data, and behavior boundaries for Guildleve work.
- [Instance scripting](instances.md): evidence and ownership for instanced duty work.
- [Skirmish scripting](skirmishes.md): the Skirmish isles' entry, run, outcome and lockout.
- [Authoring guide](authoring-guide.md): recipes for adding an NPC, item, GM command, zone entry, mob, action, quest, module override, and test.
- [Lua API reference](lua-api.md): where the native Lua surface is defined, how to regenerate its specs, and editor setup.
- [Content modules](../../modules/README.md): optional Lua, SQL, or C++ content added under `modules/`.

Related pages:

- [Script tree](../../scripts/README.md)
- [Module tree](../../modules/README.md)
- [GM commands](../operations/gm-commands.md)
