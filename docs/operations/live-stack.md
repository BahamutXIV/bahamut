# Live stack runbook

Start the server for a Final Fantasy XIV 1.23b client from the repository root.

After the database has been set up, the supported build-and-start command is:

```powershell
python tools\build.py --launch
```

It builds all four Release services, checks the existing database, and starts
the stack. It does not create, reset, or reseed the database.

## Manual build

Build the service binaries in Release:

```powershell
cmake --build build --config Release --target bahamut_auth bahamut_lobby bahamut_world bahamut_map
```

## Database

Start MariaDB, then check the schema:

```powershell
python tools\dbtool.py check
```

Reset and reseed local server data when a clean database is required:

```powershell
python tools\dbtool.py reset
```

This deletes local server data.

## Start services

```powershell
.\build\bin\Release\bahamut_auth.exe
.\build\bin\Release\bahamut_lobby.exe
.\build\bin\Release\bahamut_world.exe
.\build\bin\Release\bahamut_map.exe
```

Auth, lobby, world, and map need no extra flags.

The database tool can launch an already-built stack:

```powershell
python tools\dbtool.py launch
```

Launch checks every selected binary under `build/bin/<config>` (or `build/bin`
for a single-config build), the configured listening ports, and existing service
executable paths before starting anything. An occupied service or required port
stops the invocation. The reported PID/path identifies an existing service.
An occupied port alone does not establish process ownership.

Use `--config Debug` to select Debug and `--no-map` to start auth, lobby and world
only. Listener settings resolve from `settings/default/network.lua`, local
`settings/network.lua`, then the corresponding `BAHAMUT_NETWORK_*` overrides.
`BAHAMUT_BIND_HOST` overrides auth/lobby/world client bind addresses. Launch
reads only literal listener settings; an unsupported expression stops
preflight. POSIX inspection requires `ps` and `ss`.

Launch waits up to 30 seconds for each service's startup markers and health
checks, refuses a binary whose build identity does not match its log, and
stops only the children it started if startup fails. Rebuild the selected
configuration when the identity check fails. Successful children remain
running and their PIDs and log paths are printed. Readiness covers local
startup, health and transport; a client session proves login and world-to-map
traffic.

Use `python tools\dbtool.py launch --help` for diagnostic flags. Launch uses the
existing database and player data. It does not provision a login fixture.

## Confirm listeners

```powershell
netstat -an | findstr "8080 54996 54994 54992 54990"
```

| Port | Owner |
|---|---|
| `8080` | Auth HTTP |
| `54996` | Optional world HTTP status API |
| `54994` | Lobby client |
| `54992` | World client |
| `54990` | World map router |

Map connects to the world router and has no listening socket. Confirm map
startup from its readiness log entry.

The world HTTP listener is disabled by default. Set `network.ENABLE_HTTP` to
`true` to expose its status API with counts only on `network.HTTP_HOST` and
`network.HTTP_PORT`. The default port is `54996`. It serves `/healthz`, `/api`,
`/api/sessions`, `/api/ips`, `/api/zones`, and `/api/zones/<zone-id>`.
The session, address, and zone counts may lag live state by up to one second.

World admission always requires credentials issued by lobby, which prevents
clients from claiming another character's identity.

## Connect a client

Follow [client/setup.md](../client/setup.md) to connect the companion launcher
and client. Register or log in, select the local server, and launch the client.

## LAN clients

Set `LOBBY_BIND_HOST` and `WORLD_BIND_HOST` in the ignored
`settings/network.lua` file. Bind to the server's LAN address or `0.0.0.0`.
Allow the configured lobby and world ports through the host firewall.

Show the server's LAN address with:

```powershell
python tools\dbtool.py show-lan-ip
```

Point the launcher server profile at that address.

The auth service is a plain HTTP listener and does not reject remote plaintext
requests itself. The launcher refuses to send passwords over plain HTTP to a
non-loopback host, so a LAN profile needs HTTPS, for example through a
TLS-terminating proxy in front of auth. Do not expose the auth listener without
transport protection.

## Logs

Services append to:

```text
logs/auth-server.log
logs/lobby-server.log
logs/world-server.log
logs/map-server.log
```

Tail a log with:

```powershell
Get-Content logs\map-server.log -Wait -Tail 20
```

Each process writes a startup banner that separates runs.

## Crash reports

Windows crashes write a text report and minidump under `logs/crash/`. Keep the
matching PDB files beside the binaries when opening a dump in Visual Studio or
WinDbg.

The report includes the exception, fault address, process facts, and symbolized
stack when available. Early startup failures may produce a crash report before
the service log exists.

Crash artifacts are not removed automatically. Delete local artifacts when
they are no longer needed.

## Troubleshooting

| Symptom | Action |
|---|---|
| Client remains at character-list loading | Restart the lobby service |
| Old account or session data interferes | Run `python tools\dbtool.py reset` and create a fresh local account |

See [setup.md](setup.md) for build and database setup. To run the full startup
checker, see [startup checks](../testing.md#startup-checks).
