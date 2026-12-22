#!/usr/bin/env python3
"""Boot-smoke check for the live server stack.

Launches the four services, reads each service's own logs/<service>-server.log
from its current run's banner onward, asserts the readiness marker and the
map's positive actor spawn count, checks that each service port is listening,
severity-scans every log by level token, and always tears down. Run it before
a client session to replace the manual eyeball step.

  python -m tools.ci.startup_checks                  # full launch-and-check run
  python -m tools.ci.startup_checks --scan-only DIR  # re-scan existing logs
The full run launches processes and expects the built service exes under
build/bin/<config>; --scan-only is pure log analysis and runs anywhere. Process launch and teardown reuse dbtool's exact-name kill so the
client launcher GUI (bahamut-launcher-shell.exe) is never matched.
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
import time
from pathlib import Path

from tools import database, dbtool, service_log
from tools.headless_client import client as headless_client
from tools.settings import StripLuaLineComments

REPO_ROOT = database.REPO_ROOT

# Service -> readiness substring, matched verbatim against the service's
# std::cout startup line (src/<svc>/*.cpp).
READINESS_MARKERS = dbtool.READINESS_MARKERS

LOBBY_BIND_PORT_FALLBACK = 54994
WORLD_BIND_PORT_FALLBACK = 54992
WORLD_IPC_PORT_FALLBACK = 54990

BIND_PORT_RE = re.compile(
    r"\b(LOBBY_BIND_PORT|WORLD_BIND_PORT|ZMQ_PORT)\s*=\s*([0-9]+)"
)


def _load_bind_ports() -> dict[str, int]:
    # Mirrors tools/database.py's default-then-local network.lua discovery, but
    # LOBBY_/WORLD_BIND_PORT sit outside its closed SQL_*-only setting regex, so
    # this reads the files directly instead of extending that allowlist.
    ports = {
        "bahamut_lobby": LOBBY_BIND_PORT_FALLBACK,
        "bahamut_world": WORLD_BIND_PORT_FALLBACK,
        "bahamut_world_ipc": WORLD_IPC_PORT_FALLBACK,
    }

    default_path = REPO_ROOT / "settings" / "default" / "network.lua"
    if not default_path.is_file():
        return ports

    values: dict[str, str] = {}
    for path in (default_path, REPO_ROOT / "settings" / "network.lua"):
        if not path.is_file():
            continue
        text = StripLuaLineComments(path.read_text(encoding="utf-8"))
        for match in BIND_PORT_RE.finditer(text):
            values[match.group(1)] = match.group(2)

    for service, key in (
        ("bahamut_lobby", "LOBBY_BIND_PORT"),
        ("bahamut_world", "WORLD_BIND_PORT"),
        ("bahamut_world_ipc", "ZMQ_PORT"),
    ):
        if key in values:
            try:
                ports[service] = int(values[key])
            except ValueError:
                pass

    return ports


_BIND_PORTS = _load_bind_ports()

# Ports each service must be LISTENING on. Map has no entry: it holds no
# listening socket at all (its inter-service link is an outbound dealer
# connect to world's ZMQ router port, and its link liveness is what the
# protocol-smoke leg proves end to end). World carries two binds: the
# client listener and the ZMQ router.
SERVICE_PORTS = {
    "bahamut_auth": (8080,),
    "bahamut_lobby": (_BIND_PORTS["bahamut_lobby"],),
    "bahamut_world": (_BIND_PORTS["bahamut_world"], _BIND_PORTS["bahamut_world_ipc"]),
}

MARIADB_PORT = 3306

# The canonical text pattern (settings/default/logging.lua PATTERN) the banner
# and severity regexes below assume. launch_services exports it so a local
# settings/logging.lua with a different PATTERN cannot make the scanner
# misread the services' logs.
CANONICAL_LOG_PATTERN = dbtool.CANONICAL_LOG_PATTERN

# The rendered pattern is "[MM/DD/YY HH:MM:SS:mmm][<service>][<level>]
# message (scope:line)": three bracket fields, then the message. Anchored at
# line start so only the level field matches: a message body containing
# "][error]" (for example a quoted peer payload) does not trip the scan.
SEVERITY_TOKEN_RE = re.compile(r"^\[[^\]]+\]\[[^\]]+\]\[(error|warning|critical)\]")

# Debug map servers on hosted Windows need about 30 s, plus the 5 s log flush.
READINESS_TIMEOUT_SEC = 90

# The client writes its own file beside the service logs. It carries no level
# tokens and severity_hits only globs *-server.log, so its pass/fail comes from
# run_protocol_smoke's explicit result checks.
HEADLESS_CLIENT_LOG_NAME = "bahamut_headless_client.log"

# Secret-bearing inputs stay in the environment, never argv.
HEADLESS_PASSWORD_ENV = headless_client.PASSWORD_ENV_NAME
HEADLESS_SESSION_ID_ENV = headless_client.SESSION_ID_ENV_NAME

# Protocol-smoke readiness marker: the map log line proving the client's Login
# reached LoginReady (src/map/session/session_handlers_login.cpp
# MapSessionAction::LoginReady, logged verbatim in the actions= summary by
# src/map/map_diagnostics.cpp).
PROTOCOL_SMOKE_READY_MARKER = "LoginReady"

# The map spawns every owned zone's script actors from the spawn set it loads
# at startup (src/map/map_engine.cpp FinalizeProduction). A missing or zero
# count is an empty world, so the check requires a positive count.
MAP_ACTOR_SPAWN_RE = re.compile(r"gamedata: actor spawn loaded: event_actors=(\d+)")

# The fixed PHC hash identifies the disposable seed independently of auth-service
# hashing defaults (src/common/crypto/argon2_hasher.cpp argon2id_verify).
TEST_ACCOUNT_ID = 1000
TEST_ACCOUNT_USERNAME = "admin1"
TEST_ACCOUNT_PASSWORD = "admin1"
TEST_ACCOUNT_PASSWORD_HASH = (
    "$argon2id$v=19$m=65536,t=3,p=4$"
    "qTsngnskc1hfUvmLl8iZag$boyzzAhKHejCH/OB9lYO7+E1uhT23asIWERZKL1LH14"
)
TEST_CHARACTER_ID = 1
TEST_CHARACTER_NAME = "Test"
# Gridania is the covered starter-city zone.
TEST_CHARACTER_ZONE_ID = 155

# state == 2 and chara_parametersave are required by
# src/map/session_lifecycle.h kGetCharacterCoreSql.
TEST_CHARACTER_STATE = 2


def print_section(name: str) -> None:
    print("")
    print(name)
    print("=" * len(name))


port_listening = dbtool.port_listening


def is_severity_line(line: str) -> bool:
    return bool(SEVERITY_TOKEN_RE.search(line))


def severity_hits(
    log_dir: Path, offsets: dict[str, int] | None = None
) -> list[tuple[str, int, str]]:
    # Live offsets select only launched service logs; --scan-only scans every
    # *-server.log in its explicit directory.
    if offsets is None:
        log_paths = sorted(Path(log_dir).glob("*-server.log"))
    else:
        log_paths = sorted(Path(log_dir) / name for name in offsets)
    hits: list[tuple[str, int, str]] = []
    for log_path in log_paths:
        lines, banner_found = service_log.ReadLogRegion(
            log_path, (offsets or {}).get(log_path.name, 0)
        )
        if not banner_found:
            hits.append((log_path.name, 0, "no run banner found in this file"))
            continue
        # JSON-mode lines are outside this text scanner; fail closed.
        json_lineno = next(
            (i for i, line in enumerate(lines, start=1) if line.startswith("{")),
            None,
        )
        if json_lineno is not None:
            hits.append(
                (log_path.name, json_lineno, "unscannable format: JSON-mode log line")
            )
            continue
        for lineno, line in enumerate(lines, start=1):
            if is_severity_line(line):
                hits.append((log_path.name, lineno, line))
    return hits


def readiness_state(
    log_dir: Path, offsets: dict[str, int] | None = None
) -> dict[str, bool]:
    offsets = offsets or {}
    state: dict[str, bool] = {}
    for service, marker in READINESS_MARKERS.items():
        log_path = service_log.ServiceLogPath(Path(log_dir), service)
        lines, banner_found = service_log.ReadLogRegion(
            log_path, offsets.get(service, 0)
        )
        state[service] = banner_found and any(marker in line for line in lines)
    return state


def protocol_smoke_login_ready(log_dir: Path | str, start_offset: int = 0) -> bool:
    map_log = service_log.ServiceLogPath(Path(log_dir), "bahamut_map")
    lines, banner_found = service_log.ReadLogRegion(map_log, start_offset)
    if not banner_found:
        return False
    return any(PROTOCOL_SMOKE_READY_MARKER in line for line in lines)


def map_actor_spawn_count(log_dir: Path | str, start_offset: int = 0) -> int | None:
    map_log = service_log.ServiceLogPath(Path(log_dir), "bahamut_map")
    lines, banner_found = service_log.ReadLogRegion(map_log, start_offset)
    if not banner_found:
        return None
    for line in lines:
        match = MAP_ACTOR_SPAWN_RE.search(line)
        if match:
            return int(match.group(1))
    return None


def report_actor_spawn(log_dir: Path | str, start_offset: int = 0) -> bool:
    print_section("Actor spawn")
    count = map_actor_spawn_count(log_dir, start_offset)
    if count:
        print(f"bahamut_map : PASS ({count} actor(s) loaded)")
        return True
    print("bahamut_map : FAIL (no positive actor spawn count after the run banner)")
    return False


TEST_CHARACTER_SERVER_ID = 1


def test_character_conflict_queries() -> list[tuple[str, tuple, str]]:
    # FOR UPDATE targets one unique key per conflict query; REPEATABLE READ
    # supplies gap locks between checks and writes. Account checks stay split
    # because one OR query cannot lock both indexes.
    # Returned as (sql, parameters, message) so the set can be asserted offline.
    return [
        (
            "SELECT id FROM accounts WHERE id = ? "
            "AND NOT (username = ? AND password_hash = ?) FOR UPDATE",
            (TEST_ACCOUNT_ID, TEST_ACCOUNT_USERNAME, TEST_ACCOUNT_PASSWORD_HASH),
            f"the account at id {TEST_ACCOUNT_ID} was not created by this seed",
        ),
        (
            "SELECT id FROM accounts WHERE username = ? "
            "AND NOT (id = ? AND password_hash = ?) FOR UPDATE",
            (TEST_ACCOUNT_USERNAME, TEST_ACCOUNT_ID, TEST_ACCOUNT_PASSWORD_HASH),
            f"the account using username {TEST_ACCOUNT_USERNAME!r} was not "
            "created by this seed",
        ),
        (
            "SELECT id FROM chara WHERE server_id = ? AND name = ? "
            "AND id <> ? FOR UPDATE",
            (TEST_CHARACTER_SERVER_ID, TEST_CHARACTER_NAME, TEST_CHARACTER_ID),
            f"another character already uses the name {TEST_CHARACTER_NAME!r}",
        ),
        (
            "SELECT account_id FROM chara WHERE id = ? AND account_id <> ? FOR UPDATE",
            (TEST_CHARACTER_ID, TEST_ACCOUNT_ID),
            f"another account already owns character id {TEST_CHARACTER_ID}",
        ),
    ]


def test_character_statements() -> list[tuple[str, tuple]]:
    # Use scoped upserts rather than REPLACE. Rebuild the required appearance
    # fields with delete-then-insert inside the same transaction.
    return [
        (
            "INSERT INTO accounts (id, username, password_hash, status, privilege) "
            "VALUES (?, ?, ?, 1, 1) "
            "ON DUPLICATE KEY UPDATE username = VALUES(username), "
            "password_hash = VALUES(password_hash), status = 1, privilege = 1",
            (TEST_ACCOUNT_ID, TEST_ACCOUNT_USERNAME, TEST_ACCOUNT_PASSWORD_HASH),
        ),
        (
            # tribe is 1 (a valid clan), not the column default 0: the map
            # first-login hook equips per-tribe race gear, and a tribe that
            # matches no clan branch leaves the slots empty so the equip fails.
            "INSERT INTO chara (id, account_id, slot, server_id, name, state, tribe, "
            "current_zone_id, destination_zone_id, position_x, position_y, position_z) "
            "VALUES (?, ?, 0, ?, ?, ?, 1, ?, ?, 0, 0, 0) "
            "ON DUPLICATE KEY UPDATE account_id = VALUES(account_id), slot = VALUES(slot), "
            "server_id = VALUES(server_id), name = VALUES(name), state = VALUES(state), "
            "tribe = VALUES(tribe), current_zone_id = VALUES(current_zone_id), "
            "destination_zone_id = VALUES(destination_zone_id)",
            (
                TEST_CHARACTER_ID,
                TEST_ACCOUNT_ID,
                TEST_CHARACTER_SERVER_ID,
                TEST_CHARACTER_NAME,
                TEST_CHARACTER_STATE,
                TEST_CHARACTER_ZONE_ID,
                TEST_CHARACTER_ZONE_ID,
            ),
        ),
        (
            # Mandatory: the map's core load inner-joins this table.
            "INSERT INTO chara_parametersave (character_id, hp, mp, main_skill) "
            "VALUES (?, 100, 100, 2) "
            "ON DUPLICATE KEY UPDATE hp = VALUES(hp), mp = VALUES(mp), "
            "main_skill = VALUES(main_skill)",
            (TEST_CHARACTER_ID,),
        ),
        (
            # Mandatory: player level is authoritative in the per-class row.
            "INSERT INTO chara_class_levels (character_id, pug) VALUES (?, 1) "
            "ON DUPLICATE KEY UPDATE pug = VALUES(pug)",
            (TEST_CHARACTER_ID,),
        ),
        (
            # Every column here is NOT NULL without a default, and an all-zero
            # appearance produces a malformed spawn packet rather than a visible
            # character, so the row is written with real values.
            "DELETE FROM chara_appearance WHERE character_id = ?",
            (TEST_CHARACTER_ID,),
        ),
        (
            "INSERT INTO chara_appearance (character_id, base_id, skin_color, "
            "hair_style, hair_color, hair_variation, eye_color, face_features, "
            "main_hand, off_hand, head, body, hands, legs, feet, waist) "
            "VALUES (?, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0)",
            (TEST_CHARACTER_ID,),
        ),
    ]


def using_operator_identity(smoke_username: str | None) -> bool:
    # Operator identities skip seeding to avoid touching another account.
    return bool(
        smoke_username
        or os.environ.get(HEADLESS_PASSWORD_ENV)
        or os.environ.get(HEADLESS_SESSION_ID_ENV)
    )


def setup_test_character() -> bool:
    print("Setting up test character...")
    try:
        settings = database.LoadDatabaseSettings()
        connection = database.Connect(settings, settings.database)
    except Exception as error:
        print(f"test character : FAIL (database connect: {error})")
        return False

    # Clear appearance before reinsertion; commit once and roll back on error.
    # Set REPEATABLE READ explicitly because conflict queries rely on gap locks.
    try:
        setup_cursor = connection.cursor()
        setup_cursor.execute("SET SESSION TRANSACTION ISOLATION LEVEL REPEATABLE READ")
        setup_cursor.close()
    except Exception as error:
        print(f"test character : FAIL (isolation level: {error})")
        connection.close()
        return False

    connection.autocommit = False
    try:
        cursor = connection.cursor()
        for query, parameters, message in test_character_conflict_queries():
            cursor.execute(query, parameters)
            if cursor.fetchone() is not None:
                connection.rollback()
                cursor.close()
                print(f"test character : FAIL ({message}; refusing to overwrite it)")
                return False

        for statement, parameters in test_character_statements():
            cursor.execute(statement, parameters)
        connection.commit()
        cursor.close()
    except Exception as error:
        try:
            connection.rollback()
        except Exception:
            pass
        print(f"test character : FAIL (seed: {error})")
        return False
    finally:
        connection.close()

    print(
        f"test character : {TEST_ACCOUNT_USERNAME} / character {TEST_CHARACTER_ID} "
        f"in zone {TEST_CHARACTER_ZONE_ID}"
    )
    return True


def run_protocol_smoke(
    log_dir: Path,
    smoke_username: str | None,
    map_start_offset: int = 0,
) -> bool:
    username = smoke_username or TEST_ACCOUNT_USERNAME
    character_id = TEST_CHARACTER_ID

    # The fixed seed password is public; operator credentials remain environment-only.
    password = os.environ.get(HEADLESS_PASSWORD_ENV) or None
    session_id = os.environ.get(HEADLESS_SESSION_ID_ENV) or None
    operator_supplied = [
        name
        for name, value in (
            (HEADLESS_PASSWORD_ENV, password),
            (HEADLESS_SESSION_ID_ENV, session_id),
        )
        if value
    ]
    if not operator_supplied:
        password = TEST_ACCOUNT_PASSWORD

    print(f"running: headless client phase c as {username}, character {character_id}")
    print(
        "credentials: "
        + (
            ", ".join(operator_supplied) + " from environment"
            if operator_supplied
            else f"seeded test account {TEST_ACCOUNT_USERNAME}"
        )
    )

    # The client's progress and verdict land in its own file in the log
    # directory; its result is checked directly below rather than through the
    # severity sweep (see HEADLESS_CLIENT_LOG_NAME).
    with open(log_dir / HEADLESS_CLIENT_LOG_NAME, "w", encoding="utf-8") as log_handle:

        def write_line(message: str) -> None:
            log_handle.write(message + "\n")
            log_handle.flush()

        write_line(f"headless client phase c as {username}, character {character_id}")
        client = headless_client.HeadlessClient(
            username=username,
            password=password,
            session_id=session_id,
            character_id=character_id,
            root=REPO_ROOT,
            log=write_line,
        )
        try:
            result = client.run_world_leg()
        except Exception as error:
            # Only the type is reported: an unexpected exception's message is
            # not scrubbed of credentials the way a phase detail is.
            write_line(f"FAIL phase c: unexpected {type(error).__name__}")
            print("headless client : FAIL (unexpected error, see the client log)")
            return False

        write_line(f"{'PASS' if result.ok else 'FAIL'} phase c: {result.detail}")

    if not result.ok:
        print("headless client : FAIL (phase c did not complete)")
        return False
    print("headless client : phase c passed")

    # The services flush info lines on a periodic timer, so the marker can
    # trail the client by a few seconds; poll instead of scanning once.
    deadline = time.monotonic() + 10.0
    while not protocol_smoke_login_ready(log_dir, map_start_offset):
        if time.monotonic() >= deadline:
            map_log_name = service_log.ServiceLogPath(log_dir, "bahamut_map").name
            print(
                f"map readiness : FAIL ({PROTOCOL_SMOKE_READY_MARKER!r} not observed "
                f"in {map_log_name})"
            )
            return False
        time.sleep(0.5)
    print(f"map readiness : {PROTOCOL_SMOKE_READY_MARKER} observed")

    return True


def run_scan_only(log_dir: Path | str) -> int:
    log_dir = Path(log_dir)

    print_section("Readiness markers")
    state = readiness_state(log_dir)
    all_ready = True
    for service in READINESS_MARKERS:
        if state[service]:
            print(f"{service} : PASS")
        else:
            print(f"{service} : FAIL (marker not found after the last run banner)")
            all_ready = False

    actor_spawn_ok = report_actor_spawn(log_dir)

    print_section("Severity scan")
    hits = severity_hits(log_dir)
    if not hits:
        print("Result: clean")
    else:
        print(f"Result: {len(hits)} hit(s)")
        for name, lineno, text in hits:
            print(f"  {name}:{lineno}: {text}")

    return 0 if all_ready and actor_spawn_ok and not hits else 1


def _service_child_environment() -> dict[str, str]:
    # Pin text logging in child services so scanner input matches its patterns.
    environment = dict(os.environ)
    environment["BAHAMUT_JSON_ENABLED"] = "0"
    environment["BAHAMUT_PATTERN"] = CANONICAL_LOG_PATTERN
    # A slow query on a loaded host is not a startup failure for the severity scan.
    environment["BAHAMUT_SQL_SLOW_QUERY_LOG_ENABLE"] = "0"
    return environment


def launch_services(bin_dir: Path, log_dir: Path) -> list[tuple[str, subprocess.Popen]]:
    # Services own these logs; startup_checks only launches them.
    environment = _service_child_environment()

    launched: list[tuple[str, subprocess.Popen]] = []
    for name in dbtool.SERVICE_NAMES:
        exe_name = f"{name}.exe" if os.name == "nt" else name
        exe_path = bin_dir / exe_name
        args = [str(exe_path)]

        popen_kwargs: dict[str, object] = {}
        if os.name == "nt":
            popen_kwargs["creationflags"] = subprocess.CREATE_NO_WINDOW
        proc = subprocess.Popen(args, cwd=REPO_ROOT, env=environment, **popen_kwargs)
        print(f"starting {name} -> {service_log.ServiceLogPath(log_dir, name)}")
        launched.append((name, proc))
    return launched


def _snapshot_offsets(log_dir: Path) -> dict[str, int]:
    # Pin each scanner to bytes appended after launch.
    offsets: dict[str, int] = {}
    for service in dbtool.SERVICE_NAMES:
        log_path = service_log.ServiceLogPath(log_dir, service)
        offsets[service] = log_path.stat().st_size if log_path.is_file() else 0
    return offsets


def run_full(
    config: str,
    protocol_smoke: bool = True,
    smoke_username: str | None = None,
) -> int:
    # Multi-config generators place binaries under build/bin/<config>;
    # single-config generators use build/bin directly.
    bin_dir = REPO_ROOT / "build" / "bin" / config
    if not bin_dir.is_dir():
        bin_dir = REPO_ROOT / "build" / "bin"
    log_dir = REPO_ROOT / "logs"

    print_section("Pre-checks")
    pre_failed = False
    # Probe the database the services will use: under compose it is the
    # mariadb service, not loopback.
    db_host, db_port = "127.0.0.1", MARIADB_PORT
    try:
        db_settings = database.LoadDatabaseSettings()
        db_host, db_port = db_settings.host, int(db_settings.port)
    except Exception as error:
        print(f"database settings unavailable ({error}); probing {db_host}:{db_port}")
    if port_listening(db_port, db_host):
        print(f"MariaDB ({db_host}:{db_port}): LISTENING")
    else:
        print(f"MariaDB ({db_host}:{db_port}): NOT LISTENING")
        pre_failed = True

    for name in READINESS_MARKERS:
        exe_name = f"{name}.exe" if os.name == "nt" else name
        exe_path = bin_dir / exe_name
        if exe_path.is_file():
            print(f"{exe_name} : found")
        else:
            print(f"{exe_name} : MISSING ({exe_path})")
            pre_failed = True

    if pre_failed:
        print("")
        print("Pre-checks failed; aborting before launch.")
        return 1

    # logs/ is tracked with a .gitkeep; this only covers a checkout where it
    # was removed by hand.
    log_dir.mkdir(parents=True, exist_ok=True)

    # Kill stray server processes so readiness markers reflect this run only.
    dbtool.KillStrayServices()
    time.sleep(0.5)

    offsets = _snapshot_offsets(log_dir)
    severity_offsets = {
        service_log.ServiceLogPath(log_dir, service).name: offset
        for service, offset in offsets.items()
    }

    launched: list[tuple[str, subprocess.Popen]] = []
    result = 1
    try:
        print_section("Launch")
        launched = launch_services(bin_dir, log_dir)

        print_section("Readiness")
        deadline = time.monotonic() + READINESS_TIMEOUT_SEC
        pending = set(READINESS_MARKERS)
        while pending and time.monotonic() < deadline:
            state = readiness_state(log_dir, offsets)
            for service in sorted(pending):
                if state[service]:
                    print(f"{service} : ready")
                    pending.discard(service)
            if pending:
                time.sleep(0.5)

        state = readiness_state(log_dir, offsets)
        service_ok: dict[str, bool] = {}
        all_ready = True
        for service in READINESS_MARKERS:
            service_ok[service] = state[service]
            if not state[service]:
                print(
                    f"{service} : FAIL (readiness marker not seen within {READINESS_TIMEOUT_SEC}s)"
                )
                all_ready = False

        actor_spawn_ok = report_actor_spawn(log_dir, offsets["bahamut_map"])

        # Run protocol smoke before severity and port checks for attribution;
        # skip seeding when an operator identity is supplied.
        protocol_smoke_ok = True
        if protocol_smoke:
            print_section("Protocol smoke")
            if using_operator_identity(smoke_username):
                print("test character : skipped (operator identity supplied)")
                seeded = True
            else:
                seeded = setup_test_character()
            protocol_smoke_ok = seeded and run_protocol_smoke(
                log_dir,
                smoke_username,
                map_start_offset=offsets["bahamut_map"],
            )

        # Scan severity before probing ports to avoid probe-induced warnings.
        print_section("Severity scan")
        hits = severity_hits(log_dir, severity_offsets)
        if not hits:
            print("Result: clean")
        else:
            print(f"Result: {len(hits)} hit(s)")
            for name, lineno, text in hits:
                print(f"  {name}:{lineno}: {text}")

        print_section("Port check")
        all_ports_up = True
        for service, ports in SERVICE_PORTS.items():
            for port in ports:
                if port_listening(port):
                    print(f"{service} (port {port}): LISTENING")
                else:
                    print(f"{service} (port {port}): NOT LISTENING")
                    all_ports_up = False
                    service_ok[service] = False

        print_section("Process check")
        all_alive = True
        for name, proc in launched:
            if proc.poll() is not None:
                print(f"{name} exited early (exit code {proc.returncode})")
                all_alive = False
        if all_alive:
            print("All service processes still running.")

        print_section("Summary")
        for service in READINESS_MARKERS:
            print(f"{service} : {'PASS' if service_ok[service] else 'FAIL'}")
        print(f"actor-spawn : {'PASS' if actor_spawn_ok else 'FAIL'}")
        if protocol_smoke:
            print(f"protocol-smoke : {'PASS' if protocol_smoke_ok else 'FAIL'}")

        if (
            all_ready
            and actor_spawn_ok
            and all_ports_up
            and all_alive
            and not hits
            and protocol_smoke_ok
        ):
            print("Overall: PASS")
            result = 0
        else:
            print("Overall: FAIL")
            result = 1
    finally:
        print_section("Teardown")
        dbtool.KillStrayServices()
        print("stopped all service processes")

    return result


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(
        description=__doc__,
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    ap.add_argument(
        "--config", default="Release", help="build configuration under build/bin/"
    )
    ap.add_argument(
        "--scan-only", metavar="DIR", help="re-scan an existing logs directory and exit"
    )
    # The protocol leg runs by default: a stack that boots but cannot complete a
    # login is not healthy, and the seeded test identity means the check needs
    # nothing from the environment it runs in.
    ap.add_argument(
        "--no-protocol-smoke",
        dest="protocol_smoke",
        action="store_false",
        help=(
            "skip the login leg and check readiness, ports and logs only. The "
            "default seeds a test account and requires the headless client's "
            "phase c to reach LoginReady against the launched stack"
        ),
    )
    ap.add_argument(
        "--smoke-username",
        help="protocol-smoke: account username, passed to the headless client",
    )
    # No credential flag: secrets are inherited from the environment, never argv.
    args = ap.parse_args(argv)

    if args.scan_only:
        return run_scan_only(args.scan_only)
    return run_full(
        args.config,
        protocol_smoke=args.protocol_smoke,
        smoke_username=args.smoke_username,
    )


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
