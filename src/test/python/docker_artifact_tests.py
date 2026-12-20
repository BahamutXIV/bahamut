from __future__ import annotations

import io
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import unittest
from pathlib import Path
from unittest import mock


sys.dont_write_bytecode = True
REPO_ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO_ROOT))

from tools import service_log  # noqa: E402
from tools.ci import docker_checks, startup_checks  # noqa: E402


class DockerVersionTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory(prefix="bahamut-version-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.source = self.root / "source"
        self.source.mkdir()
        self.output = self.root / "version.cpp"
        self.environment = dict(os.environ)
        for key in tuple(self.environment):
            if key.startswith("GIT_") or key == "BAHAMUT_REQUIRE_GIT_METADATA":
                self.environment.pop(key)
        self.environment.update(
            GIT_CONFIG_NOSYSTEM="1",
            GIT_CONFIG_GLOBAL=os.devnull,
            GIT_OPTIONAL_LOCKS="0",
            GIT_CEILING_DIRECTORIES=str(self.root),
        )

    def git(self, *arguments: str, source: Path | None = None) -> str:
        return subprocess.check_output(
            [
                "git",
                "-c",
                "user.name=Version Fixture",
                "-c",
                "user.email=fixture@example.invalid",
                *arguments,
            ],
            cwd=source or self.source,
            env=self.environment,
            text=True,
        ).strip()

    def initialize(self, external: bool = False) -> str:
        arguments = ["init", "--initial-branch=main"]
        if external:
            arguments += ["--separate-git-dir", str(self.root / "external-metadata")]
        self.git(*arguments)
        (self.source / "tracked.txt").write_text("first\n", encoding="utf-8")
        self.git("add", "tracked.txt")
        self.git("commit", "-m", "first")
        return self.git("rev-parse", "HEAD")

    def generate(
        self,
        source: Path | None = None,
        *,
        mounted: bool = False,
        strict: bool = True,
        metadata: Path | None = None,
    ) -> subprocess.CompletedProcess:
        source = source or self.source
        metadata = metadata or source
        environment = dict(self.environment)
        if strict:
            environment["BAHAMUT_REQUIRE_GIT_METADATA"] = "1"
        if mounted:
            # The Docker builder names the mounted metadata this way; the
            # plain GIT_* names stay out of the configure environment.
            environment.update(
                BAHAMUT_GIT_DIR=self.git(
                    "rev-parse", "--path-format=absolute", "--git-dir", source=metadata
                ),
                BAHAMUT_GIT_COMMON_DIR=self.git(
                    "rev-parse",
                    "--path-format=absolute",
                    "--git-common-dir",
                    source=metadata,
                ),
                BAHAMUT_GIT_WORK_TREE=str(source),
            )
        return subprocess.run(
            [
                "cmake",
                f"-DBAHAMUT_SOURCE_DIR={source}",
                f"-DBAHAMUT_VERSION_IN={REPO_ROOT / 'src/common/version.cpp.in'}",
                f"-DBAHAMUT_VERSION_OUT={self.output}",
                "-P",
                str(REPO_ROOT / "cmake/project/BahamutGitVersion.cmake"),
            ],
            env=environment,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )

    def description(self) -> str:
        match = re.search(
            r'ProjectVersion\(\)\s*\{\s*return "([^"]+)";',
            self.output.read_text(encoding="utf-8"),
        )
        self.assertIsNotNone(match)
        return match[1]

    def test_same_output_then_second_revision_refreshes_existing_output(self) -> None:
        first = self.initialize()
        self.git("tag", "-a", "fixture-v1", "-m", "version fixture")
        self.assertEqual(self.generate().returncode, 0)
        self.assertEqual(docker_checks.version_commit(self.description()), first)
        self.assertEqual(self.description(), "fixture-v1-0-g" + first)
        timestamp = self.output.stat().st_mtime_ns
        first_content = self.output.read_bytes()
        self.assertEqual(self.generate(mounted=True).returncode, 0)
        self.assertEqual(self.output.stat().st_mtime_ns, timestamp)
        (self.source / "tracked.txt").write_text("second\n", encoding="utf-8")
        self.git("commit", "-am", "second")
        second = self.git("rev-parse", "HEAD")
        self.assertEqual(self.generate(mounted=True).returncode, 0)
        self.assertNotEqual(self.output.read_bytes(), first_content)
        self.assertEqual(docker_checks.version_commit(self.description()), second)

    def test_detached_worktree_uses_actual_git_and_common_directory(self) -> None:
        expected = self.initialize()
        worktree = self.root / "worktree"
        self.git("worktree", "add", "--detach", str(worktree), expected)
        self.assertTrue((worktree / ".git").is_file())
        self.assertNotEqual(
            self.git(
                "rev-parse", "--path-format=absolute", "--git-dir", source=worktree
            ),
            self.git(
                "rev-parse",
                "--path-format=absolute",
                "--git-common-dir",
                source=worktree,
            ),
        )
        self.assertEqual(self.generate(worktree, mounted=True).returncode, 0)
        self.assertEqual(docker_checks.version_commit(self.description()), expected)
        self.assertIn('return "HEAD";', self.output.read_text(encoding="utf-8"))

    def test_external_git_directory_uses_resolved_metadata(self) -> None:
        expected = self.initialize(external=True)
        self.assertTrue((self.source / ".git").is_file())
        self.assertEqual(self.generate(mounted=True).returncode, 0)
        self.assertEqual(docker_checks.version_commit(self.description()), expected)

    def test_copied_source_without_metadata_resolves_through_mounted_names(
        self,
    ) -> None:
        expected = self.initialize()
        copied = self.root / "copied"
        shutil.copytree(self.source, copied, ignore=shutil.ignore_patterns(".git"))
        self.assertFalse((copied / ".git").exists())
        result = self.generate(copied)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("resolvable Git metadata", result.stdout)
        self.assertEqual(
            self.generate(copied, mounted=True, metadata=self.source).returncode, 0
        )
        self.assertEqual(docker_checks.version_commit(self.description()), expected)
        self.assertEqual(self.description(), expected)

    def test_dirty_tracked_source_is_reported_and_rejected_for_docker(self) -> None:
        self.initialize()
        (self.source / "tracked.txt").write_text("dirty\n", encoding="utf-8")
        self.assertEqual(self.generate(mounted=True, strict=False).returncode, 0)
        self.assertTrue(self.description().endswith("-dirty"))
        result = self.generate(mounted=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("clean tracked source tree", result.stdout)

    def test_missing_metadata_rejects_docker_and_keeps_optional_fallback(self) -> None:
        result = self.generate()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("resolvable Git metadata", result.stdout)
        self.assertEqual(self.generate(strict=False).returncode, 0)
        self.assertEqual(self.description(), "unknown")


class DockerfileTests(unittest.TestCase):
    def test_builder_exports_git_locations_under_bahamut_names_only(self) -> None:
        # Plain GIT_DIR, GIT_COMMON_DIR or GIT_WORK_TREE in the builder ENV
        # reach FetchContent's git clone, which only a cold build exercises.
        dockerfile = (REPO_ROOT / "docker/Dockerfile").read_text(encoding="utf-8")
        exported = re.findall(
            r"^\s*(?:ENV\s+)?((?:BAHAMUT_)?GIT_\w+)=", dockerfile, re.M
        )
        self.assertEqual(
            sorted(exported),
            [
                "BAHAMUT_GIT_COMMON_DIR",
                "BAHAMUT_GIT_DIR",
                "BAHAMUT_GIT_WORK_TREE",
                "GIT_OPTIONAL_LOCKS",
            ],
        )


class DockerAcceptanceTests(unittest.TestCase):
    def test_version_requires_clean_full_commit_from_existing_describe(self) -> None:
        commit = "1234567890abcdef" * 2 + "12345678"
        for description in (commit, f"v1-0-g{commit}", f"v1-12-g{commit}"):
            self.assertEqual(docker_checks.version_commit(description), commit)
        for description in ("unknown", "v1", commit[:7], commit + "-dirty"):
            with self.assertRaises(RuntimeError):
                docker_checks.version_commit(description)

    def test_successful_ctest_output_must_include_native_and_real_sol2(self) -> None:
        native = "All tests passed (1000 assertions in 20 test cases)"
        lua = "Collected 12 tests in 3 suites"
        docker_checks.require_complete_suite(native + "\n" + lua)
        for output in (native, lua, native + "\nCollected 0 tests in 0 suites"):
            with self.assertRaises(RuntimeError):
                docker_checks.require_complete_suite(output)

    def test_image_scan_checks_prior_layers_even_when_git_is_whiteouted(self) -> None:
        with tempfile.TemporaryDirectory(prefix="bahamut-layers-") as temporary:
            archive = Path(temporary) / "image.tar"
            for names, accepted in (
                (["app/bin/bahamut_map"], True),
                (["app/.git/HEAD"], False),
                (["app/.git"], False),
            ):
                with self.subTest(names=names):
                    with tarfile.open(archive, "w") as outer:
                        manifest = json.dumps(
                            [{"Layers": ["first.tar", "second.tar"]}]
                        ).encode()
                        info = tarfile.TarInfo("manifest.json")
                        info.size = len(manifest)
                        outer.addfile(info, io.BytesIO(manifest))
                        for layer_name, entries in (
                            ("first.tar", names),
                            ("second.tar", ["app/.wh..git"]),
                        ):
                            buffer = io.BytesIO()
                            with tarfile.open(fileobj=buffer, mode="w") as layer:
                                for entry in entries:
                                    layer.addfile(tarfile.TarInfo(entry))
                            payload = buffer.getvalue()
                            info = tarfile.TarInfo(layer_name)
                            info.size = len(payload)
                            outer.addfile(info, io.BytesIO(payload))
                    if accepted:
                        docker_checks.require_no_git_layers(archive)
                    else:
                        with self.assertRaises(RuntimeError):
                            docker_checks.require_no_git_layers(archive)

    def test_external_smoke_preserves_existing_log_offset_contract(self) -> None:
        commit = "1" * 40
        offsets = {
            service: index + 10
            for index, service in enumerate(startup_checks.READINESS_MARKERS)
        }
        scan_order = []
        with (
            mock.patch.object(
                startup_checks,
                "readiness_state",
                return_value={service: True for service in offsets},
            ),
            mock.patch.object(
                startup_checks,
                "port_listening",
                side_effect=lambda *_: scan_order.append("port") or True,
            ),
            mock.patch.object(
                service_log,
                "ReadLogRegion",
                return_value=([f"SHA: {commit} (date)"], True),
            ),
            mock.patch.object(startup_checks, "report_actor_spawn", return_value=True),
            mock.patch.object(
                startup_checks, "run_protocol_smoke", return_value=True
            ) as login,
            mock.patch.object(
                startup_checks,
                "severity_hits",
                side_effect=lambda *_: scan_order.append("severity") or [],
            ) as severity,
        ):
            docker_checks.external_smoke(commit, offsets)
        log_dir = docker_checks.REPO_ROOT / "logs"
        severity.assert_called_once_with(
            log_dir,
            {
                service_log.ServiceLogPath(log_dir, service).name: offset
                for service, offset in offsets.items()
            },
        )
        login.assert_called_once_with(log_dir, None, offsets["bahamut_map"])
        self.assertEqual(
            scan_order,
            [
                "severity",
                *(
                    "port"
                    for ports in startup_checks.SERVICE_PORTS.values()
                    for _ in ports
                ),
            ],
        )

    def test_external_smoke_rejects_another_revision_before_login(self) -> None:
        offsets = {service: 0 for service in startup_checks.READINESS_MARKERS}
        with (
            mock.patch.object(
                startup_checks,
                "readiness_state",
                return_value={service: True for service in offsets},
            ),
            mock.patch.object(startup_checks, "port_listening", return_value=True),
            mock.patch.object(
                service_log,
                "ReadLogRegion",
                return_value=([f"SHA: {'2' * 40} (date)"], True),
            ),
            mock.patch.object(startup_checks, "run_protocol_smoke") as login,
        ):
            with self.assertRaisesRegex(RuntimeError, "startup identity"):
                docker_checks.external_smoke("1" * 40, offsets)
        login.assert_not_called()


if __name__ == "__main__":
    unittest.main()
