from __future__ import annotations

import argparse
import ast
import getpass
import hashlib
import http.client
import importlib.util
import json
import os
import re
import shutil
import socket
import subprocess
import sys
import time
import urllib.error
import urllib.request
from dataclasses import dataclass
from datetime import datetime, timezone
from pathlib import Path
from typing import BinaryIO, Mapping, Sequence


# `python tools/dbtool.py` puts tools/ first on sys.path; the package imports
# below and the migrations need the repository root.
_ROOT = str(Path(__file__).resolve().parents[1])
if _ROOT not in sys.path:
    sys.path.insert(0, _ROOT)

from tools.database import (  # noqa: E402
    REPO_ROOT,
    Connect,
    DatabaseSettings,
    DbToolError,
    ImportMariaDb,
    LoadDatabaseSettings,
    ValidateIdentifier,
)
from tools.module_manifest import ParseModuleManifest, ReadModuleList  # noqa: E402,F401
from tools.service_log import (  # noqa: E402
    LaunchLogBoundary,
    ReadLogRegion,
    ServiceLogPath,
    SnapshotLaunchLog,
)
from tools.settings import StripLuaLineComments  # noqa: E402

SQL_DIR = REPO_ROOT / "sql"
MODULES_DIR = REPO_ROOT / "modules"
MIGRATIONS_DIR = REPO_ROOT / "tools" / "migrations"

DUMP_TOOL_CANDIDATES = ("mariadb-dump", "mysqldump")
LOAD_TOOL_CANDIDATES = ("mariadb", "mysql")

# Content tables that hold live account/character data, plus other tables
# that hold live runtime state with no seed rows of their own. reseed
# refuses to touch any of these; their rows only ever change through
# gameplay.
PROTECTED_SEED_TABLES = {
    "map_writer_ownership",
    "accounts",
    "accounts_banned",
    "accounts_sessions",
    "account_ip_record",
    "chara",
    "chara_airship_bookings",
    "chara_sessions",
    "chara_aetherytes",
    "chara_appearance",
    "chara_armoire",
    "chara_blacklist",
    "chara_chocobo",
    "chara_companion",
    "chara_class_exp",
    "chara_class_levels",
    "chara_commands",
    "chara_jail",
    "chara_custom_attributes",
    "chara_faction_credits",
    "chara_friend_list",
    "chara_guildleve_allowance",
    "chara_guildleve_offer",
    "chara_guildleve_offer_cycle",
    "chara_hotbar",
    "chara_inventory",
    "chara_inventory_equipment",
    "chara_linkshells",
    "chara_npc_linkshells",
    "chara_parametersave",
    "chara_quest_completed",
    "chara_quest_guildleve_local",
    "chara_quest_guildleve_local_crafts",
    "chara_quest_guildleve_local_appraisals",
    "chara_quest_guildleve_local_terminals",
    "chara_quest_guildleve_gather_action",
    "chara_quest_guildleve_regional",
    "chara_quest_guildleve_evidence",
    "chara_quest_guildleve_history",
    "chara_quest_guildleve_item_acquisition",
    "chara_quest_scenario",
    "chara_retainers",
    "chara_status_effects",
    "chara_timers",
    "chara_vars",
    "chara_achievements",
    "reserved_names",
    # Live runtime data with DDL-only seeds: rows exist only from gameplay,
    # never from sql/*.sql.
    "audit_gm",
    "item_instances",
    "item_instance_dealing",
    "item_instance_modifiers",
    "linkshells",
    "retainer_inventory",
    "retainers",
    "world_admission_credentials",
    "supportdesk_tickets",
}

# Content tables whose seed rows do not exist yet (their sql/*.sql file is
# DDL-only). refresh treats them as content, not player state, so a table
# leaves this list when its seed INSERTs land.
UNSEEDED_CONTENT_TABLES: set[str] = set()

# Lua owns these catalogs; SQL seed inputs that name their tables are refused.
LUA_SHOP_STOCK_TABLES = {"shop_items", "gc_seal_shop_items"}
LUA_GATHERING_TABLES = {
    "gathering_points",
    "server_gathering_points",
    "gathering_pools",
    "gathering_item_pools",
    "server_gathering_item_pools",
    "gathering_pool_items",
    "gathering_item_pool_entries",
    "server_gathering_item_pool_entries",
}

LUA_FISHING_TABLES = {
    "fishing_pools",
    "server_fishing_pools",
    "fishing_pool_items",
    "fishing_pool_entries",
    "server_fishing_pool_entries",
    "fishing_areas",
    "server_fishing_areas",
    "fishing_bait",
    "fishing_bait_rules",
    "server_fishing_bait_rules",
}

# The four bahamut SERVER processes launch manages. Exact image names only -
# never widen this to a 'bahamut*' wildcard or substring match. The client
# launcher GUI is bahamut-launcher-shell.exe and must never be touched here.
SERVICE_NAMES = ("bahamut_auth", "bahamut_lobby", "bahamut_world", "bahamut_map")

REQUIRED_SCHEMA_TABLES = [
    "accounts",
    "accounts_sessions",
    "accounts_banned",
    "account_ip_record",
    "servers",
    "chara",
    "zones",
    "world_admission_credentials",
    "exp_level_growth",
]

# Tables whose presence identifies an existing bahamut database in any
# historical shape; neither has ever been renamed. The setup --if-empty state
# gate keys on these rather than REQUIRED_SCHEMA_TABLES: a table added in a
# later release is absent from an older database until refresh creates it,
# and that database is out of date, not partially initialized.
SCHEMA_ANCHOR_TABLES = ("accounts", "servers")

USERNAME_RE = re.compile(r"^[A-Za-z0-9_\-]+$")
MIGRATION_FILENAME_RE = re.compile(r"^\d{3}_[a-z][a-z0-9_]*\.py$")
CREATE_TABLE_RE = re.compile(
    r"CREATE TABLE(?:\s+IF NOT EXISTS)?\s+`?([A-Za-z0-9_]+)`?", re.IGNORECASE
)

USERNAME_MIN_LENGTH = 3
USERNAME_MAX_LENGTH = 32
PASSWORD_MIN_LENGTH = 8
PASSWORD_MAX_LENGTH = 128

INDEFINITE_BAN_UNTIL = "9999-12-31 23:59:59"

DEFAULT_AUTH_API_BASE = "http://127.0.0.1:8080"
ADMIN_RESET_LOCKOUT_PATH = "/api/v1/admin/reset-lockout"


class MigrationInspectionError(DbToolError):
    pass


@dataclass(frozen=True)
class DatabaseInspection:
    settings: DatabaseSettings | None
    state: str
    cause: str
    next_action: str
    pending: tuple[str, ...] = ()


def QuoteIdentifier(identifier: str) -> str:
    ValidateIdentifier(identifier, "database identifier")
    return f"`{identifier}`"


def FindSqlFiles(sql_dir: Path = SQL_DIR) -> list[Path]:
    if not sql_dir.exists():
        raise DbToolError(f"SQL directory is missing: {sql_dir}")

    return sorted(path for path in sql_dir.glob("*.sql") if path.is_file())


def FindModuleSqlFiles(modules_dir: Path = MODULES_DIR) -> list[Path]:
    module_names = ReadModuleList(modules_dir)

    sql_files: list[Path] = []
    for module_name in module_names:
        module_dir = modules_dir / module_name
        if not module_dir.is_dir():
            print(
                f"WARNING: module '{module_name}' is listed in "
                "modules/init.txt or init.local.txt but has no folder",
                file=sys.stderr,
            )
            continue
        sql_files.extend(
            sorted(path for path in module_dir.glob("**/*.sql") if path.is_file())
        )

    return sql_files


def AllSqlFiles(sql_dir: Path = SQL_DIR, modules_dir: Path = MODULES_DIR) -> list[Path]:
    return FindSqlFiles(sql_dir) + FindModuleSqlFiles(modules_dir)


def SplitSqlStatements(text: str) -> list[str]:
    statements: list[str] = []
    current: list[str] = []
    quote = ""
    line_comment = False
    block_comment = False
    index = 0

    while index < len(text):
        char = text[index]
        next_char = text[index + 1] if index + 1 < len(text) else ""

        if line_comment:
            if char == "\n":
                line_comment = False
            index += 1
            continue

        if block_comment:
            if char == "*" and next_char == "/":
                block_comment = False
                index += 2
            else:
                index += 1
            continue

        if quote:
            current.append(char)
            if char == quote and (index == 0 or text[index - 1] != "\\"):
                quote = ""
            index += 1
            continue

        if char in ("'", '"', "`"):
            quote = char
            current.append(char)
            index += 1
            continue

        if char == "-" and next_char == "-":
            line_comment = True
            index += 2
            continue

        if char == "/" and next_char == "*":
            block_comment = True
            index += 2
            continue

        if char == ";":
            statement = "".join(current).strip()
            if statement:
                statements.append(statement)
            current = []
            index += 1
            continue

        current.append(char)
        index += 1

    statement = "".join(current).strip()
    if statement:
        statements.append(statement)

    return statements


def ValidateUsername(username: str) -> None:
    if not isinstance(username, str) or not username:
        raise DbToolError("username must not be empty")

    if len(username) < USERNAME_MIN_LENGTH:
        raise DbToolError(f"username must be at least {USERNAME_MIN_LENGTH} characters")

    if len(username) > USERNAME_MAX_LENGTH:
        raise DbToolError(f"username must be at most {USERNAME_MAX_LENGTH} characters")

    if not USERNAME_RE.match(username):
        raise DbToolError(
            "username may only contain ASCII letters, digits, underscore, and hyphen"
        )


