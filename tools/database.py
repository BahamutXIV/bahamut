"""Database settings and connections shared by the tools."""

from __future__ import annotations

import os
import re
from dataclasses import dataclass
from pathlib import Path
from typing import Mapping

from tools.settings import StripLuaLineComments

REPO_ROOT = Path(__file__).resolve().parents[1]

NETWORK_SETTING_KEYS = {
    "SQL_HOST",
    "SQL_PORT",
    "SQL_LOGIN",
    "SQL_PASSWORD",
    "SQL_DATABASE",
}

ENV_TO_SETTING = {
    "BAHAMUT_NETWORK_SQL_HOST": "SQL_HOST",
    "BAHAMUT_NETWORK_SQL_PORT": "SQL_PORT",
    "BAHAMUT_NETWORK_SQL_LOGIN": "SQL_LOGIN",
    "BAHAMUT_NETWORK_SQL_PASSWORD": "SQL_PASSWORD",
    "BAHAMUT_NETWORK_SQL_DATABASE": "SQL_DATABASE",
}

IDENTIFIER_RE = re.compile(r"^[A-Za-z0-9_]+$")
SETTING_RE = re.compile(r"\b(SQL_[A-Z_]+)\s*=\s*(?:'([^']*)'|\"([^\"]*)\"|([0-9]+))")


class DbToolError(Exception):
    pass


@dataclass(frozen=True)
class DatabaseSettings:
    host: str
    port: int
    login: str
    password: str
    database: str


def ParseNetworkSettingsText(text: str, source_name: str) -> dict[str, str]:
    clean_text = StripLuaLineComments(text)
    if "bahamut.settings.network" not in clean_text:
        raise DbToolError(f"{source_name} must define bahamut.settings.network")

    values: dict[str, str] = {}
    for match in SETTING_RE.finditer(clean_text):
        key = match.group(1)
        if key not in NETWORK_SETTING_KEYS:
            continue

        value = match.group(2) or match.group(3) or match.group(4) or ""
        values[key] = value

    return values


def LoadNetworkSettingsFile(path: Path, required: bool) -> dict[str, str]:
    if not path.exists():
        if required:
            raise DbToolError(f"required settings file is missing: {path}")
        return {}

    return ParseNetworkSettingsText(path.read_text(encoding="utf-8"), str(path))


def LoadDatabaseSettings(
    repo_root: Path = REPO_ROOT,
    environ: Mapping[str, str] | None = None,
) -> DatabaseSettings:
    environment = os.environ if environ is None else environ
    default_path = repo_root / "settings" / "default" / "network.lua"
    local_path = repo_root / "settings" / "network.lua"

    values = LoadNetworkSettingsFile(default_path, required=True)
    values.update(LoadNetworkSettingsFile(local_path, required=False))

    for env_key, setting_key in ENV_TO_SETTING.items():
        env_value = environment.get(env_key)
        if env_value is not None:
            values[setting_key] = env_value

    missing = [
        key
        for key in NETWORK_SETTING_KEYS
        if key not in values or (key != "SQL_PASSWORD" and not values.get(key))
    ]
    if missing:
        raise DbToolError("missing network setting(s): " + ", ".join(sorted(missing)))

    try:
        port = int(values["SQL_PORT"])
    except ValueError as exc:
        raise DbToolError("SQL_PORT must be a number") from exc

    if port < 1 or port > 65535:
        raise DbToolError("SQL_PORT must be between 1 and 65535")

    ValidateIdentifier(values["SQL_DATABASE"], "database")

    return DatabaseSettings(
        host=values["SQL_HOST"],
        port=port,
        login=values["SQL_LOGIN"],
        password=values["SQL_PASSWORD"],
        database=values["SQL_DATABASE"],
    )


def ValidateIdentifier(identifier: str, label: str) -> None:
    if not IDENTIFIER_RE.match(identifier):
        raise DbToolError(
            f"{label} name must contain only letters, numbers, and underscores: {identifier}"
        )


def ImportMariaDb():
    try:
        import mariadb
    except ImportError as exc:
        raise DbToolError(
            "Python package 'mariadb' is required. Run: python -m pip install -r tools/requirements.txt"
        ) from exc

    return mariadb


def Connect(settings: DatabaseSettings, database: str | None = None):
    mariadb = ImportMariaDb()
    kwargs = {
        "host": settings.host,
        "port": settings.port,
        "user": settings.login,
        "password": settings.password,
        "autocommit": True,
    }

    if database:
        kwargs["database"] = database

    try:
        return mariadb.connect(**kwargs)
    except mariadb.Error as exc:
        raise DbToolError(f"database connection failed: {exc}") from exc
