from __future__ import annotations

import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tools.headless_client import settings
from tools.settings import StripLuaLineComments

sys.dont_write_bytecode = True

DEFAULT_FILE = """
bahamut = bahamut or {}
bahamut.settings = bahamut.settings or {}

bahamut.settings.network =
{
    AUTH_BIND_HOST  = '127.0.0.1',   -- Address the auth API binds to.
    AUTH_BIND_PORT  = 8080,
    LOBBY_BIND_HOST = '127.0.0.1',
    LOBBY_BIND_PORT = 54994,
}
"""


def write_settings(root: Path, relative: str, text: str) -> None:
    path = root / relative
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")


class LuaParseTests(unittest.TestCase):
    def test_commented_out_assignment_is_not_matched(self) -> None:
        text = "-- LOBBY_BIND_PORT = 9999\nLOBBY_BIND_PORT = 1234"
        self.assertEqual(settings.find_number_setting(text, "LOBBY_BIND_PORT"), "1234")

    def test_escaped_quote_does_not_end_the_string(self) -> None:
        text = 'LOBBY_BIND_HOST = "a\\"--b"\nLOBBY_BIND_PORT = 1234'
        self.assertEqual(StripLuaLineComments(text), text)
        self.assertEqual(settings.find_number_setting(text, "LOBBY_BIND_PORT"), "1234")

    def test_escaped_backslash_before_the_closing_quote_ends_the_string(self) -> None:
        text = 'HOST = "a\\\\" -- note\nLOBBY_BIND_PORT = 1234'
        self.assertEqual(
            StripLuaLineComments(text), 'HOST = "a\\\\" \nLOBBY_BIND_PORT = 1234'
        )

    def test_unterminated_quote_resets_at_the_line_end(self) -> None:
        text = "HOST = 'oops\nLOBBY_BIND_PORT = 1234 -- note\n"
        self.assertEqual(
            StripLuaLineComments(text), "HOST = 'oops\nLOBBY_BIND_PORT = 1234 \n"
        )

    def test_line_count_is_preserved(self) -> None:
        text = "A = 1 -- one\n-- two\nB = '--'\n"
        self.assertEqual(StripLuaLineComments(text).count("\n"), text.count("\n"))

    def test_longer_identifier_containing_the_key_does_not_match(self) -> None:
        text = "MY_LOBBY_BIND_PORT = 9999"
        self.assertIsNone(settings.find_number_setting(text, "LOBBY_BIND_PORT"))


class ApplySettingsTextTests(unittest.TestCase):
    def setUp(self) -> None:
        self.target = settings.DialTarget("10.0.0.1", 1)

    def test_missing_namespace_rejects_the_whole_file(self) -> None:
        text = "LOBBY_BIND_HOST = '192.168.1.1'\nLOBBY_BIND_PORT = 5555"
        self.assertIsNone(
            settings.apply_settings_text(
                self.target, text, settings.LOBBY_HOST_KEY, settings.LOBBY_PORT_KEY
            )
        )

    def test_absent_key_leaves_the_prior_value(self) -> None:
        text = f"{settings.NETWORK_NAMESPACE} = {{ LOBBY_BIND_PORT = 5555 }}"
        applied = settings.apply_settings_text(
            self.target, text, settings.LOBBY_HOST_KEY, settings.LOBBY_PORT_KEY
        )
        self.assertEqual(applied, settings.DialTarget("10.0.0.1", 5555))

    def test_out_of_range_port_rejects_the_whole_file(self) -> None:
        text = (
            f"{settings.NETWORK_NAMESPACE} = {{ LOBBY_BIND_HOST = '192.168.1.1',"
            " LOBBY_BIND_PORT = 70000 }"
        )
        self.assertIsNone(
            settings.apply_settings_text(
                self.target, text, settings.LOBBY_HOST_KEY, settings.LOBBY_PORT_KEY
            )
        )


class ResolveDialTargetTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        # A machine-level override would otherwise leak into every case here.
        patcher = mock.patch.dict("os.environ", {}, clear=False)
        patcher.start()
        self.addCleanup(patcher.stop)
        os.environ.pop(settings.BIND_HOST_ENV, None)

    def test_defaults_apply_when_no_settings_files_exist(self) -> None:
        self.assertEqual(
            settings.resolve_lobby_dial_target(self.root),
            settings.DialTarget("127.0.0.1", 54994),
        )
        self.assertEqual(
            settings.resolve_auth_dial_target(self.root),
            settings.DialTarget("127.0.0.1", 8080),
        )

    def test_local_file_overrides_the_default_file(self) -> None:
        write_settings(self.root, settings.DEFAULT_SETTINGS_PATH, DEFAULT_FILE)
        write_settings(
            self.root,
            settings.LOCAL_SETTINGS_PATH,
            f"{settings.NETWORK_NAMESPACE} = {{ LOBBY_BIND_HOST = '10.1.2.3',"
            " LOBBY_BIND_PORT = 6000 }",
        )
        self.assertEqual(
            settings.resolve_lobby_dial_target(self.root),
            settings.DialTarget("10.1.2.3", 6000),
        )

    def test_auth_target_reads_the_auth_keys(self) -> None:
        write_settings(
            self.root,
            settings.DEFAULT_SETTINGS_PATH,
            DEFAULT_FILE.replace("AUTH_BIND_PORT  = 8080", "AUTH_BIND_PORT  = 9090"),
        )
        self.assertEqual(settings.resolve_auth_dial_target(self.root).port, 9090)
        self.assertEqual(settings.resolve_lobby_dial_target(self.root).port, 54994)

    def test_env_overrides_the_host_only(self) -> None:
        write_settings(self.root, settings.DEFAULT_SETTINGS_PATH, DEFAULT_FILE)
        with mock.patch.dict("os.environ", {settings.BIND_HOST_ENV: "10.5.5.5"}):
            self.assertEqual(
                settings.resolve_lobby_dial_target(self.root),
                settings.DialTarget("10.5.5.5", 54994),
            )

    def test_empty_env_value_does_not_override(self) -> None:
        write_settings(self.root, settings.DEFAULT_SETTINGS_PATH, DEFAULT_FILE)
        with mock.patch.dict("os.environ", {settings.BIND_HOST_ENV: ""}):
            self.assertEqual(
                settings.resolve_lobby_dial_target(self.root).host, "127.0.0.1"
            )

    def test_wildcard_bind_host_maps_to_loopback(self) -> None:
        write_settings(
            self.root,
            settings.DEFAULT_SETTINGS_PATH,
            DEFAULT_FILE.replace(
                "LOBBY_BIND_HOST = '127.0.0.1'", "LOBBY_BIND_HOST = '0.0.0.0'"
            ),
        )
        self.assertEqual(
            settings.resolve_lobby_dial_target(self.root).host, "127.0.0.1"
        )

    def test_tracked_default_file_parses_to_the_documented_endpoints(self) -> None:
        # Parses the repo's own settings/default/network.lua (not a fixture), so
        # a change to the tracked defaults the client cannot read fails here.
        repo_root = Path(__file__).resolve().parents[3]
        text = (repo_root / settings.DEFAULT_SETTINGS_PATH).read_text(encoding="utf-8")
        placeholder = settings.DialTarget("0.0.0.0", 1)
        self.assertEqual(
            settings.apply_settings_text(
                placeholder, text, settings.LOBBY_HOST_KEY, settings.LOBBY_PORT_KEY
            ),
            settings.DialTarget("127.0.0.1", 54994),
        )
        self.assertEqual(
            settings.apply_settings_text(
                placeholder, text, settings.AUTH_HOST_KEY, settings.AUTH_PORT_KEY
            ),
            settings.DialTarget("127.0.0.1", 8080),
        )


if __name__ == "__main__":
    unittest.main()