def ValidatePassword(password: str) -> None:
    if not isinstance(password, str):
        raise DbToolError("password must be a string")

    encoded = password.encode("utf-8")
    if len(encoded) < PASSWORD_MIN_LENGTH:
        raise DbToolError(f"password must be at least {PASSWORD_MIN_LENGTH} bytes")

    if len(encoded) > PASSWORD_MAX_LENGTH:
        raise DbToolError(f"password must be at most {PASSWORD_MAX_LENGTH} bytes")


def HashPassword(plaintext: str) -> str:
    ValidatePassword(plaintext)
    try:
        from argon2 import PasswordHasher
    except ImportError as exc:
        raise DbToolError(
            "Python package 'argon2-cffi' is required. Run: python -m pip install -r tools/requirements.txt"
        ) from exc

    return PasswordHasher(time_cost=3, memory_cost=65536, parallelism=1).hash(plaintext)


def DatabaseExists(settings: DatabaseSettings) -> bool:
    connection = Connect(settings)
    try:
        cursor = connection.cursor()
        cursor.execute(
            "SELECT SCHEMA_NAME FROM INFORMATION_SCHEMA.SCHEMATA WHERE SCHEMA_NAME = ?",
            (settings.database,),
        )
        return cursor.fetchone() is not None
    finally:
        connection.close()


def CreateDatabase(settings: DatabaseSettings) -> None:
    connection = Connect(settings)
    try:
        cursor = connection.cursor()
        cursor.execute(
            f"CREATE DATABASE IF NOT EXISTS {QuoteIdentifier(settings.database)} "
            "CHARACTER SET utf8mb4 COLLATE utf8mb4_general_ci"
        )
    finally:
        connection.close()


def CountTables(settings: DatabaseSettings) -> int:
    connection = Connect(settings)
    try:
        cursor = connection.cursor()
        cursor.execute(
            "SELECT COUNT(*) FROM INFORMATION_SCHEMA.TABLES WHERE TABLE_SCHEMA = ?",
            (settings.database,),
        )
        row = cursor.fetchone()
        return int(row[0]) if row else 0
    finally:
        connection.close()


def ApplySqlFiles(
    settings: DatabaseSettings,
    sql_files: Sequence[Path],
    *,
    preserve_player_data: bool = False,
) -> None:
    for sql_file in sql_files:
        statements = SplitSqlStatements(sql_file.read_text(encoding="utf-8"))
        ValidateLuaCatalogSqlAuthority(sql_file, statements)
    mariadb = ImportMariaDb()
    connection = Connect(settings, settings.database)
    # Batch each SQL file in one transaction; DDL commits implicitly.
    connection.autocommit = False
    try:
        cursor = connection.cursor()
        # Disable FK checks for name-sorted restore; this connection closes
        # before migrations restore checks.
        cursor.execute("SET SESSION foreign_key_checks = 0")
        for sql_file in sql_files:
            print(f"Applying {sql_file.relative_to(REPO_ROOT).as_posix()}")
            statements = SplitSqlStatements(sql_file.read_text(encoding="utf-8"))
            if (
                preserve_player_data
                and ExtractSeedTableName(statements) in PROTECTED_SEED_TABLES
            ):
                statements = [
                    statement
                    for statement in statements
                    if not IsDropTableStatement(statement)
                ]
            for statement in statements:
                try:
                    cursor.execute(statement)
                except mariadb.Error as exc:
                    raise DbToolError(f"{sql_file.name}: {exc}") from exc
            connection.commit()
    finally:
        connection.close()


MIGRATION_REQUIRED_FUNCTIONS = (
    "migration_name",
    "check_preconditions",
    "needs_to_run",
    "migrate",
)


def DiscoverMigrationFiles(migrations_dir: Path = MIGRATIONS_DIR) -> list[Path]:
    if not migrations_dir.exists():
        return []

    files: list[Path] = []
    for path in sorted(migrations_dir.glob("*.py")):
        if path.name == "__init__.py":
            continue
        if not MIGRATION_FILENAME_RE.match(path.name):
            raise DbToolError(
                f"invalid migration filename '{path.name}' "
                "(expected NNN_description.py)"
            )
        files.append(path)

    return files


def LoadMigrationModule(path: Path):
    spec = importlib.util.spec_from_file_location(
        f"bahamut_migration_{path.stem}", path
    )
    if spec is None or spec.loader is None:
        raise DbToolError(f"cannot load migration module: {path}")

    module = importlib.util.module_from_spec(spec)
    try:
        spec.loader.exec_module(module)
    except Exception as exc:
        raise DbToolError(f"cannot load migration module {path.name}: {exc}") from exc

    missing = [
        name for name in MIGRATION_REQUIRED_FUNCTIONS if not hasattr(module, name)
    ]
    if missing:
        raise DbToolError(
            f"{path.name} is missing required function(s): {', '.join(missing)}"
        )

    return module


def RunAllMigrations(
    settings: DatabaseSettings, migrations_dir: Path = MIGRATIONS_DIR
) -> int:
    migration_files = DiscoverMigrationFiles(migrations_dir)
    if not migration_files:
        print("No migrations to run.")
        return 0

    connection = Connect(settings, settings.database)
    applied = 0
    try:
        cursor = connection.cursor()
        for path in migration_files:
            module = LoadMigrationModule(path)
            try:
                name = module.migration_name()
                if not module.check_preconditions(cursor):
                    print(f"skip {name} ({path.name}): preconditions not met")
                    continue

                if not module.needs_to_run(cursor):
                    continue

                module.migrate(cursor, connection)
            except DbToolError:
                raise
            except Exception as exc:
                raise DbToolError(f"migration {path.name} failed: {exc}") from exc

            print(f"applied {name} ({path.name})")
            applied += 1
    finally:
        connection.close()

    if applied == 0:
        print("No migrations to run.")
    else:
        print(f"Applied {applied} migration(s).")

    return applied


def PendingMigrations(
    settings: DatabaseSettings,
    migrations_dir: Path = MIGRATIONS_DIR,
    *,
    quiet: bool = False,
) -> list[str]:
    migration_files = DiscoverMigrationFiles(migrations_dir)
    if not migration_files:
        return []

    connection = Connect(settings, settings.database)
    pending: list[str] = []
    try:
        cursor = connection.cursor()
        for path in migration_files:
            module = LoadMigrationModule(path)
            try:
                name = module.migration_name()
                if not module.check_preconditions(cursor):
                    if not quiet:
                        print(f"skip {name} ({path.name}): preconditions not met")
                    continue

                if module.needs_to_run(cursor):
                    pending.append(name)
            except DbToolError:
                raise
            except RuntimeError as exc:
                raise MigrationInspectionError(
                    f"migration {path.name} inspection refused: {exc}"
                ) from exc
            except Exception as exc:
                raise DbToolError(f"migration {path.name} failed: {exc}") from exc
    finally:
        connection.close()

    return pending


def FindDumpTool() -> str | None:
    for candidate in DUMP_TOOL_CANDIDATES:
        resolved = shutil.which(candidate)
        if resolved:
            return resolved
    return None


def BackupTimestamp() -> str:
    return datetime.now(timezone.utc).strftime("%Y%m%d_%H%M%S")


def BuildBackupCommand(
    dump_tool: str, settings: DatabaseSettings, output_path: Path
) -> list[str]:
    # The password is passed via the MYSQL_PWD environment variable (see RunBackup),
    # not on argv, so it does not appear in the process list.
    return [
        dump_tool,
        "--host",
        settings.host,
        "--port",
        str(settings.port),
        "--user",
        settings.login,
        "--single-transaction",
        "--result-file",
        str(output_path),
        settings.database,
    ]


def RunBackup(
    settings: DatabaseSettings,
    backups_dir: Path | None = None,
    timestamp: str | None = None,
) -> Path:
    if not DatabaseExists(settings):
        raise DbToolError(f"{settings.database} does not exist; nothing to back up.")

    dump_tool = FindDumpTool()
    if dump_tool is None:
        raise DbToolError(
            "no database dump tool found on PATH (looked for: "
            + ", ".join(DUMP_TOOL_CANDIDATES)
            + "). Install the MariaDB client tools or add them to PATH."
        )

    backup_root = backups_dir or (REPO_ROOT / "db-backups")
    try:
        backup_root.mkdir(parents=True, exist_ok=True)
    except OSError as exc:
        raise DbToolError(
            f"failed to create backup directory {backup_root}: {exc}"
        ) from exc
    created_utc = timestamp or BackupTimestamp()
    output_path = backup_root / f"{settings.database}_{created_utc}.sql"
    # An exclusive create settles two backups in the same second; the dump tool
    # then overwrites this empty reservation.
    try:
        output_path.open("x").close()
    except FileExistsError as exc:
        raise DbToolError(f"backup already exists: {output_path}") from exc
    except OSError as exc:
        raise DbToolError(f"failed to create backup {output_path}: {exc}") from exc

    command = BuildBackupCommand(dump_tool, settings, output_path)

    environment = dict(os.environ)
    if settings.password:
        environment["MYSQL_PWD"] = settings.password

    try:
        subprocess.run(
            command, env=environment, check=True, capture_output=True, text=True
        )
    except OSError as exc:
        raise DbToolError(
            f"failed to launch {dump_tool}: {exc} "
            f"(incomplete dump left at {output_path})"
        ) from exc
    except subprocess.CalledProcessError as exc:
        detail = (exc.stderr or "").strip() or f"exit code {exc.returncode}"
        raise DbToolError(
            f"backup failed: {detail} (incomplete dump left at {output_path})"
        ) from exc

    try:
        with OpenDumpFile(output_path) as dump_handle:
            ValidateDump(dump_handle, output_path)
    except DbToolError as exc:
        raise DbToolError(f"{exc} (incomplete dump left at {output_path})") from exc

    return output_path


