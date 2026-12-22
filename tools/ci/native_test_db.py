"""Create and remove the dedicated SQL target for a hosted native test job."""

from __future__ import annotations

import argparse
import json
import os
import re
import sys
import time
import uuid
from pathlib import Path

from tools import database


CONTEXT_KEYS = (
    "GITHUB_RUN_ID",
    "GITHUB_RUN_ATTEMPT",
    "RUNNER_OS",
    "BAHAMUT_TEST_SOURCE_SHA",
    "BAHAMUT_TEST_BUILD_TYPE",
)
SCHEMA_PATTERN = re.compile(r"bahamut_ci_[0-9a-f]{32}")


def context() -> dict[str, str]:
    if (
        os.environ.get("GITHUB_ACTIONS") != "true"
        or os.environ.get("RUNNER_ENVIRONMENT") != "github-hosted"
    ):
        raise RuntimeError("native SQL fixtures require a GitHub-hosted runner")
    values = {key: os.environ.get(key, "") for key in CONTEXT_KEYS}
    if (
        not values["GITHUB_RUN_ID"].isdigit()
        or not values["GITHUB_RUN_ATTEMPT"].isdigit()
        or values["RUNNER_OS"] not in {"Windows", "Linux", "macOS"}
        or re.fullmatch(r"[0-9a-f]{40}", values["BAHAMUT_TEST_SOURCE_SHA"]) is None
        or not values["BAHAMUT_TEST_BUILD_TYPE"]
    ):
        raise RuntimeError("native SQL fixture identity is incomplete")
    return values


def fixture_settings() -> database.DatabaseSettings:
    settings = database.LoadDatabaseSettings()
    if (
        settings.host != "127.0.0.1"
        or settings.port != 3306
        or settings.login != "bahamut_ci"
        or settings.password != "bahamut_ci"
    ):
        raise RuntimeError(
            "native SQL fixtures require the job's local MariaDB account"
        )
    return settings


def wait_for_database(settings: database.DatabaseSettings):
    deadline = time.monotonic() + 60
    while True:
        try:
            return database.Connect(settings)
        except database.DbToolError:
            if time.monotonic() >= deadline:
                raise RuntimeError(
                    "MariaDB did not accept the native test account"
                ) from None
            time.sleep(1)


def drop_database(connection, schema: str) -> None:
    cursor = connection.cursor()
    try:
        cursor.execute(f"DROP DATABASE IF EXISTS `{schema}`")
    finally:
        cursor.close()


def prepare(state_path: Path, github_env: Path) -> None:
    identity = context()
    settings = fixture_settings()
    schema = "bahamut_ci_" + uuid.uuid4().hex
    # Reserve the receipt before changing SQL, and never adopt an existing target.
    with state_path.open("x", encoding="utf-8") as receipt:
        json.dump({"context": identity, "schema": schema, "created": False}, receipt)
    connection = None
    created = False
    try:
        connection = wait_for_database(settings)
        cursor = connection.cursor()
        try:
            cursor.execute(f"CREATE DATABASE `{schema}` CHARACTER SET utf8mb4")
            created = True
            state_path.write_text(
                json.dumps({"context": identity, "schema": schema, "created": True}),
                encoding="utf-8",
            )
            cursor.execute("SELECT VERSION()")
            version = cursor.fetchone()[0]
        finally:
            cursor.close()
        with github_env.open("a", encoding="utf-8") as environment:
            environment.write(f"BAHAMUT_NETWORK_SQL_DATABASE={schema}\n")
        print(
            f"native SQL fixture: {identity['RUNNER_OS']} "
            f"{identity['BAHAMUT_TEST_BUILD_TYPE']} "
            f"{identity['BAHAMUT_TEST_SOURCE_SHA']} {schema}; MariaDB {version}"
        )
    except BaseException:
        if created and connection is not None:
            drop_database(connection, schema)
        state_path.unlink()
        raise
    finally:
        if connection is not None:
            connection.close()


def cleanup(state_path: Path) -> None:
    if not state_path.exists():
        return
    identity = context()
    state = json.loads(state_path.read_text(encoding="utf-8"))
    if not isinstance(state, dict):
        raise RuntimeError("refusing to clean up an unowned native SQL fixture")
    schema = state.get("schema", "")
    if (
        state.get("context") != identity
        or not isinstance(schema, str)
        or SCHEMA_PATTERN.fullmatch(schema) is None
        or not isinstance(state.get("created"), bool)
    ):
        raise RuntimeError("refusing to clean up an unowned native SQL fixture")
    settings = fixture_settings()
    configured_schema = os.environ.get("BAHAMUT_NETWORK_SQL_DATABASE", "")
    if configured_schema not in {"bahamut_test", schema}:
        raise RuntimeError(
            "native SQL cleanup target does not match the job environment"
        )
    if state["created"]:
        connection = wait_for_database(settings)
        try:
            drop_database(connection, schema)
        finally:
            connection.close()
    state_path.unlink()
    print(f"native SQL fixture removed: {schema}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("prepare", "cleanup"))
    parser.add_argument("--state", type=Path, required=True)
    arguments = parser.parse_args()
    try:
        if arguments.action == "prepare":
            prepare(arguments.state, Path(os.environ["GITHUB_ENV"]))
        else:
            cleanup(arguments.state)
    except (OSError, ValueError, RuntimeError, database.DbToolError) as error:
        print(f"native SQL fixture: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
