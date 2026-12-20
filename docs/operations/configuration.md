# Server configuration

Tracked defaults live under `settings/default/`. Put values specific to a machine
in ignored Lua files directly under `settings/`.

## Precedence

The settings loader reads tracked defaults first and local Lua files second.
Environment variables apply last.

An existing `bahamut.settings.<domain>.<KEY>` value can be overridden with
`BAHAMUT_<DOMAIN>_<KEY>`. Logging aliases also remain accepted. When both
forms name the same logging setting, the alias wins.

The merged Lua value determines how an environment override is read:

- Strings retain every byte, including leading zeros and surrounding whitespace.
- Numbers allow surrounding whitespace and require a complete finite numeric
  value. A leading minus is accepted, but a leading plus is not. Invalid input
  stops settings loading and names the key without printing its value.
- Booleans ignore surrounding whitespace. Empty text, `false`, and numeric zero
  are false. Other text and nonzero numbers are true. Text is case-sensitive.

The two player speed keys defer invalid environment values to their range
validator, which reports the key and uses its own default.

Service-specific range checks still apply. An unset variable leaves the Lua
value in place. If your shell removes empty environment variables, use `''` in
a local Lua file to set an empty string.

Service arguments control process behavior rather than replacing the settings
tree. The shared `--log` argument changes the log destination. Each service
source file defines any additional arguments it accepts.

## Files

