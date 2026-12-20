# C++ architecture

C++ architecture keeps service ownership, packet boundaries, persistence, and
module shape explicit. Packet fields and subsystem behavior belong in their
focused docs and source files.

## Core rules

- Keep `auth`, `lobby`, `world`, and `map` as separate services.
- Keep packet ownership explicit and local to one service.
- Keep gameplay state in the service that owns its lifetime.
- Keep shared code under `src/common` until a narrower library is justified.

Naming follows [conventions.md](../conventions.md). Verification follows
[testing.md](../testing.md).

## Where to start reading

1. This page for service ownership and packet boundaries.
2. [Session flow](session-flow.md) for the login path from launcher to map.
3. [IPC and listeners](ipc-and-listeners.md) for how world routes traffic to map.
4. The `main.cpp` and `*_engine.cpp` of one service under `src/auth/`,
   `src/lobby/`, `src/world/` or `src/map/` for its startup and scheduling.
5. `src/map/map_runtime.h` for the gameplay owner, then the
   `map_runtime_<topic>.cpp` file for the topic you are changing.
6. The [Lua runtime guide](../scripting/lua-runtime.md) and the
   [authoring guide](../scripting/authoring-guide.md) for content.

## Service topology

```text
launcher -> auth -> lobby session
client   -> lobby -> world -> map
```

| Service | Owns | Does not own |
|---|---|---|
| `auth` | Registration, login, and launcher sessions | Game protocol or gameplay state |
| `lobby` | Handshake, account session validation, character list, and character selection | Zone gameplay |
| `world` | Client routes, map routes, handoff, and world coordination | Full character or zone runtime |
| `map` | Character runtime, actors, zones, Lua, gameplay, and persistence boundaries | Account login |

