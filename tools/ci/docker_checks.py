"""Accept the loaded Docker candidates in an isolated disposable stack."""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
import tarfile
import tempfile
import time
import uuid
from pathlib import Path, PurePosixPath


REPO_ROOT = Path(__file__).resolve().parents[2]
SERVICES = ("auth", "lobby", "world", "map", "tools")
ASSET_DIGEST_COMMAND = (
    "tar --sort=name --mtime=@0 --owner=0 --group=0 --numeric-owner "
    "-cf - settings scripts data modules | sha256sum"
)


def run(arguments: list[str], log: Path | None = None) -> str:
    result = subprocess.run(
        arguments,
        cwd=REPO_ROOT,
        stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
    )
    if log is not None:
        log.write_text(result.stdout, encoding="utf-8")
    if result.returncode:
        if log is None:
            print(result.stdout, file=sys.stderr)
        raise RuntimeError(
            f"{arguments[0]} failed with exit {result.returncode}"
            + (f"; see {log}" if log is not None else "")
        )
    return result.stdout.strip()


def version_commit(description: str) -> str:
    match = re.search(r"(?:^|g)([0-9a-f]{40})$", description)
    if match is None:
        raise RuntimeError("candidate version has no clean full commit identity")
    return match[1]


def require_complete_suite(output: str) -> None:
    native = re.search(
        r"All tests passed\s+\(\d+ assertions? in (\d+) test cases?\)", output
    )
    lua = re.search(r"Collected (\d+) tests in (\d+) suites", output)
    if (
        native is None
        or int(native[1]) == 0
        or lua is None
        or int(lua[1]) == 0
        or int(lua[2]) == 0
    ):
        raise RuntimeError(
            "assembled suite did not execute both native and real-sol2 Lua tests"
        )


def require_no_git_layers(archive_path: Path) -> None:
    with tarfile.open(archive_path) as archive:
        manifest_file = archive.extractfile("manifest.json")
        if manifest_file is None:
            raise RuntimeError("Docker image archive has no manifest")
        manifests = json.load(manifest_file)
        layers = {layer for image in manifests for layer in image["Layers"]}
        if not layers:
            raise RuntimeError("Docker image archive has no layers")
        for layer_name in layers:
            layer_file = archive.extractfile(layer_name)
            if layer_file is None:
                raise RuntimeError("Docker image archive is missing a referenced layer")
            with tarfile.open(fileobj=layer_file) as layer:
                if any(".git" in PurePosixPath(member.name).parts for member in layer):
                    raise RuntimeError("Git metadata was committed to an image layer")


def external_smoke(expected_sha: str, offsets: dict[str, int]) -> None:
    # These are the production scanner/client primitives; service processes are
    # already owned by the caller's isolated image containers.
    from tools import service_log
    from tools.ci import startup_checks

    log_dir = REPO_ROOT / "logs"
    deadline = time.monotonic() + startup_checks.READINESS_TIMEOUT_SEC
    while True:
        ready = startup_checks.readiness_state(log_dir, offsets)
        if all(ready.values()):
            break
        if time.monotonic() >= deadline:
            raise RuntimeError("assembled service images did not reach readiness")
        time.sleep(0.5)

    for service in startup_checks.READINESS_MARKERS:
        log_path = service_log.ServiceLogPath(log_dir, service)
        lines, banner_found = service_log.ReadLogRegion(
            log_path, offsets.get(service, 0)
        )
        versions = [
            match[1] for line in lines if (match := re.search(r"\bSHA: (\S+) \(", line))
        ]
        if (
            not banner_found
            or len(versions) != 1
            or version_commit(versions[0]) != expected_sha
        ):
            raise RuntimeError(
                f"{service} startup identity does not match the candidate commit"
            )
        print(f"{service}: commit {expected_sha}")

    map_offset = offsets.get("bahamut_map", 0)
    if not startup_checks.report_actor_spawn(log_dir, map_offset):
        raise RuntimeError("assembled map image has no actor spawn")
    if not startup_checks.run_protocol_smoke(log_dir, None, map_offset):
        raise RuntimeError("assembled image headless login did not reach LoginReady")
    severity_offsets = {
        service_log.ServiceLogPath(log_dir, service).name: offset
        for service, offset in offsets.items()
    }
    if startup_checks.severity_hits(log_dir, severity_offsets):
        raise RuntimeError("assembled service image logs contain warnings or errors")
    # Preserve startup_checks' ordering: port probes may themselves log warnings.
    if not all(
        startup_checks.port_listening(port)
        for ports in startup_checks.SERVICE_PORTS.values()
        for port in ports
    ):
        raise RuntimeError("assembled service images have missing listening ports")


