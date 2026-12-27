# Deployment

Run the registry images on a host with `docker-compose.yml` and the
`docker-compose.deploy.yml` overlay. The overlay pins the image names, binds
`logs/` into the services, and removes the host port for MariaDB. Local
development uses plain Compose and is described in [Docker](../../docker/README.md).
The maintainers' automated pipeline that builds and ships these images is in
[Deploy workflow](../ci.md#deploy-workflow).

## Deploy directory

`tools/deploy.sh` treats its own directory as the deploy directory. That
directory holds
`docker-compose.yml`, `docker-compose.deploy.yml`, `.env`, and optionally
`local-overrides.sql`. The script creates `db-backups/` and `logs/` beside them.
Run Compose there with both files:

```text
docker compose -f docker-compose.yml -f docker-compose.deploy.yml <command>
```

## Deploy host requirements

The deploy host needs Docker with the compose v2 plugin. The deploy user
needs membership in the `docker` group. The deploy directory holds a `.env`
file with separate database passwords:

```text
BAHAMUT_NETWORK_SQL_PASSWORD=<bahamutadmin password>
BAHAMUT_DB_ROOT_PASSWORD=<MariaDB root password>
```

Bahamut services and database tooling use `bahamutadmin`, which has access to
`bahamutdb`. Only the MariaDB container receives the root password. The
deployment overlay does not publish MariaDB to the host. Use the tools
container for routine database operations.

For an existing volume, set `BAHAMUT_DB_ROOT_PASSWORD` to its MariaDB root
password and `BAHAMUT_NETWORK_SQL_PASSWORD` to the application account password.
Create or update the application account from an interactive MariaDB root
session:

```text
docker compose exec mariadb mariadb -u root -p
```

Then run the following SQL, replacing the password value with the new
`BAHAMUT_NETWORK_SQL_PASSWORD`:

```sql
CREATE USER IF NOT EXISTS 'bahamutadmin'@'%' IDENTIFIED BY '<password>';
ALTER USER 'bahamutadmin'@'%' IDENTIFIED BY '<password>';
GRANT ALL PRIVILEGES ON bahamutdb.* TO 'bahamutadmin'@'%';
```

This upgrade changes service credentials without recreating or reseeding the
database. Keep the network-capable root account until deployment
succeeds so the root-configured service containers remain a usable failure
fallback. After the replacement services pass their startup checks,
`deploy.sh` removes `root@%`. Fresh databases create root for `localhost` only.

Set `COMPOSE_PROJECT_NAME` in that `.env` file to match an existing stack's
compose project. This reuses the `bahamut-db-data` volume instead of
creating a new one. Find the existing project name with `docker volume ls`.
Compose names the volume `<project>_bahamut-db-data`.

## Upgrading

Place `tools/deploy.sh` in the deploy directory and run it there with the image
tag to deploy:

```text
IMAGE_TAG=<registry tag> ./deploy.sh
```

Set `GHCR_USER` and pass a registry token on standard input when the host is not
already logged in to the registry. The script follows the steps in
[What a deploy does](#what-a-deploy-does): pull, stop, back up, refresh, start.
The backup lands in `db-backups/` before the refresh touches the database.

## What a deploy does

`tools/deploy.sh` pulls the tagged images, stops the `auth`, `lobby`, `world`
and `map` services (MariaDB keeps running), archives their logs (see
[Service logs](#service-logs)), gates on `dbtool setup --if-empty`, backs up
to `db-backups/`, refreshes, applies `local-overrides.sql` when present,
starts the stack, health-checks ports 8080, 54994 and 54992, drops
`root@'%'`, and prunes old images. The setup gate seeds an empty database from
`sql/` and stops the deploy on tables without the `accounts` and `servers`
anchors, an interrupted seed. The health check also requires each service to
be running with zero restarts.

A deploy that fails after stopping the services starts the previous service
containers again before it exits.

The previous containers cannot always run on the refreshed database. The map
server refuses to start on an `actions` row that its build does not know, and
`restart: unless-stopped` then restarts it in a loop. This happens when a
release adds an action and the deploy fails after `dbtool refresh` wrote the
row. Recover by deploying the new tag again, or run `deploy.sh` with the old
tag, which reseeds `actions` without the row.

See [database/maintenance.md](../database/maintenance.md) for restoring a
dump.

## Service logs

The deployment overlay bind mounts `logs/` in the deploy directory at
`/app/logs` in the `auth`, `lobby`, `world`, and `map` containers. Each
service appends to `logs/<service>-server.log` there. The files survive
container restarts and recreation.

Each deploy archives the outgoing run while the services are stopped. The
archive directory is `logs/archive/<UTC time>_<image tag>/`. The tag is the
image the stopped containers ran. For each service it holds
`<service>-server.log` and `<service>-stdout.log` when they are not empty.
The stdout file is the container output since the previous archive, including
entrypoint and runtime messages that bypass the service logger. A log copied
out of a stopped container is named `<service>-server-container.log` when a
host file of the same service was also archived. Archived files are gzipped.

Archiving is best-effort. A failure prints a warning and the deploy continues.
After a failed stdout capture, the next archive covers that output too.
The live files do not rotate between deploys. Archives are never pruned.
`docker compose logs` covers only the current containers.

## Database policy

`dbtool refresh` runs pending migrations, reseeds content tables from
`sql/`, keeps protected player tables additively, and runs the migrations
once more. Accounts, characters, and the `chara_*` progression tables
survive a deploy. A rename or column migration lands on the existing rows
before the seed tree touches the database. `tools/dbtool.py` owns
`PROTECTED_SEED_TABLES`, the authority for what refresh keeps.

All Map services sharing a schema must participate in
[Map writer ownership](../database/schema.md#map-writer-ownership). Drain or stop
any Map process that does not use this protocol before relying on its exclusion
guarantee. The database lock cannot fence a process that bypasses it. A Map
that cannot start because a crashed Map left a half-open connection holding the
lock names that connection. End it from the database after confirming it is
stale. Keep the World restart admission precautions in
[session flow](../server/session-flow.md#disconnects).

World and Map must use matching session-status layouts. Deploy them together
and drain queued lifecycle traffic as described in
[IPC and listeners](../server/ipc-and-listeners.md#session-status). A Pending
airship claim or refund after a World restart waits for every configured Map in
the [admission barrier](../server/session-flow.md#admission-barrier). An
unavailable member holds only that claim until its admission wait expires;
other logins do not wait. Before removing a Map from the routing configuration,
drain or stop that process so it cannot retain writers outside the configured
membership.

Rows specific to a deployment do not survive a deploy when stored in content
tables. The `servers` table address is the known case. Put such rows in
`local-overrides.sql` in the deploy directory. `deploy.sh` reapplies that
file after every refresh.

## Server name and announcement

Set `BAHAMUT_MAIN_SERVER_NAME` and `BAHAMUT_MAIN_SERVER_MESSAGE` in the deploy
host's `.env`, outside the managed block. Compose passes them to the services.
Unset values use the tracked defaults. Use a double-quoted message with `\n`
between lines. See [.env.example](../../.env.example) and
[server configuration](configuration.md#server-name-and-login-announcement)
for the name limit and login behavior.

`deploy.sh` manages only `BAHAMUT_IMAGE_TAG`. Deploys preserve the operator's
name and announcement.

## Local-testing defaults

On a deploy host, turn off the
[local-testing defaults](configuration.md#local-testing-defaults): set
`BAHAMUT_LOBBY_NEW_CHARACTER_GM_LEVEL_5=false` and
`BAHAMUT_MAIN_UNENDING_JOURNEY_UNLOCKED=false` in `.env`, outside the managed
block. Other settings keys reach the containers only when `x-service-env` in
`docker-compose.yml` lists them.

## Rollback

Run `deploy.sh` again with the previous tag in `IMAGE_TAG`. A rollback does
not roll back the database. Restore a prior dump with the procedure in
[database/maintenance.md](../database/maintenance.md).