# The dump tools write the trailer only when the dump finishes, so its absence
# means a truncated dump.
DUMP_TRAILER = b"-- Dump completed"
DUMP_TAIL_BYTES = 8192


def OpenDumpFile(path: Path) -> BinaryIO:
    # Unbuffered: the load tool reads this descriptor, so a seek has to reach the
    # operating system instead of stopping in a Python buffer.
    try:
        if not path.exists():
            raise DbToolError(f"not found: {path}")
        if not path.is_file():
            raise DbToolError(
                f"not a dump file: {path} (pass the .sql dump file, not a directory)"
            )
        return path.open("rb", buffering=0)
    except OSError as exc:
        raise DbToolError(f"failed to open dump file {path}: {exc}") from exc


def ValidateDump(handle: BinaryIO, path: Path) -> None:
    try:
        size = handle.seek(0, os.SEEK_END)
        if size == 0:
            raise DbToolError(f"dump file is empty: {path}")
        tail_start = max(0, size - DUMP_TAIL_BYTES)
        handle.seek(tail_start)
        tail = handle.read().rstrip()
        handle.seek(0)
    except OSError as exc:
        raise DbToolError(f"failed to inspect dump file {path}: {exc}") from exc

    line_start = tail.rfind(b"\n") + 1
    # With no line break in a window that opens mid-file, the last line is cut.
    cut_line = line_start == 0 and tail_start > 0
    if cut_line or not tail[line_start:].startswith(DUMP_TRAILER):
        raise DbToolError(f"dump has no completion trailer: {path}")


def ConfirmOrRaise(prompt: str, assume_yes: bool) -> None:
    if assume_yes:
        return
    if not sys.stdin.isatty():
        raise DbToolError(
            f"refusing to prompt on non-interactive stdin ({prompt}); pass --yes to proceed"
        )
    try:
        answer = input(f"{prompt} [y/N] ")
    except EOFError:
        answer = ""
    if answer.strip().lower() not in ("y", "yes"):
        raise DbToolError("aborted")


def MissingTables(settings: DatabaseSettings, tables: Sequence[str]) -> list[str]:
    if not DatabaseExists(settings):
        return list(tables)

    connection = Connect(settings)
    try:
        cursor = connection.cursor()
        placeholders = ", ".join("?" for _ in tables)
        cursor.execute(
            "SELECT TABLE_NAME FROM INFORMATION_SCHEMA.TABLES "
            f"WHERE TABLE_SCHEMA = ? AND TABLE_NAME IN ({placeholders})",
            (settings.database, *tables),
        )
        found = {row[0] for row in cursor.fetchall()}
        return [table for table in tables if table not in found]
    finally:
        connection.close()


def MissingRequiredTables(settings: DatabaseSettings) -> list[str]:
    return MissingTables(settings, REQUIRED_SCHEMA_TABLES)


def SchemaAnchorsPresent(settings: DatabaseSettings) -> bool:
    return not MissingTables(settings, SCHEMA_ANCHOR_TABLES)


def LookupAccountId(settings: DatabaseSettings, username: str) -> int:
    ValidateUsername(username)
    connection = Connect(settings, settings.database)
    try:
        cursor = connection.cursor()
        cursor.execute("SELECT id FROM accounts WHERE username = ?", (username,))
        row = cursor.fetchone()
        if row is None:
            raise DbToolError(f"no account with username '{username}'")
        return int(row[0])
    finally:
        connection.close()


def InsertAccountRow(
    settings: DatabaseSettings, username: str, password_hash: str
) -> int:
    mariadb = ImportMariaDb()
    connection = Connect(settings, settings.database)
    try:
        cursor = connection.cursor()
        try:
            cursor.execute(
                "INSERT INTO accounts (username, password_hash) VALUES (?, ?)",
                (username, password_hash),
            )
        except mariadb.IntegrityError as exc:
            raise DbToolError(f"username '{username}' is already taken") from exc

        cursor.execute("SELECT LAST_INSERT_ID()")
        row = cursor.fetchone()
        return int(row[0]) if row else 0
    finally:
        connection.close()


def InsertBanRow(
    settings: DatabaseSettings,
    account_id: int,
    comment: str | None,
    unbanned_at: str = INDEFINITE_BAN_UNTIL,
) -> None:
    connection = Connect(settings, settings.database)
    try:
        cursor = connection.cursor()
        cursor.execute(
            "INSERT INTO accounts_banned (account_id, banned_at, unbanned_at, comment) "
            "VALUES (?, NOW(), ?, ?) "
            "ON DUPLICATE KEY UPDATE banned_at = NOW(), unbanned_at = VALUES(unbanned_at), "
            "comment = VALUES(comment)",
            (account_id, unbanned_at, comment),
        )
    finally:
        connection.close()


def DeleteBanRow(settings: DatabaseSettings, account_id: int) -> int:
    connection = Connect(settings, settings.database)
    try:
        cursor = connection.cursor()
        cursor.execute(
            "DELETE FROM accounts_banned WHERE account_id = ?", (account_id,)
        )
        return int(cursor.rowcount)
    finally:
        connection.close()


def SelectAccountSummaries(settings: DatabaseSettings) -> list[tuple]:
    connection = Connect(settings, settings.database)
    try:
        cursor = connection.cursor()
        cursor.execute(
            "SELECT a.id, a.username, a.created_at, a.status, b.unbanned_at "
            "FROM accounts a LEFT JOIN accounts_banned b ON b.account_id = a.id "
            "ORDER BY a.id"
        )
        return list(cursor.fetchall())
    finally:
        connection.close()


def PrintSettings(settings: DatabaseSettings) -> None:
    password_state = "set" if settings.password else "empty"
    print(f"Host: {settings.host}")
    print(f"Port: {settings.port}")
    print(f"Login: {settings.login}")
    print(f"Password: {password_state}")
    print(f"Database: {settings.database}")


def CommandSettings(args: argparse.Namespace) -> int:
    settings = LoadDatabaseSettings()
    PrintSettings(settings)
    return 0


def CommandPlan(args: argparse.Namespace) -> int:
    settings = LoadDatabaseSettings()
    sql_files = FindSqlFiles()
    module_sql_files = FindModuleSqlFiles()
    PrintSettings(settings)
    print("")
    print(f"SQL files: {len(sql_files)}")
    for sql_file in sql_files:
        print(sql_file.relative_to(REPO_ROOT).as_posix())
    print("")
    print(f"Module SQL files: {len(module_sql_files)}")
    for sql_file in module_sql_files:
        print(sql_file.relative_to(REPO_ROOT).as_posix())
    return 0


def MaskInspectionText(text: str, settings: DatabaseSettings | None) -> str:
    secrets = (
        settings.password if settings else "",
        os.environ.get("BAHAMUT_NETWORK_SQL_PASSWORD", ""),
    )
    for secret in secrets:
        if secret:
            text = text.replace(secret, "<redacted>")
    return text


def DatabaseErrorNumber(error: Exception) -> int | None:
    # Connector errors survive Connect/PendingMigrations through exception causes.
    while error is not None:
        number = getattr(error, "errno", None)
        if isinstance(number, int):
            return number
        error = error.__cause__
    return None


def InspectDatabase() -> DatabaseInspection:
    settings = None
    stage = "configuration"
    try:
        settings = LoadDatabaseSettings()
        stage = "prerequisite"
        ImportMariaDb()
    except (DbToolError, OSError, UnicodeError) as exc:
        return DatabaseInspection(
            settings,
            "configuration/prerequisite error",
            MaskInspectionText(str(exc), settings),
            "python -m pip install -r tools/requirements.txt"
            if stage == "prerequisite"
            else "Correct the reported SQL setting or settings file, then run check.",
        )

    stage = "connection"
    try:
        # Metadata visibility alone cannot distinguish an absent schema from a
        # denied one. Selecting it first gives the connector's concrete cause.
        connection = Connect(settings, settings.database)
        connection.close()
        stage = "schema inspection"
        if not DatabaseExists(settings):
            return DatabaseInspection(
                settings,
                "inspection denied",
                "The selected database is not visible in schema metadata.",
                "Grant this login access to the configured database, then run check.",
            )
        if CountTables(settings) == 0:
            return DatabaseInspection(
                settings,
                "empty",
                "The configured database has no visible tables.",
                "python tools/dbtool.py setup --if-empty",
            )
        anchors = MissingTables(settings, SCHEMA_ANCHOR_TABLES)
        if anchors:
            return DatabaseInspection(
                settings,
                "partial",
                "Other tables exist, but schema anchors are missing: "
                + ", ".join(anchors),
                "Investigate the partial schema against a verified backup before choosing a repair or restore.",
            )
        missing = MissingRequiredTables(settings)
        if missing:
            stage = "refresh preservation preflight"
            ValidateRefreshTableProtection(FindSqlFiles())
            return DatabaseInspection(
                settings,
                "incomplete",
                "Schema anchors exist; required tables are missing: "
                + ", ".join(missing),
                "python tools/dbtool.py refresh",
            )
        stage = "migration inspection"
        pending = PendingMigrations(settings, quiet=True)
        if pending:
            return DatabaseInspection(
                settings,
                "migration pending",
                "Read-only predicates found pending migrations.",
                "python tools/dbtool.py refresh",
                tuple(pending),
            )
        return DatabaseInspection(
            settings,
            "ready within check scope",
            "Required tables exist and the migration predicates report no pending work.",
            "python tools/dbtool.py launch",
        )
    except Exception as exc:
        number = DatabaseErrorNumber(exc)
        detail = MaskInspectionText(str(exc), settings)
        if stage == "connection" and number == 1049:
            return DatabaseInspection(
                settings, "absent", detail, "python tools/dbtool.py setup --if-empty"
            )
        if number in (2002, 2003, 2005, 2006, 2013):
            return DatabaseInspection(
                settings,
                "unreachable",
                detail,
                "Verify MariaDB is reachable at the configured host and port, then run check.",
            )
        if number in (1045, 1698):
            return DatabaseInspection(
                settings,
                "authentication failed",
                detail,
                "Correct configured SQL_LOGIN/SQL_PASSWORD or their "
                "BAHAMUT_NETWORK_SQL_LOGIN/BAHAMUT_NETWORK_SQL_PASSWORD overrides, then run check.",
            )
        if number in (1044, 1142, 1143, 1227, 1370):
            return DatabaseInspection(
                settings,
                "inspection denied",
                detail,
                "Grant this login the reported inspection permission, then run check.",
            )
        if (
            isinstance(exc, MigrationInspectionError)
            or stage == "refresh preservation preflight"
        ):
            return DatabaseInspection(
                settings,
                "inspection conflict",
                detail,
                "Inspect the named conflict and preserve its rows before retrying check.",
            )
        return DatabaseInspection(
            settings,
            "inspection failed",
            f"{stage}: {detail}; later database state is unknown.",
            "Resolve the reported inspection error, then run check.",
        )


