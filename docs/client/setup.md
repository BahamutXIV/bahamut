# Client setup

Bahamut accepts the global Final Fantasy XIV client version
`2012.09.19.0001`. The repository does not provide client files. See
[scope.md](../scope.md) for the asset boundary.

The companion [Bahamut Launcher](https://github.com/BahamutXIV/bahamut-launcher)
installs or selects the client, stores server profiles, and starts the game. Use
a separate copy of an installation you are entitled to use. Follow the
launcher's
[getting started guide](https://github.com/BahamutXIV/bahamut-launcher/blob/main/docs/getting-started.md)
for installation and its
[server profile settings](https://github.com/BahamutXIV/bahamut-launcher/blob/main/docs/configuration.md#server-profiles)
for adding a server.

## What the server provides

| Port | Service | Launcher profile field |
|---|---|---|
| `8080` | Auth HTTP | `auth_port` |
| `54994` | Lobby | `lobby_port` |
| `54992` | World | none. The lobby sends the address from the `servers` table. |

A fresh launcher install includes a `Bahamut Local` profile for `127.0.0.1`
with these ports and plain HTTP. It matches the tracked server defaults. Start
the services first. See [getting started](../getting-started.md) or the
[live stack runbook](../operations/live-stack.md).

The `servers` table row seeded from `sql/servers.sql` advertises `127.0.0.1`
and port `54992` as the world address. A client on another machine needs a
different address there, at most 32 characters long. See [Deployment](../operations/deployment.md#database-policy)
for the override file.

## Other machines

Bind the services to a LAN address, open the lobby and world ports in the
firewall, and point the launcher profile at the server. The steps are in
[LAN clients](../operations/live-stack.md#lan-clients). Plain HTTP
authentication works only to a loopback host, so a profile for a remote server
uses HTTPS.
