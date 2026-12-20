"""Resolve headless-client dial targets from repository settings.

Loads built-in defaults, tracked settings, ignored local settings, and the
BAHAMUT_BIND_HOST override (host only), then maps wildcard hosts to loopback.
Reads literal Lua assignments without executing the settings files.
"""

from __future__ import annotations

import os
import re
from dataclasses import dataclass
from pathlib import Path

from tools.settings import StripLuaLineComments

DEFAULT_HOST = "127.0.0.1"
DEFAULT_LOBBY_PORT = 54994
DEFAULT_AUTH_PORT = 8080

WILDCARD_HOST = "0.0.0.0"
BIND_HOST_ENV = "BAHAMUT_BIND_HOST"

NETWORK_NAMESPACE = "bahamut.settings.network"
DEFAULT_SETTINGS_PATH = "settings/default/network.lua"
LOCAL_SETTINGS_PATH = "settings/network.lua"

AUTH_HOST_KEY = "AUTH_BIND_HOST"
AUTH_PORT_KEY = "AUTH_BIND_PORT"
LOBBY_HOST_KEY = "LOBBY_BIND_HOST"
LOBBY_PORT_KEY = "LOBBY_BIND_PORT"

_MAX_PORT = 0xFFFF


@dataclass(frozen=True)
class DialTarget:
    host: str
    port: int


def _find_setting(text: str, key: str, value_group: str) -> str | None:
    # The leading word boundary rejects a longer identifier that merely
    # contains the key (MY_SQL_HOST vs SQL_HOST). The key and '=' share one line.
    pattern = r"\b" + re.escape(key) + r"[ \t]*=[ \t]*" + value_group
    match = re.search(pattern, StripLuaLineComments(text))
    if match is None:
        return None

    return match.group(1)


def find_string_setting(text: str, key: str) -> str | None:
    return _find_setting(text, key, r"['\"]([^'\"]*)['\"]")


def find_number_setting(text: str, key: str) -> str | None:
    return _find_setting(text, key, r"([0-9]+)")


def _parse_port(value: str) -> int | None:
    if not value.isdigit():
        return None

    port = int(value)
    if port == 0 or port > _MAX_PORT:
        return None

    return port


def apply_settings_text(
    target: DialTarget,
    text: str,
    host_key: str,
    port_key: str,
) -> DialTarget | None:
    """Applies host_key/port_key assignments found in settings text.

    Returns None when the text is not a network settings file or carries an
    unusable port; the caller then keeps its prior values wholesale, which is
    what the C++ resolver does with a failed application.
    """
    if NETWORK_NAMESPACE not in text:
        return None

    host = find_string_setting(text, host_key)
    if host is not None:
        target = DialTarget(host, target.port)

    port_text = find_number_setting(text, port_key)
    if port_text is not None:
        port = _parse_port(port_text)
        if port is None:
            return None
        target = DialTarget(target.host, port)

    return target


def apply_host_env_override(target: DialTarget) -> DialTarget:
    host = os.environ.get(BIND_HOST_ENV)
    if host:
        return DialTarget(host, target.port)

    return target


def map_dialable_host(host: str) -> str:
    """A client cannot dial a listener's wildcard bind address."""
    if host == WILDCARD_HOST:
        return DEFAULT_HOST

    return host


def _read_text_if_present(path: Path) -> str | None:
    try:
        return path.read_text(encoding="utf-8")
    except OSError:
        return None


def resolve_dial_target(
    host_key: str,
    port_key: str,
    default_port: int,
    root: str | Path = ".",
) -> DialTarget:
    target = DialTarget(DEFAULT_HOST, default_port)
    root_path = Path(root)

    for relative in (DEFAULT_SETTINGS_PATH, LOCAL_SETTINGS_PATH):
        text = _read_text_if_present(root_path / relative)
        if text is None:
            continue

        applied = apply_settings_text(target, text, host_key, port_key)
        if applied is not None:
            target = applied

    target = apply_host_env_override(target)
    return DialTarget(map_dialable_host(target.host), target.port)


def resolve_lobby_dial_target(root: str | Path = ".") -> DialTarget:
    return resolve_dial_target(LOBBY_HOST_KEY, LOBBY_PORT_KEY, DEFAULT_LOBBY_PORT, root)


def resolve_auth_dial_target(root: str | Path = ".") -> DialTarget:
    return resolve_dial_target(AUTH_HOST_KEY, AUTH_PORT_KEY, DEFAULT_AUTH_PORT, root)