def PrintDatabaseInspection(inspection: DatabaseInspection) -> None:
    settings = inspection.settings
    if settings is None:
        print("Database target: unavailable until configuration is valid")
    else:
        print(
            MaskInspectionText(
                f"Database target: {settings.database}@{settings.host}:{settings.port}; login={settings.login}; "
                f"password={'<set>' if settings.password else '<empty>'}",
                settings,
            )
        )
    print(f"State: {inspection.state}")
    print(f"Cause: {inspection.cause}")
    for name in inspection.pending:
        print("  pending: " + MaskInspectionText(name, settings))
    print(f"Next action: {inspection.next_action}")


def PrintRefreshScope() -> None:
    print(
        "Refresh scope: reseed SQL content and reconcile source event placements/replays, "
        "selected actor-class paths and graphic support. Protected player rows and unrelated "
        "custom tables remain; source-owned content and event rows may be replaced."
    )
    print(
        "Check does not guarantee a write will succeed. Operation-time migration conflicts "
        "stop at their named cause; earlier autocommit/DDL work may remain. Preserve conflicting "
        "rows, repair the cause and retry. Preserved custom content may still report pending."
    )


def CommandCheck(args: argparse.Namespace) -> int:
    inspection = InspectDatabase()
    PrintDatabaseInspection(inspection)
    return 0 if inspection.state == "ready within check scope" else 1


def CommandSetup(args: argparse.Namespace) -> int:
    settings = LoadDatabaseSettings()
    sql_files = AllSqlFiles()

    if getattr(args, "if_empty", False):
        # Three states: an existing schema (any release) is left alone for
        # refresh to bring current, an empty or absent database seeds, and
        # tables without the anchors mean an interrupted seed.
        if SchemaAnchorsPresent(settings):
            print(
                f"Schema already present in {settings.database}; nothing to apply. "
                "Pending schema changes are applied by 'dbtool.py refresh'."
            )
            return 0
        if DatabaseExists(settings) and CountTables(settings) > 0:
            raise DbToolError(
                f"{settings.database} is partially initialized: "
                f"{', '.join(SCHEMA_ANCHOR_TABLES)} are missing but other tables "
                "exist. Investigate the partial schema against a verified backup "
                "before choosing a repair or restore."
            )

    database_exists = DatabaseExists(settings)
    if not database_exists:
        print(f"Creating database {settings.database}.")
        CreateDatabase(settings)

    table_count = CountTables(settings)
    if table_count > 0 and not args.force:
        raise DbToolError(
            f"{settings.database} already has {table_count} table(s). "
            "Use --force to reapply SQL files that may drop tables."
        )

    if getattr(args, "backup", False) and database_exists and table_count > 0:
        backup_path = RunBackup(settings)
        print(
            f"Backed up {settings.database} to "
            f"{backup_path.relative_to(REPO_ROOT).as_posix()} before applying."
        )

    ApplySqlFiles(settings, sql_files)

    missing = MissingRequiredTables(settings)
    if missing:
        raise DbToolError(
            "schema check failed after apply. Missing: " + ", ".join(missing)
        )

    # sql/ encodes the post-migration end state, so a fresh setup lands on that
    # shape directly and never runs the migration runner.
    print(f"Initialized {settings.database} with {len(sql_files)} SQL file(s).")
    return 0


def CommandUpdate(args: argparse.Namespace) -> int:
    settings = LoadDatabaseSettings()
    if not DatabaseExists(settings):
        raise DbToolError(f"{settings.database} does not exist. Run setup first.")

    table_count = CountTables(settings)
    if table_count > 0 and not args.force:
        raise DbToolError(
            f"{settings.database} already has {table_count} table(s). "
            "Use --force to reapply SQL files that may drop tables."
        )

    if getattr(args, "backup", False) and table_count > 0:
        backup_path = RunBackup(settings)
        print(
            f"Backed up {settings.database} to "
            f"{backup_path.relative_to(REPO_ROOT).as_posix()} before applying."
        )

    sql_files = AllSqlFiles()
    ValidateRefreshTableProtection(sql_files)
    RunAllMigrations(settings)
    ApplySqlFiles(settings, sql_files, preserve_player_data=True)
    print(f"Applied {len(sql_files)} SQL file(s) to {settings.database}.")
    RunAllMigrations(settings)
    return 0


def CommandMigrate(args: argparse.Namespace) -> int:
    settings = LoadDatabaseSettings()
    if not DatabaseExists(settings):
        raise DbToolError(f"{settings.database} does not exist. Run setup first.")

    RunAllMigrations(settings)
    return 0


def CommandBackup(args: argparse.Namespace) -> int:
    settings = LoadDatabaseSettings()
    dump_file = RunBackup(settings)
    dump_path = dump_file.relative_to(REPO_ROOT).as_posix()
    print("")
    print("backup written:")
    print(f"    {dump_path}")
    print("")
    print("restore it with:")
    print(f"    python tools/dbtool.py restore {dump_path}")
    return 0


def IsInsertStatement(statement: str) -> bool:
    return statement.lstrip().upper().startswith("INSERT")


def IsDropTableStatement(statement: str) -> bool:
    return statement.lstrip().upper().startswith("DROP TABLE")


def FileIsContentSeed(statements: Sequence[str]) -> bool:
    return any(IsInsertStatement(statement) for statement in statements)


def StatementsForRefresh(statements: Sequence[str]) -> tuple[bool, list[str]]:
    # Refresh drops/reseeds INSERT-bearing content and preserves no-INSERT tables.
    if FileIsContentSeed(statements):
        return True, list(statements)
    return False, [
        statement for statement in statements if not IsDropTableStatement(statement)
    ]


def ExtractSeedTableName(statements: Sequence[str]) -> str | None:
    for statement in statements:
        match = CREATE_TABLE_RE.match(statement.strip())
        if match:
            return match.group(1)
    return None


def ValidateLuaCatalogSqlAuthority(sql_file: Path, statements: Sequence[str]) -> None:
    # Ignore string values; inspect every identifier, including rename destinations.
    identifier = re.compile(
        r"`([^`]+)`|'(?:''|\\.|[^'])*'|\"(?:\"\"|\\.|[^\"])*\"|"
        r"([A-Za-z_][A-Za-z0-9_]*)"
    )
    for statement in statements:
        for match in identifier.finditer(statement):
            table = (match.group(1) or match.group(2) or "").lower()
            if table in LUA_SHOP_STOCK_TABLES:
                raise DbToolError(
                    f"{sql_file.name}: {table} is Lua shop stock; SQL seed is unsupported"
                )
            if table in LUA_GATHERING_TABLES:
                raise DbToolError(
                    f"{sql_file.name}: {table} is a Lua gathering catalog; SQL seed is unsupported"
                )
            if table in LUA_FISHING_TABLES:
                raise DbToolError(
                    f"{sql_file.name}: {table} is a Lua fishing catalog; SQL seed is unsupported"
                )


def ValidateRefreshTableProtection(sql_files: Sequence[Path]) -> None:
    # Refuse refresh when protected/unseeded lists disagree with INSERT presence.
    for sql_file in sql_files:
        statements = SplitSqlStatements(sql_file.read_text(encoding="utf-8"))
        ValidateLuaCatalogSqlAuthority(sql_file, statements)
        table_name = ExtractSeedTableName(statements)
        if table_name is None:
            continue

        is_protected = table_name in PROTECTED_SEED_TABLES
        is_unseeded_content = table_name in UNSEEDED_CONTENT_TABLES
        has_insert = FileIsContentSeed(statements)

        if is_unseeded_content and has_insert:
            raise DbToolError(
                f"{sql_file.name}: '{table_name}' is listed in "
                "UNSEEDED_CONTENT_TABLES but its seed file now has INSERT "
                "rows; remove it from UNSEEDED_CONTENT_TABLES in "
                "tools/dbtool.py"
            )

        if is_protected and has_insert:
            raise DbToolError(
                f"{sql_file.name}: '{table_name}' is in PROTECTED_SEED_TABLES "
                "but its seed file contains INSERT rows (protected-list says "
                "keep, no-INSERT heuristic says content); refusing to refresh"
            )

        if not is_protected and not has_insert and not is_unseeded_content:
            raise DbToolError(
                f"{sql_file.name}: '{table_name}' is not in "
                "PROTECTED_SEED_TABLES or UNSEEDED_CONTENT_TABLES but its "
                "seed file has no INSERT rows (protected-list says content, "
                "no-INSERT heuristic says keep); refusing to refresh"
            )


