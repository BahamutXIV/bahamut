# Docker

Docker Compose runs MariaDB and the Bahamut services from the repository root.
Client files are not included. [Getting started](../docs/getting-started.md#docker-compose)
covers the first run, including the first account.

## Start and stop

Docker Engine with BuildKit and Compose 2.17 or later is required. Compose
[additional contexts](https://docs.docker.com/reference/compose-file/build/#additional_contexts)
provide the Dockerfile's read-only Git metadata mounts.

```text
docker compose up --build
docker compose logs -f map
docker compose down
docker compose build --no-cache
```

Copy `.env.example` to `.env` when local database settings need an
override. Keep `.env` untracked. The example passwords are for local use only.
Set your own before exposing a stack.

Service definitions, ports, health checks, and launch arguments are canonical
in `docker-compose.yml`.

| Service | Host port | Role |
|---|---:|---|
| MariaDB | `127.0.0.1:3306` | Database (local Compose only) |
| Auth | `8080` | Account and launcher sessions |
| Lobby | `54994` | Character selection |
| World | `54992` | Client sessions and map routing |
| Map | none | Zone and gameplay runtime; connects to the World router |

| Setting | Use |
|---|---|
| `BAHAMUT_NETWORK_SQL_PASSWORD` | Password for the `bahamutadmin` database account |
| `BAHAMUT_DB_ROOT_PASSWORD` | MariaDB root password, used only by the database container |
| `BAHAMUT_DB_BIND` | Local loopback port used for MariaDB |

## Revision and candidate checks

Build from a clean tracked tree. Git supplies the version through metadata
mounts. `.git` is excluded from source and image layers. The existing version
banner includes the full commit in `git describe` output, with a tag prefix
when available. Detached HEAD is supported. Missing metadata or a dirty tracked
tree fails the Docker build.

An ordinary clone uses its `.git` directory automatically. For a worktree or
an external Git directory, resolve both paths from that checkout before either
Compose build command. In Bash:

```sh
export BAHAMUT_DOCKER_GIT_DIR="$(git rev-parse --path-format=absolute --git-dir)"
export BAHAMUT_DOCKER_GIT_COMMON_DIR="$(git rev-parse --path-format=absolute --git-common-dir)"
docker compose build
docker compose --profile test build test-server
```

In PowerShell, set the same environment variables from Git:

```powershell
$env:BAHAMUT_DOCKER_GIT_DIR = git rev-parse --path-format=absolute --git-dir
$env:BAHAMUT_DOCKER_GIT_COMMON_DIR = git rev-parse --path-format=absolute --git-common-dir
docker compose build
docker compose --profile test build test-server
```

The builder runs one compiler job per CPU, capped at one job per 2 GiB of
memory in the build container, because a cold build at the full CPU count is
killed for memory on a small Docker Desktop VM. Set the count explicitly with
`docker compose build --build-arg BAHAMUT_BUILD_JOBS=4`.

To accept local candidate tags without publishing, build all Compose targets
with Bake, then run the gate from the clean checkout:

```sh
docker buildx bake -f docker-compose.yml --load \
  --set auth.tags=bahamut-auth:latest --set lobby.tags=bahamut-lobby:latest \
  --set world.tags=bahamut-world:latest --set map.tags=bahamut-map:latest \
  --set tools.tags=bahamut-tools:latest --set test-server.tags=bahamut-test-server:latest
python3 -m tools.ci.docker_checks accept --output-dir out/docker-acceptance
```

The gate uses disposable Docker resources without host ports or deployment
volumes. It checks image layers, matching runtime assets and service binaries,
the full CTest native/real-sol2 and Python suites, and the actual four service
images with headless login and actor spawn. Its MariaDB account exists only
inside that disposable network. Logs retain the source commit, platform,
configuration and exact image identities. Use an empty output directory to
preserve earlier captures. A failed check returns nonzero.

## Database operations

Run database commands through the tools container:

```text
docker compose run --rm tools python3 tools/dbtool.py <command>
```

The services and tools connect as `bahamutadmin`, which has access to
`bahamutdb`. They do not receive the MariaDB root password. The deployment
overlay does not publish the database port. On a deployed host, include both
Compose files when running tools directly:

```text
docker compose -f docker-compose.yml -f docker-compose.deploy.yml run --rm tools python3 tools/dbtool.py <command>
```

An existing volume initialized for root-configured services needs the
one-time account procedure in [deployment](../docs/operations/deployment.md#deploy-host-requirements).
For disposable local data, `docker compose down -v` lets the next startup create
the account during fresh initialization.

Stop auth, lobby, world, and map before a reset or restore. Read
[database maintenance](../docs/database/maintenance.md) for backup,
restoration, migration, and destructive-operation rules. Create a local
`db-backups` directory before commands that mount it.

| Command | Use |
|---|---|
| `docker compose up -d mariadb` | Start only the database |
| `docker compose run --rm -v "$PWD/db-backups:/app/db-backups" tools python3 tools/dbtool.py backup` | Back up the database |
| `docker compose run --rm -v "$PWD/db-backups:/app/db-backups" tools python3 tools/dbtool.py restore db-backups/<file>.sql` | Restore a backup |
| `docker compose run --rm -v "$PWD/db-backups:/app/db-backups" tools python3 tools/dbtool.py restore db-backups/<file>.sql --raw` | Restore without a content refresh |
| `docker compose run --rm -v "$PWD/db-backups:/app/db-backups" tools python3 tools/dbtool.py reset --yes` | Back up, then drop and reseed the database |

## Client connections

The compatible client runs outside the containers. Configure the advertised
world address for the machine that hosts Docker, then follow
[client setup](../docs/client/setup.md).

The [scope guide](../docs/scope.md) defines the asset boundary. General
server configuration lives in
[operations/configuration.md](../docs/operations/configuration.md).
