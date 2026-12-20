#!/usr/bin/env bash
#
# Service entrypoint: wait for the database to accept TCP connections, then
# exec the service binary. The compose healthcheck already gates start order,
# but a service can still race the very first connection after the DB reports
# healthy, so this adds a short bounded wait.
set -euo pipefail

host="${BAHAMUT_NETWORK_SQL_HOST:-mariadb}"
port="${BAHAMUT_NETWORK_SQL_PORT:-3306}"

for _ in $(seq 1 60); do
    if (exec 3<>"/dev/tcp/${host}/${port}") 2>/dev/null; then
        exec 3>&- 3<&-
        exec "$@"
    fi
    echo "entrypoint: waiting for ${host}:${port} ..."
    sleep 1
done

echo "entrypoint: database unavailable after 60 seconds: ${host}:${port}" >&2
exit 1