def RefreshDatabase(settings: DatabaseSettings) -> tuple[int, int]:
    # Refresh only base sql/; deployment modules are opt-in.
    sql_files = FindSqlFiles()
    ValidateRefreshTableProtection(sql_files)

    mariadb = ImportMariaDb()
    connection = Connect(settings, settings.database)
    content_count = 0
    structure_count = 0
    try:
        cursor = connection.cursor()
        # Disable FK checks only for content reseed; the migration connection
        # starts with checks enabled.
        cursor.execute("SET SESSION foreign_key_checks = 0")
        for sql_file in sql_files:
            statements = SplitSqlStatements(sql_file.read_text(encoding="utf-8"))
            relative = sql_file.relative_to(REPO_ROOT).as_posix()
            is_content, to_run = StatementsForRefresh(statements)

            if is_content:
                print(f"Refreshing content {relative}")
                content_count += 1
            else:
                print(f"Ensuring structure {relative}")
                structure_count += 1

            for statement in to_run:
                try:
                    cursor.execute(statement)
                except mariadb.Error as exc:
                    raise DbToolError(f"{sql_file.name}: {exc}") from exc
    finally:
        connection.close()

    return content_count, structure_count


def ReconcileDatabase(settings: DatabaseSettings) -> None:
    """Bring an existing database to the shape of the current sql/ tree.

    Migrations run before the tree is applied: a rename migration has to move
    the old table before ``CREATE TABLE IF NOT EXISTS`` (or a content reseed)
    creates an empty table under the new name beside it. They run again after,
    for a migration whose preconditions are only met once the tree has
    created a table or seeded rows. Both passes are no-ops on the target shape.
    """
    print("Running migrations before applying the SQL tree.")
    RunAllMigrations(settings)
    content_count, structure_count = RefreshDatabase(settings)
    print(
        f"Refreshed {content_count} content file(s) and ensured "
        f"{structure_count} structure file(s) in {settings.database}."
    )
    print("Running migrations after applying the SQL tree.")
    RunAllMigrations(settings)
    missing = MissingRequiredTables(settings)
    if missing:
        raise DbToolError(
            "schema check failed after refresh. Missing: " + ", ".join(missing)
        )


def CommandRefresh(args: argparse.Namespace) -> int:
    settings = LoadDatabaseSettings()
    if not DatabaseExists(settings):
        raise DbToolError(
            f"{settings.database} does not exist; run setup or restore before refresh."
        )

    PrintRefreshScope()
    ReconcileDatabase(settings)
    return 0


def ResolveSeedFiles(names: Sequence[str], sql_dir: Path = SQL_DIR) -> list[Path]:
    files: list[Path] = []
    for name in names:
        ValidateIdentifier(name, "seed table")
        if name.lower() in LUA_SHOP_STOCK_TABLES:
            raise DbToolError(f"{name} is Lua shop stock; SQL reseed is unsupported")
        if name.lower() in LUA_GATHERING_TABLES:
            raise DbToolError(
                f"{name} is a Lua gathering catalog; SQL reseed is unsupported"
            )
        if name.lower() in LUA_FISHING_TABLES:
            raise DbToolError(
                f"{name} is a Lua fishing catalog; SQL reseed is unsupported"
            )
        if name in PROTECTED_SEED_TABLES:
            raise DbToolError(
                f"{name} is protected (would wipe character/account data)"
            )

        path = sql_dir / f"{name}.sql"
        if not path.is_file():
            raise DbToolError(f"missing SQL file: {path}")

        files.append(path)

    return files


def CommandReseed(args: argparse.Namespace) -> int:
    settings = LoadDatabaseSettings()
    files = ResolveSeedFiles(args.tables)
    print(
        f"Applying {len(files)} file(s) to "
        f"{settings.database}@{settings.host}:{settings.port}"
    )
    ApplySqlFiles(settings, files)
    print("Done.")
    return 0


def CommandReset(args: argparse.Namespace) -> int:
    settings = LoadDatabaseSettings()
    print(
        f"This will DROP DATABASE {settings.database} and re-apply the full SQL tree."
    )
    print("All accounts and characters will be lost.")
    print(
        "Stop the bahamut_auth/bahamut_lobby/bahamut_world/bahamut_map services "
        "first; dbtool does not manage processes here."
    )
    ConfirmOrRaise("Continue?", getattr(args, "yes", False))

    if not args.no_backup and DatabaseExists(settings):
        backup_path = RunBackup(settings)
        print(
            f"Backed up {settings.database} to "
            f"{backup_path.relative_to(REPO_ROOT).as_posix()} before reset."
        )

    connection = Connect(settings)
    try:
        cursor = connection.cursor()
        cursor.execute(f"DROP DATABASE IF EXISTS {QuoteIdentifier(settings.database)}")
    finally:
        connection.close()

    CreateDatabase(settings)
    sql_files = AllSqlFiles()
    ApplySqlFiles(settings, sql_files)

    missing = MissingRequiredTables(settings)
    if missing:
        raise DbToolError(
            "schema check failed after reset. Missing: " + ", ".join(missing)
        )

    # sql/ already encodes the post-migration end-state, so the drop-and-
    # reseed above lands on that shape directly; reset never runs the
    # migration runner.
    print(f"Reset {settings.database} and reseeded {len(sql_files)} SQL file(s).")
    return 0


def FindLoadTool() -> str | None:
    for candidate in LOAD_TOOL_CANDIDATES:
        resolved = shutil.which(candidate)
        if resolved:
            return resolved
    return None


def CommandRestore(args: argparse.Namespace) -> int:
    settings = LoadDatabaseSettings()
    dump_file = Path(args.path)

    with OpenDumpFile(dump_file) as dump_handle:
        # Nothing below touches the database until the dump has passed this check.
        ValidateDump(dump_handle, dump_file)

        load_tool = FindLoadTool()
        if load_tool is None:
            raise DbToolError(
                "no database client tool found on PATH (looked for: "
                + ", ".join(LOAD_TOOL_CANDIDATES)
                + "). Install the MariaDB client tools or add them to PATH."
            )

        print(f"Restoring from: {dump_file}")
        if args.raw:
            print("migrations: disabled (raw restore)")
        else:
            print("migrations: run before and after the additive content refresh")
        print(
            f"This OVERWRITES {settings.database} with the backup "
            "(current data is replaced)."
        )
        print(
            "Stop the bahamut_auth/bahamut_lobby/bahamut_world/bahamut_map services "
            "first; a running service would save stale state over the restored rows."
        )
        ConfirmOrRaise("Continue?", getattr(args, "yes", False))

        connection = Connect(settings)
        try:
            cursor = connection.cursor()
            cursor.execute(
                f"DROP DATABASE IF EXISTS {QuoteIdentifier(settings.database)}"
            )
        finally:
            connection.close()
        CreateDatabase(settings)

        command = [
            load_tool,
            "--host",
            settings.host,
            "--port",
            str(settings.port),
            "--user",
            settings.login,
            settings.database,
        ]
        environment = dict(os.environ)
        if settings.password:
            environment["MYSQL_PWD"] = settings.password

        try:
            subprocess.run(
                command,
                stdin=dump_handle,
                env=environment,
                check=True,
                capture_output=True,
            )
        except OSError as exc:
            raise DbToolError(f"failed to launch {load_tool}: {exc}") from exc
        except subprocess.CalledProcessError as exc:
            detail = (exc.stderr or b"").decode(
                "utf-8", errors="replace"
            ).strip() or f"exit code {exc.returncode}"
            raise DbToolError(f"restore failed: {detail}") from exc

    print(f"Loaded {dump_file.name} into {settings.database}.")

    if not args.raw:
        ReconcileDatabase(settings)

    print("")
    print("import complete.")
    return 0


def BuildKillCommand(name: str) -> list[str]:
    # Exact image-name match only. A 'bahamut*' wildcard or substring match
    # would also hit bahamut-launcher-shell.exe, the client launcher GUI,
    # which must never be touched here.
    if os.name == "nt":
        return ["taskkill", "/F", "/IM", f"{name}.exe"]
    return ["pkill", "-x", name]


def KillStrayServices(service_names: Sequence[str] = SERVICE_NAMES) -> None:
    for name in service_names:
        subprocess.run(BuildKillCommand(name), capture_output=True)


READINESS_MARKERS = {
    "bahamut_auth": "auth: listening on",
    "bahamut_lobby": "lobby listener ready:",
    "bahamut_world": "world listener ready:",
    "bahamut_map": "map-server is ready to work",
}
READINESS_TIMEOUT_SEC = 30
CANONICAL_LOG_PATTERN = "[%m/%d/%C %H:%M:%S:%e][%n][%l] %v (%!:%#)"
LAUNCH_CLEANUP_TIMEOUT_SEC = 5


