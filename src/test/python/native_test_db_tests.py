from __future__ import annotations

import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock


sys.dont_write_bytecode = True
REPO_ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO_ROOT))

from tools import database  # noqa: E402
from tools.ci import native_test_db  # noqa: E402


class NativeTestDatabaseTests(unittest.TestCase):
    def setUp(self) -> None:
        temporary = tempfile.TemporaryDirectory(prefix="bahamut-native-db-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.state = self.root / "fixture.json"
        self.github_env = self.root / "environment"
        self.schema = "bahamut_ci_" + "a" * 32
        self.identity = {
            "GITHUB_RUN_ID": "1234",
            "GITHUB_RUN_ATTEMPT": "1",
            "RUNNER_OS": "Linux",
            "BAHAMUT_TEST_SOURCE_SHA": "b" * 40,
            "BAHAMUT_TEST_BUILD_TYPE": "Debug",
        }
        environment = dict(self.identity)
        environment.update(
            GITHUB_ACTIONS="true",
            RUNNER_ENVIRONMENT="github-hosted",
            BAHAMUT_NETWORK_SQL_DATABASE=self.schema,
        )
        self.addCleanup(mock.patch.stopall)
        mock.patch.dict(os.environ, environment).start()
        self.settings = database.DatabaseSettings(
            host="127.0.0.1",
            port=3306,
            login="bahamut_ci",
            password="bahamut_ci",
            database=self.schema,
        )
        mock.patch.object(
            database, "LoadDatabaseSettings", return_value=self.settings
        ).start()
        self.connection = mock.Mock()
        self.cursor = self.connection.cursor.return_value
        self.cursor.fetchone.return_value = ("test-server-version",)
        self.connect = mock.patch.object(
            database, "Connect", return_value=self.connection
        ).start()
        mock.patch.object(
            native_test_db.uuid, "uuid4", return_value=mock.Mock(hex="a" * 32)
        ).start()

    def write_receipt(self, **changes) -> None:
        state = {"context": self.identity, "schema": self.schema, "created": True}
        state.update(changes)
        self.state.write_text(json.dumps(state), encoding="utf-8")

    def test_prepare_and_cleanup_target_the_new_schema(self) -> None:
        native_test_db.prepare(self.state, self.github_env)
        self.assertEqual(json.loads(self.state.read_text())["schema"], self.schema)
        self.assertEqual(
            self.github_env.read_text(), f"BAHAMUT_NETWORK_SQL_DATABASE={self.schema}\n"
        )
        self.cursor.execute.assert_any_call(
            f"CREATE DATABASE `{self.schema}` CHARACTER SET utf8mb4"
        )
        native_test_db.cleanup(self.state)
        self.cursor.execute.assert_any_call(f"DROP DATABASE IF EXISTS `{self.schema}`")
        self.assertFalse(self.state.exists())
        self.assertEqual(self.connection.close.call_count, 2)

    def test_existing_receipt_is_preserved_before_sql(self) -> None:
        self.state.write_text("existing receipt", encoding="utf-8")
        with self.assertRaises(FileExistsError):
            native_test_db.prepare(self.state, self.github_env)
        self.assertEqual(self.state.read_text(), "existing receipt")
        self.connect.assert_not_called()

    def test_create_collision_does_not_drop_an_existing_schema(self) -> None:
        self.cursor.execute.side_effect = database.DbToolError("already exists")
        with self.assertRaises(database.DbToolError):
            native_test_db.prepare(self.state, self.github_env)
        self.assertEqual(self.cursor.execute.call_count, 1)
        self.assertFalse(self.state.exists())
        self.assertFalse(self.github_env.exists())
        self.connection.close.assert_called_once()

    def test_export_failure_removes_only_the_created_schema(self) -> None:
        with self.assertRaises(OSError):
            native_test_db.prepare(self.state, self.root)
        self.cursor.execute.assert_any_call(f"DROP DATABASE IF EXISTS `{self.schema}`")
        self.assertFalse(self.state.exists())
        self.connection.close.assert_called_once()

    def test_failed_prepare_retains_cleanup_for_a_confirmed_create(self) -> None:
        self.cursor.execute.side_effect = (
            None,
            database.DbToolError("version unavailable"),
            database.DbToolError("cleanup unavailable"),
        )
        with self.assertRaises(database.DbToolError):
            native_test_db.prepare(self.state, self.github_env)
        self.assertTrue(json.loads(self.state.read_text())["created"])
        self.cursor.execute.side_effect = None
        with mock.patch.dict(
            os.environ, {"BAHAMUT_NETWORK_SQL_DATABASE": "bahamut_test"}
        ):
            native_test_db.cleanup(self.state)
        self.cursor.execute.assert_any_call(f"DROP DATABASE IF EXISTS `{self.schema}`")
        self.assertFalse(self.state.exists())

    def test_cleanup_failure_keeps_the_ownership_receipt(self) -> None:
        self.write_receipt()
        self.cursor.execute.side_effect = database.DbToolError("unavailable")
        with self.assertRaises(database.DbToolError):
            native_test_db.cleanup(self.state)
        self.assertTrue(self.state.exists())
        self.connection.close.assert_called_once()

    def test_cleanup_rejects_another_run_or_schema_before_sql(self) -> None:
        for changes in (
            {"context": {**self.identity, "GITHUB_RUN_ID": "9999"}},
            {"schema": "bahamut"},
            {"schema": "bahamut_ci_" + "c" * 32},
        ):
            with self.subTest(changes=changes):
                self.write_receipt(**changes)
                with self.assertRaises(RuntimeError):
                    native_test_db.cleanup(self.state)
                self.assertTrue(self.state.exists())
        self.connect.assert_not_called()

    def test_cleanup_without_receipt_does_not_connect(self) -> None:
        native_test_db.cleanup(self.state)
        self.connect.assert_not_called()

    def test_readiness_retries_authenticated_connections(self) -> None:
        self.connect.side_effect = [database.DbToolError("starting"), self.connection]
        with mock.patch.object(native_test_db.time, "sleep") as sleep:
            self.assertIs(
                native_test_db.wait_for_database(self.settings), self.connection
            )
        self.assertEqual(self.connect.call_count, 2)
        sleep.assert_called_once_with(1)

    def test_readiness_timeout_fails(self) -> None:
        self.connect.side_effect = database.DbToolError("access denied")
        with mock.patch.object(native_test_db.time, "monotonic", side_effect=(0, 61)):
            with self.assertRaisesRegex(RuntimeError, "did not accept"):
                native_test_db.wait_for_database(self.settings)

    def test_non_hosted_runner_is_rejected_before_sql(self) -> None:
        with mock.patch.dict(os.environ, {"RUNNER_ENVIRONMENT": "self-hosted"}):
            with self.assertRaisesRegex(RuntimeError, "GitHub-hosted"):
                native_test_db.prepare(self.state, self.github_env)
        self.connect.assert_not_called()
        self.assertFalse(self.state.exists())


if __name__ == "__main__":
    unittest.main()
