#!/usr/bin/env bash
# Deploys the bahamut stack from registry images. Contract:
#
#   IMAGE_TAG=<registry tag> GHCR_USER=<user> \
#     ./deploy.sh <<<"$GHCR_TOKEN"
#
# Runs from any cwd but immediately cds to its own directory, which is the
# deploy directory: docker-compose.yml, docker-compose.deploy.yml, .env,
# and (optionally) local-overrides.sql / db-backups/ / logs/ all live alongside it.
# A GHCR token on stdin triggers a registry login; an interactive TTY (an
# operator already logged in) or empty stdin skips it.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR" || exit 1

ENV_BLOCK_BEGIN="# BEGIN bahamut-deploy managed"
ENV_BLOCK_END="# END bahamut-deploy managed"

# Atomically rewrites the BAHAMUT_IMAGE_TAG line
# between the managed markers in .env, preserving every line outside them.
# Appends the block if the markers are not present yet.
update_env_managed_block() {
  local env_file=$1 image_tag=$2
  local tmp_file
  tmp_file=$(mktemp "${env_file}.XXXXXX")

  BAHAMUT_DEPLOY_TAG="$image_tag" awk \
    -v begin_marker="$ENV_BLOCK_BEGIN" \
    -v end_marker="$ENV_BLOCK_END" '
    BEGIN { in_block = 0; wrote_block = 0 }
    $0 == begin_marker {
      in_block = 1
      print begin_marker
      print "BAHAMUT_IMAGE_TAG=" ENVIRON["BAHAMUT_DEPLOY_TAG"]
      print end_marker
      wrote_block = 1
      next
    }
    $0 == end_marker { in_block = 0; next }
    in_block { next }
    { print }
    END {
      if (!wrote_block) {
        print begin_marker
        print "BAHAMUT_IMAGE_TAG=" ENVIRON["BAHAMUT_DEPLOY_TAG"]
        print end_marker
      }
    }
  ' "$env_file" >"$tmp_file"

  mv "$tmp_file" "$env_file"
}

# Polls 127.0.0.1:$2 for a TCP accept until $3 (an absolute $SECONDS value).
wait_for_port() {
  local host=$1 port=$2 deadline=$3
  while :; do
    if (exec 3<>"/dev/tcp/${host}/${port}") 2>/dev/null; then
      exec 3>&- 3<&-
      return 0
    fi
    if ((SECONDS >= deadline)); then
      return 1
    fi
    sleep 1
  done
}