def LaunchEndpoints(
    selected_services: Sequence[str],
) -> dict[str, tuple[tuple[str, int], ...]]:
    # Read only literal listener settings; do not execute Lua configuration.
    keys = {
        "AUTH_BIND_HOST",
        "AUTH_BIND_PORT",
        "LOBBY_BIND_HOST",
        "LOBBY_BIND_PORT",
        "WORLD_BIND_HOST",
        "WORLD_BIND_PORT",
        "ZMQ_IP",
        "ZMQ_PORT",
        "ENABLE_HTTP",
        "HTTP_HOST",
        "HTTP_PORT",
    }
    values: dict[str, str] = {}
    for path in (
        REPO_ROOT / "settings/default/network.lua",
        REPO_ROOT / "settings/network.lua",
    ):
        if not path.is_file():
            if path.parent.name == "default":
                raise DbToolError(f"required launch settings file is missing: {path}")
            continue
        text = StripLuaLineComments(path.read_text(encoding="utf-8"))
        assignments = re.finditer(r"\b(" + "|".join(sorted(keys)) + r")\s*=\s*", text)
        for assignment in assignments:
            literal = re.match(
                r"""('(?:[^'\\]|\\.)*'|"(?:[^"\\]|\\.)*"|[0-9]+|true|false)\s*(?=,|\}|$)""",
                text[assignment.end() :],
                re.MULTILINE,
            )
            if literal is None:
                raise DbToolError(
                    f"cannot inspect non-literal launch setting {assignment[1]} in {path}"
                )
            value = literal[1]
            if value.startswith(("'", '"')):
                try:
                    value = ast.literal_eval(value)
                except (ValueError, SyntaxError) as error:
                    raise DbToolError(
                        f"cannot inspect literal launch setting {assignment[1]} in {path}"
                    ) from error
                if not isinstance(value, str):
                    raise DbToolError(
                        f"launch setting {assignment[1]} must be a string in {path}"
                    )
            values[assignment[1]] = value
    for key in keys:
        raw = os.environ.get(f"BAHAMUT_NETWORK_{key}")
        if raw is not None:
            values[key] = raw

    def endpoint(
        host_key: str, port_key: str, bind_override: bool = True
    ) -> tuple[str, int]:
        host = (
            os.environ.get("BAHAMUT_BIND_HOST") if bind_override else None
        ) or values.get(host_key)
        raw_port = values.get(port_key, "").strip()
        if (
            not host
            or not re.fullmatch(r"[0-9]+", raw_port)
            or not 1 <= int(raw_port) <= 65535
        ):
            raise DbToolError(
                f"invalid or missing launch endpoint: {host_key}/{port_key}"
            )
        return (
            "127.0.0.1" if host == "0.0.0.0" else "::1" if host == "::" else host,
            int(raw_port),
        )

    endpoints = {
        "bahamut_auth": (endpoint("AUTH_BIND_HOST", "AUTH_BIND_PORT"),),
        "bahamut_lobby": (endpoint("LOBBY_BIND_HOST", "LOBBY_BIND_PORT"),),
        "bahamut_world": (
            endpoint("WORLD_BIND_HOST", "WORLD_BIND_PORT"),
            endpoint("ZMQ_IP", "ZMQ_PORT", False),
        ),
        "bahamut_map": (),
    }
    http_value = values.get("ENABLE_HTTP", "false").strip()
    try:
        http_enabled = float(http_value) != 0.0
    except ValueError:
        http_enabled = http_value not in ("", "false", "0")
    if http_enabled:
        endpoints["bahamut_world"] += (endpoint("HTTP_HOST", "HTTP_PORT", False),)
    return {name: endpoints[name] for name in selected_services}


def InspectLaunchState(
    service_executables: Sequence[tuple[str, Path]],
) -> tuple[list[tuple[str, int, str]], set[int]]:
    """Read service path identities and listening ports without replacing processes."""
    names = {
        path.name.casefold() if os.name == "nt" else path.name: name
        for name, path in service_executables
    }
    kwargs = {"capture_output": True, "text": True, "timeout": 5, "check": True}
    try:
        if os.name == "nt":
            filters = " OR ".join(f"Name='{name}'" for name in names)
            script = (
                "$ErrorActionPreference='Stop'; "
                f'$services=@(Get-CimInstance Win32_Process -Filter "{filters}" '
                "| Select-Object Name,ProcessId,ExecutablePath); "
                "$ports=@(Get-NetTCPConnection -State Listen | Select-Object -ExpandProperty LocalPort); "
                "@{services=$services; ports=$ports} | ConvertTo-Json -Compress"
            )
            result = subprocess.run(
                ["powershell", "-NoProfile", "-NonInteractive", "-Command", script],
                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
                **kwargs,
            )
            state = json.loads(result.stdout)
            processes = [
                (
                    names[record["Name"].casefold()],
                    int(record["ProcessId"]),
                    record.get("ExecutablePath") or "path unavailable",
                )
                for record in state["services"]
                if record["Name"].casefold() in names
            ]
            return processes, {int(port) for port in state["ports"]}
        result = subprocess.run(["ps", "-axo", "pid=,comm="], **kwargs)
        processes = []
        for line in result.stdout.splitlines():
            pid, _, command = line.strip().partition(" ")
            command = command.strip()
            if Path(command).name in names:
                path = Path(f"/proc/{pid}/exe")
                executable = str(path.resolve()) if path.exists() else command
                processes.append((names[Path(command).name], int(pid), executable))
        result = subprocess.run(["ss", "-H", "-ltn"], **kwargs)
        ports = {
            int(line.split()[3].rsplit(":", 1)[1])
            for line in result.stdout.splitlines()
        }
        return processes, ports
    except (
        OSError,
        subprocess.SubprocessError,
        ValueError,
        KeyError,
        TypeError,
        IndexError,
    ) as error:
        raise DbToolError(
            "cannot inspect service processes/listening ports; no services started"
        ) from error


def LaunchArtifactIdentity(executable: Path) -> tuple[str, str, str]:
    version_path = REPO_ROOT / "build/src/common/version.cpp"
    try:
        source = version_path.read_text(encoding="utf-8")
        values = []
        for function in ("ProjectVersion", "ProjectCommitDate"):
            match = re.search(
                rf"\b{function}\(\)\s*\{{\s*return\s+(\"(?:[^\"\\]|\\.)*\")\s*;", source
            )
            if match is None:
                raise DbToolError(
                    f"generated artifact identity is missing {function}: {version_path}"
                )
            values.append(json.loads(match[1]))
        artifact = executable.read_bytes()
        if not all(value.encode("utf-8") + b"\0" in artifact for value in values):
            raise DbToolError(
                f"selected artifact does not contain the generated build identity: {executable}; rebuild its configuration"
            )
        return values[0], values[1], hashlib.sha256(artifact).hexdigest()
    except (OSError, ValueError) as error:
        raise DbToolError(
            f"cannot read selected artifact/build identity: {executable}; {version_path}"
        ) from error


def AuthLaunchHealthy(endpoint: tuple[str, int]) -> bool:
    connection = http.client.HTTPConnection(*endpoint, timeout=0.5)
    try:
        connection.request("GET", "/healthz")
        response = connection.getresponse()
        return response.status == 200 and json.loads(response.read(1024)) == {
            "status": "ok"
        }
    except (OSError, http.client.HTTPException, ValueError):
        return False
    finally:
        connection.close()


def CheckLaunchChildren(launched: Sequence[tuple[str, subprocess.Popen]]) -> None:
    for name, child in launched:
        code = child.poll()
        if code is not None:
            raise DbToolError(
                f"{name} exited before launch readiness (exit {code}, pid {child.pid})"
            )


def WaitLaunchReady(
    launched: Sequence[tuple[str, subprocess.Popen]],
    boundaries: Mapping[str, LaunchLogBoundary],
    identities: Mapping[str, tuple[str, str, str]],
    endpoints: Mapping[str, tuple[tuple[str, int], ...]],
) -> None:
    deadline = time.monotonic() + READINESS_TIMEOUT_SEC
    pending = [name for name, _child in launched]
    while True:
        CheckLaunchChildren(launched)
        pending = []
        for name, _child in launched:
            log_path = ServiceLogPath(REPO_ROOT / "logs", name)
            lines, banner = ReadLogRegion(log_path, boundaries[name])
            token = name.removeprefix("bahamut_")
            prefix = re.compile(rf"^\[[^\]]+\]\[{re.escape(token)}\]\[info\] ")
            messages = [prefix.sub("", line) for line in lines if prefix.match(line)]
            version, date, _sha256 = identities[name]
            sha_lines = [line for line in messages if line.startswith("SHA: ")]
            if sha_lines and not all(
                line.startswith(f"SHA: {version} ({date})") for line in sha_lines
            ):
                raise DbToolError(
                    f"{name} startup identity differs from its selected artifact: {log_path}"
                )
            ready = (
                banner
                and bool(sha_lines)
                and any(READINESS_MARKERS[name] in line for line in messages)
            )
            if name == "bahamut_map":
                ready = ready and any(
                    line.startswith("listener: production runtime composed")
                    for line in messages
                )
            if ready:
                ready = all(
                    port_listening(port, host) for host, port in endpoints[name]
                )
            if ready and name == "bahamut_auth":
                ready = AuthLaunchHealthy(endpoints[name][0])
            if not ready:
                pending.append(name)
        CheckLaunchChildren(launched)
        if not pending:
            return
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise DbToolError(
                f"launch readiness timed out after {READINESS_TIMEOUT_SEC}s: {', '.join(pending)}"
            )
        time.sleep(min(0.5, remaining))