Start with [`main.lua`](../../settings/default/main.lua) for the server name,
login announcement and gameplay rules: player movement, travel, the inn, combat
tuning, Guildleves, All Saints' Wake and gear wear. Use
[`network.lua`](../../settings/default/network.lua) for service endpoints and
database access. Login policy lives in
[`auth.lua`](../../settings/default/auth.lua). Logging behavior lives in
[`logging.lua`](../../settings/default/logging.lua). Arrival weather and GM
command auditing live in [`map.lua`](../../settings/default/map.lua). World
session timing lives in [`world.lua`](../../settings/default/world.lua). Lobby
character creation lives in [`lobby.lua`](../../settings/default/lobby.lua).
Two defaults are enabled for local testing. See
[Local-testing defaults](#local-testing-defaults).

Start from the tracked file for the relevant domain and copy only the values
that need a local override. Do not commit credentials or local addresses.
Build and database setup are covered by [setup.md](setup.md).

`lobby.SHARED_LINKSHELL_ENABLED` defaults to true and enrolls successful new
characters in the shared server linkshell. Set it to false to leave new
characters unenrolled. `SHARED_LINKSHELL_KEY` is the stable enrollment policy
identity, defaulting to `bahamut-community`. `SHARED_LINKSHELL_NAME` is the
display name, defaulting to `Bahamut`. The lobby writes the membership in the
character creation transaction. When the linkshell already holds 128 members
the character is created unenrolled and one warning is logged. Chat delivery
is described in [linkshells](../gameplay/linkshells.md#chat-delivery).

For LAN clients, set the relevant `*_BIND_HOST` values in `settings/network.lua`
to a LAN address or `0.0.0.0`. The HTTP status listener uses `HTTP_HOST`.

## Local-testing defaults

`lobby.NEW_CHARACTER_GM_LEVEL_5` and `main.UNENDING_JOURNEY_UNLOCKED` default
to true so a local server is easy to test. The first grants GM level 5 to newly
created characters only. The second unlocks every Unending Journey replay in the
inn. False unlocks only the replays of completed quests. Turn both off on any
server that others can reach.

In a local file, such as `settings/lobby.lua` and `settings/main.lua`:

```lua
bahamut.settings.lobby.NEW_CHARACTER_GM_LEVEL_5 = false
bahamut.settings.main.UNENDING_JOURNEY_UNLOCKED = false
```

Through the environment:

```text
BAHAMUT_LOBBY_NEW_CHARACTER_GM_LEVEL_5=false
BAHAMUT_MAIN_UNENDING_JOURNEY_UNLOCKED=false
```

Docker Compose forwards both names. See the
[deployment guide](deployment.md#local-testing-defaults).

## IPC

Set `network.ZMQ_IP` to World's IPv4 address, or to a host name that resolves
to one, and `network.ZMQ_PORT` to its inter-service port. Map's routing
identity remains its logical zone endpoint. Both services require the
[v1 envelope](../server/ipc-and-listeners.md).

`network.IPC_PEER_TIMEOUT_MS` (default 10000, minimum 6000) is the silence
after which either service closes the association with `PeerUnavailable`.
Liveness is judged after each received batch is drained, so a stalled pump
that finds queued traffic does not close a live peer. A closure log line
reports how long ago the last message arrived.

IPC frame and queue capacities are fixed in code, not settings. See
[queue limits](../server/ipc-and-listeners.md#queue-limits-and-faults).

## Player movement

`main.BASE_SPEED` defaults to 50 and `main.MOUNT_SPEED` independently defaults
to 90. Set them in `settings/main.lua` or through `BAHAMUT_MAIN_BASE_SPEED` and
`BAHAMUT_MAIN_MOUNT_SPEED`. Each accepts a finite number from 0 through 255,
including zero. Invalid input reports the affected key and uses its own
default. An absent key uses its default quietly.

The common settings and GM scale is divided by 10 once: 50 sends native run
5.0 and 90 sends 9.0. Normal walk is 0.4 of run, stop is zero, and active equals
run. Supported player modifiers retain their existing owner. Effective run
and active are capped at native 25.5. NPC movement retains its authored bands.

`!speed 50` overrides the player with uniform non-stop bands of 5.0.
`!speed reset` returns to the default foot or mount speed.
The override follows its existing session lifetime. Loading settings does not
clear a live override or add cross-session persistence.

## Party loot

`main.PARTY_LOOT_RESPONSE_SECONDS` sets the response window for newly admitted
shared drops. Its default is 300 seconds, a Bahamut policy value rather than retail evidence. It accepts a positive
uint32 integer and can be overridden with
`BAHAMUT_MAIN_PARTY_LOOT_RESPONSE_SECONDS`. Existing drops retain their deadline.
The [mob loot contract](../gameplay/mob-population.md) describes settlement.

## Weather rotation

Scheduled weather comes from `data/regions/*/weather_rotation.yaml`, not from a
setting. `map.ARRIVAL_WEATHER_DALAMUD` is a boolean for the arrival weather 8030.
The schedule, its layering with events and the GM `weather` preview are
in [data README](../../data/README.md#weather-schedule).

## All Saints' Wake

`main.ALL_SAINTS_WAKE` accepts the exact strings `auto`, `on`, and `off`.
The default `auto` activates from October 18 through November 15 inclusive,
using the server's local date. `on` forces activation and `off` disables it.
Active nighttime encounters use Eorzea time from 19:00 inclusive to 05:00
exclusive. A valid settings reload applies on the next world tick or arrival.
Invalid values name the key and reject the reload, preserving the last
validated map settings.

All Saints' Wake uses stock Halloween weather 8027. The event keeps this
weather fixed when the map loads, and it has no weather ID override setting.
The GM weather command also accepts `ALL_SAINTS_WAKE` (8027) and `STARLIGHT`
(8033). Weather 8033 depends on client resources from the launcher's official overlay.
Stock Dalamud thunder remains weather 8032. [Seasonal weather
resources](../client/seasonal-weather.md) describes the bindings and client
fallback.

Lua scripts can inspect `bahamut.events.all_saints_wake.state`. Native
reconciliation publishes `active`, `night`, `generation`, and `phase` (`off`,
`day`, or `night`). The generation changes only when activation or nighttime
state changes. Script reload preserves this projection. Player scripts can
also call `player:getAllSaintsWakeState()` for the native `active`, `night`,
and `generation` values.

## Guildleves

`main.LOCAL_GUILDLEVE_APPRAISAL_MULT` scales the appraisal from each successful
local craft and defaults to 1. A change applies to later crafts only. Saved
appraisal is never rescaled.

`main.GUILDLEVE_RESET_UTC_OFFSET_MINUTES` shifts the 12-hour renewal boundary
from UTC. It defaults to 0, which matches the client countdown to the next
12-hour server-time boundary. It accepts a whole number of minutes from -720
through 840 and is read once at map startup.

`main.WEEKLY_RESET_UTC_OFFSET_MINUTES` sets the offset of the weekly boundary,
Tuesday 02:00. Every weekly reset uses it. It defaults to -360, which is 08:00
UTC and matches Central standard time the whole year. It accepts the same range
and is read once at map startup. The boundary is CALIBRATION.

## SQL environment and logging aliases

Services and `dbtool.py` read the same five SQL connection variables. Each
overrides its matching value from defaults and local settings. The default
`root` login and password are for local development only. Set your own on any
server that others can reach.

| Environment variable | Setting |
|---|---|
| `BAHAMUT_NETWORK_SQL_HOST` | `SQL_HOST` |
| `BAHAMUT_NETWORK_SQL_PORT` | `SQL_PORT` |
| `BAHAMUT_NETWORK_SQL_LOGIN` | `SQL_LOGIN` |
| `BAHAMUT_NETWORK_SQL_PASSWORD` | `SQL_PASSWORD` |
| `BAHAMUT_NETWORK_SQL_DATABASE` | `SQL_DATABASE` |

The native services also read `BAHAMUT_NETWORK_SQL_QUERY_RETRY_COUNT` for
`network.SQL_QUERY_RETRY_COUNT`. Database-root credentials and Compose's host
port are deployment settings. See [Docker](../../docker/README.md).

Every key in `settings/default/logging.lua` also accepts `BAHAMUT_<KEY>`, such
as `BAHAMUT_PATTERN`, `BAHAMUT_LOG_INFO`, and `BAHAMUT_DEBUG_SQL`. See
[logging](../logging.md) for formats, severity gates, and debug categories.

## Server name and login announcement

Set `SERVER_NAME` and `SERVER_MESSAGE` in `settings/main.lua`:

```lua
bahamut.settings.main.SERVER_NAME    = 'My World'
bahamut.settings.main.SERVER_MESSAGE =
    'Hello, adventurer of {SERVER_NAME}!\n' ..
    'Visit our community site for announcements.'
```

Use at most 14 ASCII characters for the name so it fits the character-list
packet. The lobby uses this name for the database world identified by
`network.WORLD_SERVER_ID` in world lists, character lists, selection, and
creation. Other worlds retain their database names. Configure the same name
and world ID on the lobby and the corresponding world service. This setting
does not change database rows, world IDs, addresses, or ports.

`SERVER_MESSAGE` controls the entire login announcement, including its greeting.
Each `{SERVER_NAME}` token is replaced with the configured name. You can change
all wording, omit the token, or set the message to `''` to send no announcement.
Use `\n` between lines. Both LF and CRLF line endings are accepted. Empty lines
are skipped, and each line is limited to 512 bytes by the packet builder.

Environment overrides are `BAHAMUT_MAIN_SERVER_NAME` and
`BAHAMUT_MAIN_SERVER_MESSAGE`. The latter contains actual newline characters.
Lua strings and double-quoted Compose `.env` values decode `\n` for you.
Restart the affected services after changing their configuration.