# Moves the stopped services' logs into logs/archive/ (docs/operations/deployment.md,
# Service logs). Best-effort: a failure warns and never fails the deploy.
archive_service_logs() {
  local dest svc cid img tag since now out stdout_ok=1
  if ! mkdir -p logs/archive || [ ! -w logs ] || [ ! -w logs/archive ]; then
    echo "warning: ${SCRIPT_DIR}/logs is not writable by $(id -un); skipping service log archive" >&2
    return 0
  fi
  # Label with the image the stopped containers ran; .env may name a failed tag.
  tag=""
  for svc in map world lobby auth; do
    cid=$("${COMPOSE[@]}" ps -a -q "$svc" 2>/dev/null) || cid=""
    if [ -n "$cid" ]; then
      img=$(docker inspect -f '{{.Config.Image}}' "$cid" 2>/dev/null) || img=""
      tag=${img##*:}
      if [ -n "$tag" ]; then
        break
      fi
    fi
  done
  dest="logs/archive/$(date -u +%Y%m%dT%H%M%SZ)_${tag:-${PREV_IMAGE_TAG:-untagged}}"
  if ! mkdir -p "$dest"; then
    echo "warning: cannot create ${SCRIPT_DIR}/${dest}; skipping service log archive" >&2
    return 0
  fi
  # A reused container keeps its output across stop/start, so stdout is cut
  # at the previous archive.
  since=$(cat logs/archive/.last-archived-at 2>/dev/null) || since=""
  now=$(date -u +%Y-%m-%dT%H:%M:%S.%NZ)
  for svc in auth lobby world map; do
    if [ -f "logs/${svc}-server.log" ]; then
      mv "logs/${svc}-server.log" "$dest/" || echo "warning: could not archive logs/${svc}-server.log" >&2
    fi
    cid=$("${COMPOSE[@]}" ps -a -q "$svc" 2>/dev/null) || cid=""
    if [ -z "$cid" ]; then
      continue
    fi
    # A container created without the logs/ bind mount holds its file inside.
    if ! docker inspect -f '{{range .Mounts}}{{println .Destination}}{{end}}' "$cid" 2>/dev/null | grep -qx /app/logs; then
      out="$dest/${svc}-server.log"
      if [ -e "$out" ]; then
        out="$dest/${svc}-server-container.log"
      fi
      docker cp "${cid}:/app/logs/${svc}-server.log" "$out" 2>/dev/null || true
    fi
    if ! "${COMPOSE[@]}" logs --no-color --no-log-prefix --timestamps ${since:+--since "$since"} "$svc" >"$dest/${svc}-stdout.log"; then
      echo "warning: could not archive ${svc} container output" >&2
      stdout_ok=0
    fi
  done
  # Kept at the old cutoff after a failed capture so the next archive retries it.
  if [ "$stdout_ok" = 1 ]; then
    printf '%s\n' "$now" >logs/archive/.last-archived-at || true
  fi
  find "$dest" -type f -empty -delete || true
  if rmdir "$dest" 2>/dev/null; then
    echo "no outgoing service logs to archive"
  else
    ARCHIVE_DEST=$dest
    echo "archived outgoing service logs to ${SCRIPT_DIR}/${dest}"
  fi
}

dump_stack_state() {
  "${COMPOSE[@]}" ps
  for svc in auth lobby world map; do
    echo "--- ${svc} (last 50 lines) ---"
    "${COMPOSE[@]}" logs --tail 50 "$svc"
  done
}

if ! command -v docker >/dev/null 2>&1 || ! docker compose version >/dev/null 2>&1; then
  echo "docker compose v2 is required but not available on PATH" >&2
  exit 1
fi

if [ ! -f docker-compose.yml ] || [ ! -f docker-compose.deploy.yml ]; then
  echo "docker-compose.yml and docker-compose.deploy.yml must both exist in ${SCRIPT_DIR}" >&2
  exit 1
fi

if [ ! -f .env ]; then
  echo "no .env in ${SCRIPT_DIR}; see docs/operations/deployment.md for the managed .env contract" >&2
  exit 1
fi

if ! grep -q '^BAHAMUT_NETWORK_SQL_PASSWORD=' .env; then
  echo ".env is missing BAHAMUT_NETWORK_SQL_PASSWORD=; see docs/operations/deployment.md" >&2
  exit 1
fi

if ! grep -q '^BAHAMUT_DB_ROOT_PASSWORD=' .env; then
  echo ".env is missing BAHAMUT_DB_ROOT_PASSWORD=; see docs/operations/deployment.md" >&2
  exit 1
fi

: "${IMAGE_TAG:?IMAGE_TAG must be set to the registry image tag to deploy}"

# Single source of truth for the compose invocation: -f order matters, and
# every call below must see both files (never a local override file).
COMPOSE=(docker compose -f docker-compose.yml -f docker-compose.deploy.yml)

DID_LOGIN=0
SERVICES_STOPPED=0
DEPLOY_OK=0
ARCHIVE_DEST=""

# A failed deploy must not leave the world offline: compose stop clears the
# restart policy, so any exit before success best-effort starts whatever
# service containers exist. The registry logout also rides here so it runs
# on failure paths too and never touches a login this script did not open.
on_exit() {
  local status=$?
  if [ "$DID_LOGIN" = 1 ]; then
    docker logout ghcr.io >/dev/null 2>&1 || true
  fi
  if [ "$DEPLOY_OK" != 1 ] && [ "$SERVICES_STOPPED" = 1 ]; then
    echo "deploy failed with status ${status}; starting stack services best-effort" >&2
    "${COMPOSE[@]}" start auth lobby world map || true
  fi
  # Compressed after the services are back so it adds no downtime.
  if [ -n "$ARCHIVE_DEST" ]; then
    find "$ARCHIVE_DEST" -type f -name '*.log' -exec gzip {} + || true
  fi
}
trap on_exit EXIT

PREV_IMAGE_TAG=$(sed -n 's/^BAHAMUT_IMAGE_TAG=//p' .env | tail -n 1)
update_env_managed_block .env "$IMAGE_TAG"

if [ -t 0 ]; then
  echo "stdin is a TTY; skipping ghcr.io login (assuming operator is already authenticated)"
else
  GHCR_TOKEN=""
  IFS= read -r GHCR_TOKEN || true
  if [ -n "$GHCR_TOKEN" ]; then
    : "${GHCR_USER:?GHCR_USER must be set when a registry token arrives on stdin}"
    printf '%s' "$GHCR_TOKEN" | docker login ghcr.io -u "$GHCR_USER" --password-stdin
    DID_LOGIN=1
  else
    echo "no token received on stdin; skipping ghcr.io login (assuming operator is already authenticated)"
  fi
fi

"${COMPOSE[@]}" --profile tools pull
"${COMPOSE[@]}" stop auth lobby world map
SERVICES_STOPPED=1

# Pre-created so the bind mount source is owned by the deploy user rather
# than auto-created root-owned by docker.
mkdir -p logs
archive_service_logs

# setup --if-empty is the state gate: an existing schema of any release is a
# no-op (refresh below brings it current), an empty or absent database seeds
# from sql/, and tables without the schema anchors mean an interrupted seed
# and fail with remediation - so any failure here aborts the deploy instead
# of guessing at the database's state. dbtool check is not usable as this
# gate because it also fails on pending migrations and on tables a newer
# release adds, both of which refresh handles.
"${COMPOSE[@]}" run --rm -T tools python3 tools/dbtool.py setup --if-empty

# Pre-created so the bind mount source is owned by the deploy user rather
# than auto-created root-owned by docker.
mkdir -p db-backups
"${COMPOSE[@]}" run --rm -T -v "$PWD/db-backups:/app/db-backups" tools python3 tools/dbtool.py backup
# dbtool.py refresh's contract: pending migrations run first (renames and
# column changes land on the existing tables), content tables are reseeded,
# protected player tables are kept additively, and migrations run once more
# for any that depend on the reseeded content.
"${COMPOSE[@]}" run --rm -T tools python3 tools/dbtool.py refresh

if [ -f local-overrides.sql ]; then
  # Deployment-local rows (for example the servers table address)
  # reapplied after content reseed.
  echo "applying local-overrides.sql after refresh"
  "${COMPOSE[@]}" run --rm -T \
    -v "$PWD/local-overrides.sql:/app/local-overrides.sql:ro" \
    tools sh -c 'MYSQL_PWD="$BAHAMUT_NETWORK_SQL_PASSWORD" mariadb -h "$BAHAMUT_NETWORK_SQL_HOST" -P "$BAHAMUT_NETWORK_SQL_PORT" -u "$BAHAMUT_NETWORK_SQL_LOGIN" "$BAHAMUT_NETWORK_SQL_DATABASE" < /app/local-overrides.sql'
fi

# The reseed resets servers to the tracked seed and only local-overrides.sql
# restores deployment values, so print what the lobby will now advertise -
# the health checks below cannot see a wrong address.
echo "servers rows after refresh:"
"${COMPOSE[@]}" run --rm -T tools sh -c 'MYSQL_PWD="$BAHAMUT_NETWORK_SQL_PASSWORD" mariadb -h "$BAHAMUT_NETWORK_SQL_HOST" -P "$BAHAMUT_NETWORK_SQL_PORT" -u "$BAHAMUT_NETWORK_SQL_LOGIN" "$BAHAMUT_NETWORK_SQL_DATABASE" -e "SELECT id, name, address, port, is_active FROM servers"'

"${COMPOSE[@]}" up -d --no-build

HEALTH_PORTS=(8080 54994 54992)
HEALTH_DEADLINE=$((SECONDS + 120))

for port in "${HEALTH_PORTS[@]}"; do
  if ! wait_for_port 127.0.0.1 "$port" "$HEALTH_DEADLINE"; then
    echo "timed out waiting for 127.0.0.1:${port} to accept connections" >&2
    dump_stack_state
    exit 1
  fi
done

# A published port accepts TCP as soon as docker's proxy binds it, before
# (or regardless of whether) the service inside is healthy - so also require
# every service container to be running with zero restarts since creation
# (a crash-looping container re-enters running between restarts).
for svc in auth lobby world map; do
  if ! "${COMPOSE[@]}" ps --status running --services | grep -qx "$svc"; then
    echo "service ${svc} is not running after startup" >&2
    dump_stack_state
    exit 1
  fi
  cid=$("${COMPOSE[@]}" ps -q "$svc")
  if [ -z "$cid" ] || [ "$(docker inspect -f '{{.RestartCount}}' "$cid")" != "0" ]; then
    echo "service ${svc} restarted during startup" >&2
    dump_stack_state
    exit 1
  fi
done

# Earlier Bahamut configuration created root@%. Keep it while the previous
# containers are the fallback, then remove it after replacement startup checks.
# Fresh databases use localhost root, so this is an idempotent no-op there.
"${COMPOSE[@]}" exec -T mariadb sh -c \
  'MYSQL_PWD="$MARIADB_ROOT_PASSWORD" mariadb --protocol=socket -u root -h localhost' <<'SQL'
DROP USER IF EXISTS 'root'@'%';
SQL

DEPLOY_OK=1

while IFS= read -r image; do
  tag=${image##*:}
  if [ "$tag" != "$IMAGE_TAG" ]; then
    docker rmi "$image" || true
  fi
done < <(docker images --format '{{.Repository}}:{{.Tag}}' | grep -E '^ghcr\.io/[^/]+/bahamut-(auth|lobby|world|map|tools):sha-')

echo "deploy complete: image tag ${IMAGE_TAG}, ports verified: ${HEALTH_PORTS[*]}"