def StopLaunchChildren(launched: Sequence[tuple[str, subprocess.Popen]]) -> list[str]:
    # Popen retains the exact child handle; names and occupied ports confer no ownership.
    remaining = []
    failures = []
    for name, child in reversed(launched):
        if child.poll() is not None:
            continue
        remaining.append((name, child))
        try:
            child.terminate()
        except OSError as error:
            failures.append(
                f"{name} pid {child.pid}: terminate failed ({type(error).__name__})"
            )
    deadline = time.monotonic() + LAUNCH_CLEANUP_TIMEOUT_SEC
    forced = []
    for name, child in remaining:
        try:
            child.wait(timeout=max(0, deadline - time.monotonic()))
        except subprocess.TimeoutExpired:
            forced.append((name, child))
            try:
                child.kill()
            except OSError as error:
                failures.append(
                    f"{name} pid {child.pid}: kill failed ({type(error).__name__})"
                )
        except OSError as error:
            failures.append(
                f"{name} pid {child.pid}: wait failed ({type(error).__name__})"
            )
    deadline = time.monotonic() + LAUNCH_CLEANUP_TIMEOUT_SEC
    for name, child in forced:
        try:
            child.wait(timeout=max(0, deadline - time.monotonic()))
        except (OSError, subprocess.TimeoutExpired) as error:
            failures.append(
                f"{name} pid {child.pid}: cleanup incomplete ({type(error).__name__})"
            )
    return failures


def port_listening(port: int, host: str = "127.0.0.1", timeout: float = 0.5) -> bool:
    try:
        with socket.create_connection((host, port), timeout=timeout):
            return True
    except OSError:
        return False


def CommandLaunch(args: argparse.Namespace) -> int:
    bin_dir = REPO_ROOT / "build/bin" / args.config
    if not bin_dir.is_dir():
        bin_dir = REPO_ROOT / "build/bin"
    log_dir = REPO_ROOT / "logs"
    selected = [
        name
        for name in SERVICE_NAMES
        if not (name == "bahamut_map" and getattr(args, "no_map", False))
    ]
    executables = [
        (name, bin_dir / (f"{name}.exe" if os.name == "nt" else name))
        for name in selected
    ]
    print(f"launch configuration: {args.config}; artifacts: {bin_dir}")
    for name, path in executables:
        print(f"  {name}: {path}; log: {ServiceLogPath(log_dir, name)}")
    missing = [(name, path) for name, path in executables if not path.is_file()]
    if missing:
        raise DbToolError(
            "required service binary is missing: "
            + ", ".join(f"{name} ({path})" for name, path in missing)
        )
    endpoints = LaunchEndpoints(selected)
    identities = {name: LaunchArtifactIdentity(path) for name, path in executables}
    processes, ports = InspectLaunchState(executables)
    occupied = sorted(
        {
            port
            for endpoints_for_service in endpoints.values()
            for _host, port in endpoints_for_service
        }
        & ports
    )
    if processes or occupied:
        details = [f"{name} pid {pid} ({path})" for name, pid, path in processes]
        details.extend(
            f"occupied port {port} (ownership not established)" for port in occupied
        )
        raise DbToolError("launch refused before spawn: " + "; ".join(details))
    for name in selected:
        version, date, sha256 = identities[name]
        print(
            f"  {name}: built {version} ({date}); artifact sha256 {sha256}; endpoints {endpoints[name]}"
        )
    boundaries = {
        name: SnapshotLaunchLog(ServiceLogPath(log_dir, name)) for name in selected
    }
    environment = dict(os.environ)
    environment.update(
        BAHAMUT_JSON_ENABLED="0",
        BAHAMUT_PATTERN=CANONICAL_LOG_PATTERN,
        BAHAMUT_LOG_INFO="1",
    )
    for key, enabled in (
        ("BAHAMUT_DEBUG_LUA", getattr(args, "lua_diag", False)),
        ("BAHAMUT_DEBUG_PACKETS", getattr(args, "full_hex", False)),
        ("BAHAMUT_DEBUG_IPC", getattr(args, "full_hex", False)),
    ):
        if enabled:
            environment[key] = "1"
        else:
            environment.pop(key, None)
    launched: list[tuple[str, subprocess.Popen]] = []
    spawning = ""
    try:
        for name, path in executables:
            spawning = name
            CheckLaunchChildren(launched)
            if hashlib.sha256(path.read_bytes()).hexdigest() != identities[name][2]:
                raise DbToolError(f"selected artifact changed after preflight: {path}")
            kwargs = (
                {"creationflags": getattr(subprocess, "CREATE_NO_WINDOW", 0)}
                if os.name == "nt"
                else {}
            )
            child = subprocess.Popen(
                [str(path)],
                cwd=REPO_ROOT,
                env=environment,
                **kwargs,
            )
            launched.append((name, child))
            print(f"starting {name} pid {child.pid} -> {ServiceLogPath(log_dir, name)}")
        spawning = "readiness"
        WaitLaunchReady(launched, boundaries, identities, endpoints)
    except (OSError, DbToolError, KeyboardInterrupt) as error:
        cleanup = StopLaunchChildren(launched)
        started = (
            ", ".join(f"{name} pid {child.pid}" for name, child in launched) or "none"
        )
        details = "; ".join(cleanup) if cleanup else "owned children stopped"
        raise DbToolError(
            f"launch failed in {spawning}; config {args.config}; artifacts {bin_dir}; logs {log_dir}; {error}; started: {started}; {details}"
        ) from error
    print("selected services ready; processes remain running:")
    for name, child in launched:
        print(f"  {name} pid {child.pid}: {ServiceLogPath(log_dir, name)}")
    print(
        "Readiness covers startup/health/listeners, not player login. See docs/operations/live-stack.md."
    )
    return 0


def CreateAccount(username: str, password: str) -> int:
    ValidateUsername(username)
    ValidatePassword(password)
    password_hash = HashPassword(password)
    settings = LoadDatabaseSettings()
    account_id = InsertAccountRow(settings, username, password_hash)
    print(f"Created account '{username}' with id {account_id}.")
    return 0


def ReadAccountPassword(password_stdin: bool) -> str:
    if password_stdin:
        password = sys.stdin.readline()
        if not password:
            raise DbToolError("no password supplied on stdin")
        return password.rstrip("\r\n")
    if not sys.stdin.isatty():
        raise DbToolError(
            "password prompt requires interactive stdin; pass --password-stdin"
        )
    return getpass.getpass("Password: ")


def CommandCreateAccount(args: argparse.Namespace) -> int:
    ValidateUsername(args.username)
    password = ReadAccountPassword(args.password_stdin)
    return CreateAccount(args.username, password)


def CommandBanAccount(args: argparse.Namespace) -> int:
    settings = LoadDatabaseSettings()
    account_id = LookupAccountId(settings, args.username)
    InsertBanRow(settings, account_id, args.comment)
    print(f"Banned account '{args.username}' (id {account_id}).")
    return 0


def CommandUnbanAccount(args: argparse.Namespace) -> int:
    settings = LoadDatabaseSettings()
    account_id = LookupAccountId(settings, args.username)
    affected = DeleteBanRow(settings, account_id)
    if affected == 0:
        print(f"Account '{args.username}' was not banned.")
    else:
        print(f"Unbanned account '{args.username}' (id {account_id}).")
    return 0


def CommandListAccounts(args: argparse.Namespace) -> int:
    settings = LoadDatabaseSettings()
    rows = SelectAccountSummaries(settings)
    print(f"{'id':>6}  {'username':<32}  {'created_at':<19}  {'status':>6}  ban_until")
    for row in rows:
        account_id, username, created_at, status, ban_until = row
        ban_state = (
            ban_until.strftime("%Y-%m-%d %H:%M:%S") if ban_until is not None else "-"
        )
        created = created_at.strftime("%Y-%m-%d %H:%M:%S")
        print(
            f"{account_id:>6}  {username:<32}  {created:<19}  {status:>6}  {ban_state}"
        )
    print(f"{len(rows)} account(s).")
    return 0


def BuildAdminResetLockoutRequest(api_base: str, username: str) -> tuple[str, bytes]:
    url = api_base.rstrip("/") + ADMIN_RESET_LOCKOUT_PATH
    body = json.dumps({"username": username}).encode("utf-8")
    return url, body


def PostAdminResetLockout(api_base: str, username: str) -> tuple[bool, str]:
    url, body = BuildAdminResetLockoutRequest(api_base, username)
    request = urllib.request.Request(
        url,
        data=body,
        method="POST",
        headers={"Content-Type": "application/json"},
    )
    try:
        with urllib.request.urlopen(request, timeout=5) as response:
            response_body = response.read().decode("utf-8", errors="replace")
            if response.status == 200:
                return True, response_body
            return False, f"HTTP {response.status}: {response_body}"
    except urllib.error.HTTPError as exc:
        detail = (
            exc.read().decode("utf-8", errors="replace")
            if hasattr(exc, "read")
            else str(exc)
        )
        return False, f"HTTP {exc.code}: {detail}"
    except urllib.error.URLError as exc:
        return False, f"connection failed: {exc.reason}"
    except (OSError, ValueError) as exc:
        return False, f"request error: {exc}"


def CommandResetLockout(args: argparse.Namespace) -> int:
    settings = LoadDatabaseSettings()
    account_id = LookupAccountId(settings, args.username)

    api_base = getattr(args, "api_base", None) or DEFAULT_AUTH_API_BASE
    ok, detail = PostAdminResetLockout(api_base, args.username)
    if ok:
        print(
            f"Lockout cleared for '{args.username}' (id {account_id}) via {api_base}."
        )
        return 0

    print(
        f"Lockout reset for '{args.username}' (id {account_id}) is advisory: "
        f"auth server at {api_base} unreachable ({detail}). "
        "Restart the auth server or hit the admin endpoint when it is running."
    )
    return 0