def accept(output_dir: Path, github_env: Path | None = None) -> None:
    if output_dir.exists() and any(output_dir.iterdir()):
        raise RuntimeError(
            "retain the previous capture and choose an empty output directory"
        )
    output_dir.mkdir(parents=True, exist_ok=True)
    if run(["git", "status", "--porcelain", "--untracked-files=normal"]):
        raise RuntimeError(
            "candidate acceptance requires the same clean checkout used for the build"
        )
    expected_sha = run(["git", "rev-parse", "--verify", "HEAD"])
    if (
        version_commit(
            run(["git", "describe", "--always", "--long", "--abbrev=40", "--dirty"])
        )
        != expected_sha
    ):
        raise RuntimeError("checkout version does not identify HEAD")

    images = {
        service: run(
            [
                "docker",
                "image",
                "inspect",
                "--format",
                "{{.Id}}",
                f"bahamut-{service}:latest",
            ]
        )
        for service in (*SERVICES, "test-server")
    }
    if any(
        re.fullmatch(r"sha256:[0-9a-f]{64}", image) is None for image in images.values()
    ):
        raise RuntimeError("a loaded candidate has no exact image identity")
    binding = [
        f"candidate linux/Release {expected_sha} {service}: {image}"
        for service, image in images.items()
    ]
    (output_dir / "candidate.log").write_text(
        "\n".join(binding) + "\n", encoding="utf-8"
    )
    for line in binding:
        print(line)
    with tempfile.TemporaryDirectory(prefix="bahamut-image-layers-") as temporary:
        archive = Path(temporary) / "images.tar"
        run(
            [
                "docker",
                "image",
                "save",
                "--output",
                str(archive),
                *sorted(set(images.values())),
            ]
        )
        require_no_git_layers(archive)

    resource_name = "bahamut-candidate-" + uuid.uuid4().hex
    network_created = volume_created = False
    containers: list[str] = []
    candidate = ""
    failed = True
    environment = [
        "BAHAMUT_NETWORK_SQL_HOST=mariadb",
        "BAHAMUT_NETWORK_SQL_PORT=3306",
        "BAHAMUT_NETWORK_SQL_LOGIN=root",
        "BAHAMUT_NETWORK_SQL_PASSWORD=candidate-root",
        "BAHAMUT_NETWORK_SQL_DATABASE=bahamut_test",
        "PYTHONUNBUFFERED=1",
    ]
    environment_args = [
        argument for value in environment for argument in ("--env", value)
    ]
    try:
        run(["docker", "network", "create", resource_name])
        network_created = True
        run(["docker", "volume", "create", resource_name])
        volume_created = True
        database = run(
            [
                "docker",
                "run",
                "--detach",
                "--network",
                resource_name,
                "--network-alias",
                "mariadb",
                "--env",
                "MARIADB_ROOT_PASSWORD=candidate-root",
                "--env",
                "MARIADB_ROOT_HOST=%",
                "--health-cmd",
                "healthcheck.sh --connect --innodb_initialized",
                "--health-interval",
                "5s",
                "--health-timeout",
                "5s",
                "--health-retries",
                "20",
                "--health-start-period",
                "30s",
                "mariadb:11.4",
            ]
        )
        containers.append(database)
        # Same health timings as Compose; bound the worst-case start/check time.
        deadline = time.monotonic() + 30 + 20 * (5 + 5)
        while True:
            health = run(
                ["docker", "inspect", "--format", "{{.State.Health.Status}}", database]
            )
            if health == "healthy":
                break
            if health == "unhealthy" or time.monotonic() >= deadline:
                raise RuntimeError("isolated MariaDB did not become healthy")
            time.sleep(1)

        candidate = run(
            [
                "docker",
                "run",
                "--detach",
                "--pull=never",
                "--network",
                resource_name,
                "--mount",
                f"type=volume,source={resource_name},target=/app/logs",
                *environment_args,
                images["test-server"],
            ]
        )
        containers.append(candidate)
        candidate_assets = run(
            [
                "docker",
                "exec",
                candidate,
                "bash",
                "-o",
                "pipefail",
                "-c",
                ASSET_DIGEST_COMMAND,
            ]
        )
        for service in SERVICES[:-1]:
            image = images[service]
            asset_digest = run(
                [
                    "docker",
                    "run",
                    "--rm",
                    "--pull=never",
                    "--entrypoint",
                    "bash",
                    image,
                    "-o",
                    "pipefail",
                    "-c",
                    ASSET_DIGEST_COMMAND,
                ]
            )
            if asset_digest != candidate_assets:
                raise RuntimeError(
                    f"{service} runtime assets differ from the assembled test candidate"
                )
            binary_digest = run(
                [
                    "docker",
                    "run",
                    "--rm",
                    "--pull=never",
                    "--entrypoint",
                    "sha256sum",
                    image,
                    f"/app/bin/bahamut_{service}",
                ]
            ).split()[0]
            test_digest = run(
                [
                    "docker",
                    "exec",
                    candidate,
                    "sha256sum",
                    f"/app/build/bin/bahamut_{service}",
                ]
            ).split()[0]
            if binary_digest != test_digest:
                raise RuntimeError(
                    f"{service} binary differs from the assembled test candidate"
                )

        tools_digest_command = ASSET_DIGEST_COMMAND.replace(
            "settings scripts data modules", "settings tools sql modules"
        )
        tools_digest = run(
            [
                "docker",
                "run",
                "--rm",
                "--pull=never",
                "--entrypoint",
                "bash",
                images["tools"],
                "-o",
                "pipefail",
                "-c",
                tools_digest_command,
            ]
        )
        if tools_digest != run(
            [
                "docker",
                "exec",
                candidate,
                "bash",
                "-o",
                "pipefail",
                "-c",
                tools_digest_command,
            ]
        ):
            raise RuntimeError("tools source differs from the assembled test candidate")
        for command in ("setup", "check"):
            run(
                [
                    "docker",
                    "run",
                    "--rm",
                    "--pull=never",
                    "--network",
                    resource_name,
                    *environment_args,
                    images["tools"],
                    "python3",
                    "tools/dbtool.py",
                    command,
                ],
                output_dir / f"database-{command}.log",
            )
        inventory = json.loads(
            run(
                [
                    "docker",
                    "exec",
                    candidate,
                    "ctest",
                    "--test-dir",
                    "build",
                    "-C",
                    "Release",
                    "--show-only=json-v1",
                ]
            )
        )
        required = {
            "bahamut_test",
            "bahamut_unit_test",
            "mariadb_seed",
            "docker_artifact",
        } | {
            "headless_client_" + suite
            for suite in (
                "crypto",
                "packets",
                "settings",
                "auth",
                "lobby",
                "world",
                "client",
            )
        }
        if not required <= {test["name"] for test in inventory["tests"]}:
            raise RuntimeError("assembled CTest inventory is missing required suites")
        suite_output = run(
            [
                "docker",
                "exec",
                "--env",
                "BAHAMUT_TEST_SKIP_NATIVE=",
                "--env",
                "BAHAMUT_TEST_NATIVE_FILTER=",
                candidate,
                "ctest",
                "--test-dir",
                "build",
                "-C",
                "Release",
                "-V",
                "--output-on-failure",
            ],
            output_dir / "ctest.log",
        )
        require_complete_suite(suite_output)
        run(
            [
                "docker",
                "exec",
                candidate,
                "python3",
                "-c",
                "from tools.ci.startup_checks import setup_test_character; "
                "raise SystemExit(0 if setup_test_character() else 1)",
            ],
            output_dir / "seed-smoke.log",
        )
        offsets = run(
            [
                "docker",
                "exec",
                candidate,
                "python3",
                "-c",
                "import json; from pathlib import Path; from tools.ci.startup_checks import _snapshot_offsets; "
                "print(json.dumps(_snapshot_offsets(Path('/app/logs'))))",
            ]
        )
        from tools.ci.startup_checks import CANONICAL_LOG_PATTERN

        for service in SERVICES[:-1]:
            child = run(
                [
                    "docker",
                    "run",
                    "--detach",
                    "--pull=never",
                    "--network",
                    "container:" + candidate,
                    "--mount",
                    f"type=volume,source={resource_name},target=/app/logs",
                    *environment_args,
                    "--env",
                    "BAHAMUT_JSON_ENABLED=0",
                    "--env",
                    "BAHAMUT_PATTERN=" + CANONICAL_LOG_PATTERN,
                    "--env",
                    "BAHAMUT_SQL_SLOW_QUERY_LOG_ENABLE=0",
                    images[service],
                ]
            )
            containers.append(child)
        run(
            [
                "docker",
                "exec",
                candidate,
                "python3",
                "-m",
                "tools.ci.docker_checks",
                "external-smoke",
                "--expected-sha",
                expected_sha,
                "--offsets",
                offsets,
            ],
            output_dir / "startup.log",
        )
        for child in containers:
            if (
                run(["docker", "inspect", "--format", "{{.State.Running}}", child])
                != "true"
            ):
                raise RuntimeError(
                    "an owned candidate container exited during acceptance"
                )
        if github_env is not None:
            with github_env.open("a", encoding="utf-8") as handle:
                for service in SERVICES:
                    handle.write(f"candidate_{service}_id={images[service]}\n")
        failed = False
    finally:
        cleanup_failed = False
        if candidate:
            capture = subprocess.run(
                [
                    "docker",
                    "cp",
                    candidate + ":/app/logs",
                    str(output_dir / "service-logs"),
                ],
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
            )
            if capture.returncode:
                print("failed to retain candidate service logs", file=sys.stderr)
                cleanup_failed = True
        for child in reversed(containers):
            cleanup_failed |= (
                subprocess.run(
                    ["docker", "rm", "--force", child],
                    stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL,
                ).returncode
                != 0
            )
        if volume_created:
            cleanup_failed |= (
                subprocess.run(
                    ["docker", "volume", "rm", resource_name],
                    stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL,
                ).returncode
                != 0
            )
        if network_created:
            cleanup_failed |= (
                subprocess.run(
                    ["docker", "network", "rm", resource_name],
                    stdout=subprocess.DEVNULL,
                    stderr=subprocess.DEVNULL,
                ).returncode
                != 0
            )
        with (output_dir / "candidate.log").open("a", encoding="utf-8") as handle:
            handle.write(
                "result: " + ("FAIL" if failed or cleanup_failed else "PASS") + "\n"
            )
        if cleanup_failed and not failed:
            raise RuntimeError("candidate logs or owned resource cleanup failed")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    acceptance = commands.add_parser("accept")
    acceptance.add_argument(
        "--output-dir", type=Path, default=Path("out/docker-acceptance")
    )
    acceptance.add_argument("--github-env", type=Path)
    smoke = commands.add_parser("external-smoke")
    smoke.add_argument("--expected-sha", required=True)
    smoke.add_argument("--offsets", required=True)
    args = parser.parse_args(argv)
    try:
        if args.command == "accept":
            accept(args.output_dir, args.github_env)
        else:
            external_smoke(args.expected_sha, json.loads(args.offsets))
        return 0
    except (RuntimeError, OSError, ValueError, tarfile.TarError) as error:
        print(f"Docker acceptance: FAIL ({error})", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