The default listeners are auth HTTP on 8080, lobby on 54994, world clients on
54992, and the world map router on 54990. Map connects to the router and
listens on no port. The [live stack guide](../operations/live-stack.md#confirm-listeners)
lists them with the optional world HTTP status API.

The [auth guide](auth.md) defines the auth HTTP service. Lobby and world
accept game client connections. World can also expose an HTTP status listener
that is disabled by default.
World routes gameplay traffic to the map endpoint that
owns the zone.

World uses one reactor for client traffic. Its transport between services runs
through the message hub under `src/world/`. Map responses return through the
deferred response path so a slow backend does not block the client reactor.

Map is the gameplay authority. It loads assigned zones, creates map sessions,
owns live actors, runs content, and saves character state at explicit
boundaries.

## Shared code

`src/common` contains infrastructure used by more than one service. Typical
examples are bounded byte access, protocol envelopes, configuration, logging,
database helpers, Lua hosting, networking, and service lifecycle support.

Shared code must not become a second owner for gameplay behavior. A service
keeps its state and policy local even when it uses common infrastructure.

## Packet boundaries

Client and backend packets are different layers.

| Layer | Shape | Owners |
|---|---|---|
| Client | `BasePacket` envelope with subpackets | Lobby and world client paths |
| Backend | Raw backend `SubPacket` stream | World and map |

Do not wrap backend traffic in the client envelope. Route and session metadata
stay outside gameplay payload structures.

Packet readers validate bounds, sizes, counts, widths, and signedness before
using payload data. Decompression and decryption happen only after the
envelope is valid and only in the owning service path.

Use named packet structures for understood fields. Keep unknown fields opaque
and conservatively named. Parse and serialization paths should be symmetric
where the wire shape allows it.

The packet tree under `src/common/protocol/game/` owns packet structures.
[`data/opcodes.json`](../../data/opcodes.json) owns opcode inventory and
direction. Focused protocol pages explain stable wire contracts.

## Runtime ownership

Lobby, world, and map each have a distinct session concept. Shared identifiers
may live in common value types, but service session objects do not cross
ownership boundaries.

World owns `ZoneServer`, which is the route to a map endpoint selected from
zone configuration. Map owns the corresponding zone runtime.

The map engine schedules `MapRuntime::TickCombat` every 333 ms on the main
thread for player commands, casts, swings, mob combat AI, enmity and claims.
Its separate 10 ms runtime poll gates world maintenance to 1000 ms, including
`TickMobMaintenance` for respawns, corpse cleanup, mob recovery and status
effects. Player status ticks stay on that maintenance path. DoT and HoT
pulses retain their three-second clocks and phases. Natural recovery and TP
decay keep independent three-second gates, while position persistence keeps
its five-second interval.

The world engine owns peer state, listener callbacks, and their locking.
`world_peer` operates on that state for disconnects, idle sweeps, and
link-dead transitions. `WorldClientSessionRegistry` owns admitted sessions.

MapRuntime owns pending packet queues, broadcast audience selection, and
content ownership. Session and event-target validation remain private
MapRuntime methods.

A file named `map_runtime_<topic>.cpp` holds the MapRuntime methods for that
topic, such as `map_runtime_quest.cpp` or `map_runtime_battle.cpp`. A new
topic gets a new file. Helpers these files share are declared in
`map_runtime_internal.h`. Client request handlers on the session container
live in `session/session_handlers_*.cpp`. The wait value types a parked Lua
event holds live in `session/event_state.h`, with their storage in the
session. Packet ordering and serialization live in
`client_send_assembly.cpp`, and character load and save live in
`actor/character_persistence.cpp`.

Map also owns actor lifetime and lookup. Start with explicit identifiers,
registries, and narrow interfaces. Add inheritance only when shared runtime
behavior requires it.

## Persistence

Lobby persists character selection and creation state for the account. World
reads routing and world coordination data. Its writes are limited to the
character's session ownership in `chara_sessions`, consumption of its
admission credentials, and linkshell state: the `linkshells` and
`chara_linkshells` tables and each member's active linkshell on `chara`. Map
loads and saves complete live character and zone state.

Each service keeps SQL access within that boundary. Loading one service must
not silently transfer ownership of another service's state.

Mutations across multiple tables use an explicit transaction owner. This includes
character creation, inventory changes, equipment changes, zone destination
writes, and other changes that must commit together.

Map inventory persistence is split by owner. `inventory/item_persistence` owns
the transaction runner, outcome classification, the character-row lock,
statement application, equipment saves, and item writes shared by more than
one owner. Every other owner under `inventory/`, `mob/loot`, `crafting/`, and
`transports/` keeps the item changes of its own domain, such as materia,
bazaar, repair, loot, synthesis reload, or airship bookings, and reuses that
runner for the commit. A new durable item change goes with its domain owner and
does not add a second transaction path.

Database helpers return records before runtime objects are created. Runtime
construction validates those records, and live registries own the resulting
objects.

A domain owner issues its own prepared statements against the shared database
layer. A class for each table that only forwards a query adds a hop without adding a
boundary, so queries live with the code that needs the rows.

## Lua boundary

The Lua host belongs to map. LuaJIT and sol2 stay behind Bahamut interfaces
under `src/common/lua` and `src/map/lua`.

The [Lua runtime guide](../scripting/lua-runtime.md) defines startup order, lazy
loading, caching, dispatch, and the load-order contract. Gameplay pages define
the script callbacks used by their systems.

Lua receives only the objects and identifiers needed for the active call.
Bindings are added when content needs them. Do not expose broad runtime state
for convenience.

SQL content rows become validated records before they select actor, zone,
director, quest, or command scripts. Display names and class paths follow the
rules in [conventions.md](../conventions.md).

## Failures

Startup stops when required configuration, database access, or required rows
are invalid. Missing optional content is handled by the subsystem that owns the
lookup.

Packet failures record the service, connection, opcode, and reason. Unknown
opcodes are reported by their owning path.

Expected packet, SQL, and validation failures use explicit results or status
returns. Exceptions are reserved for failures that cannot be handled as normal
input.

## Module shape

New code lives under the service that owns it. A subsystem earns its own folder
when it has a clear boundary and more than one implementation unit.

Tests mirror the source ownership under `src/test`. The source tree is the
canonical module inventory.