def PsQuoteString(value: str) -> str:
    return "'" + value.replace("'", "''") + "'"


def BuildDefenderExclusions(
    repo_root: Path = REPO_ROOT, service_names: Sequence[str] = SERVICE_NAMES
) -> tuple[list[Path], list[str]]:
    paths = [repo_root]
    processes = [f"{name}.exe" for name in service_names]
    return paths, processes


def ProbeLanAddress() -> str | None:
    # A UDP connect() only resolves an outbound route (the OS picks the local
    # interface for that destination); it does not send a packet. Reading the
    # resulting local endpoint yields the LAN-facing address with zero traffic.
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.connect(("10.255.255.255", 1))
            return probe.getsockname()[0]
    except OSError:
        return None


def CommandShowLanIp(args: argparse.Namespace) -> int:
    address = ProbeLanAddress()
    if address is None:
        print("Could not determine a LAN address (no outbound route found).")
        return 1

    print(f"LAN address: {address}")
    print(
        "Point the launcher's server profile at this address, and add a "
        "Windows Firewall inbound rule for the lobby and world bind ports "
        "so LAN clients can reach this machine."
    )
    return 0


def CommandDefenderExclusions(args: argparse.Namespace) -> int:
    if os.name != "nt":
        raise DbToolError("defender-exclusions is only supported on Windows")

    paths, processes = BuildDefenderExclusions()
    print("This adds Windows Defender exclusions for:")
    print("  paths:")
    for path in paths:
        print(f"    {path}")
    print("  processes:")
    for process in processes:
        print(f"    {process}")
    print(
        "Real-time scanning of the repo/build tree slows service startup; "
        "excluding it speeds up build and launch."
    )
    ConfirmOrRaise("Add these Defender exclusions?", getattr(args, "yes", False))

    path_list = ",".join(PsQuoteString(str(path)) for path in paths)
    process_list = ",".join(PsQuoteString(process) for process in processes)
    ps_command = (
        f"Add-MpPreference -ExclusionPath {path_list} -ExclusionProcess {process_list}"
    )

    try:
        result = subprocess.run(
            ["powershell.exe", "-NoProfile", "-Command", ps_command],
            capture_output=True,
            text=True,
        )
    except FileNotFoundError as exc:
        raise DbToolError(f"failed to launch powershell.exe: {exc}") from exc

    if result.returncode != 0:
        detail = (result.stderr or "").strip() or f"exit code {result.returncode}"
        raise DbToolError(
            f"failed to add Defender exclusions: {detail}. "
            "Re-run from an elevated (Administrator) shell."
        )

    print("Defender exclusions added.")
    print(
        "Remove them later with Remove-MpPreference -ExclusionPath/-ExclusionProcess."
    )
    return 0


def BuildParser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="BahamutXIV database tool for the local bahamut.settings.network configuration."
    )
    subparsers = parser.add_subparsers(dest="command", required=True)

    settings_parser = subparsers.add_parser(
        "settings", help="print redacted database settings"
    )
    settings_parser.set_defaults(func=CommandSettings)

    plan_parser = subparsers.add_parser(
        "plan", help="print the SQL files that would be applied"
    )
    plan_parser.set_defaults(func=CommandPlan)

    check_parser = subparsers.add_parser(
        "check",
        help="inspect configuration, schema and pending migrations without writing",
    )
    check_parser.set_defaults(func=CommandCheck)

    setup_parser = subparsers.add_parser(
        "setup",
        help="create the database if needed and apply sql/*.sql and enabled module SQL",
    )
    setup_parser.add_argument(
        "--force",
        action="store_true",
        help="allow reapplying SQL files when the database already has tables",
    )
    setup_parser.add_argument(
        "--backup",
        action="store_true",
        help="write a plain SQL dump under db-backups/ before applying (fails if no dump tool is found)",
    )
    setup_parser.add_argument(
        "--if-empty",
        action="store_true",
        help="succeed without applying when the schema is complete; refuse with remediation when partial",
    )
    setup_parser.set_defaults(func=CommandSetup)

    update_parser = subparsers.add_parser(
        "update",
        help="apply sql/*.sql and enabled module SQL to an existing database; "
        "preserves protected player tables and runs migrations before and after SQL",
    )
    update_parser.add_argument(
        "--force",
        action="store_true",
        help="allow reapplying SQL files when the database already has tables",
    )
    update_parser.add_argument(
        "--backup",
        action="store_true",
        help="write a plain SQL dump under db-backups/ before applying (fails if no dump tool is found)",
    )
    update_parser.set_defaults(func=CommandUpdate)

    backup_parser = subparsers.add_parser(
        "backup", help="write a plain SQL dump of the database under db-backups/"
    )
    backup_parser.set_defaults(func=CommandBackup)

    refresh_parser = subparsers.add_parser(
        "refresh",
        help="reseed SQL content and reconcile migrations while preserving protected player rows",
    )
    refresh_parser.set_defaults(func=CommandRefresh)

    migrate_parser = subparsers.add_parser(
        "migrate",
        help="discover and run tools/migrations/ modules against the "
        "configured database",
    )
    migrate_parser.set_defaults(func=CommandMigrate)

    reseed_parser = subparsers.add_parser(
        "reseed",
        help="reapply specific sql/<table>.sql content files without touching "
        "chara, accounts, or other protected tables",
    )
    reseed_parser.add_argument("tables", nargs="+", metavar="table_basename")
    reseed_parser.set_defaults(func=CommandReseed)

    reset_parser = subparsers.add_parser(
        "reset",
        help="back up, DROP the database, and reseed it from the full sql/ tree; "
        "all accounts and characters are lost",
    )
    reset_parser.add_argument(
        "--yes", action="store_true", help="skip the confirmation prompt"
    )
    reset_parser.add_argument(
        "--no-backup",
        action="store_true",
        help="skip the automatic backup (explicit emergency escape hatch)",
    )
    reset_parser.set_defaults(func=CommandReset)

    restore_parser = subparsers.add_parser(
        "restore",
        help="overwrite the database from a plain SQL dump file",
    )
    restore_parser.add_argument("path", help="a .sql dump file (from backup)")
    restore_parser.add_argument(
        "--raw",
        action="store_true",
        help="restore exactly the dump; skip the additive content refresh",
    )
    restore_parser.add_argument(
        "--yes", action="store_true", help="skip the confirmation prompt"
    )
    restore_parser.set_defaults(func=CommandRestore)

    launch_parser = subparsers.add_parser(
        "launch",
        help="start built local services and check fresh startup readiness",
    )
    launch_parser.add_argument(
        "--config", default="Release", help="build configuration under build/bin/"
    )
    launch_parser.add_argument(
        "--no-map", action="store_true", help="do not start bahamut_map"
    )
    launch_parser.add_argument(
        "--lua-diag",
        action="store_true",
        help="set BAHAMUT_DEBUG_LUA=1 for the services",
    )
    launch_parser.add_argument(
        "--full-hex",
        action="store_true",
        help="set BAHAMUT_DEBUG_PACKETS=1 and BAHAMUT_DEBUG_IPC=1 for the services",
    )
    launch_parser.set_defaults(func=CommandLaunch)

    create_account_parser = subparsers.add_parser(
        "create-account",
        help="create an account with a secure prompt for an Argon2id password",
    )
    create_account_parser.add_argument("username")
    create_account_parser.add_argument(
        "--password-stdin",
        action="store_true",
        help="read the password from stdin for automation",
    )
    create_account_parser.set_defaults(func=CommandCreateAccount)

    ban_account_parser = subparsers.add_parser(
        "ban-account", help="ban an account indefinitely"
    )
    ban_account_parser.add_argument("username")
    ban_account_parser.add_argument("--comment", default=None)
    ban_account_parser.set_defaults(func=CommandBanAccount)

    unban_account_parser = subparsers.add_parser(
        "unban-account", help="lift a ban on an account"
    )
    unban_account_parser.add_argument("username")
    unban_account_parser.set_defaults(func=CommandUnbanAccount)

    list_accounts_parser = subparsers.add_parser(
        "list-accounts", help="list accounts with status and ban info"
    )
    list_accounts_parser.set_defaults(func=CommandListAccounts)

    reset_lockout_parser = subparsers.add_parser(
        "reset-lockout",
        help="reset failed-attempt counters for an account via the auth server admin endpoint",
    )
    reset_lockout_parser.add_argument("username")
    reset_lockout_parser.add_argument(
        "--api-base",
        default=None,
        help=f"auth server base URL (default: {DEFAULT_AUTH_API_BASE})",
    )
    reset_lockout_parser.set_defaults(func=CommandResetLockout)

    defender_exclusions_parser = subparsers.add_parser(
        "defender-exclusions",
        help="add Windows Defender exclusions for the repo and bahamut services",
    )
    defender_exclusions_parser.add_argument(
        "--yes", action="store_true", help="skip the confirmation prompt"
    )
    defender_exclusions_parser.set_defaults(func=CommandDefenderExclusions)

    show_lan_ip_parser = subparsers.add_parser(
        "show-lan-ip",
        help="print this machine's LAN address for launcher/firewall setup",
    )
    show_lan_ip_parser.set_defaults(func=CommandShowLanIp)

    return parser


def Main(argv: Sequence[str] | None = None) -> int:
    parser = BuildParser()
    args = parser.parse_args(argv)

    try:
        exit_code = args.func(args)
    except DbToolError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        exit_code = 1

    return exit_code


if __name__ == "__main__":
    raise SystemExit(Main())
