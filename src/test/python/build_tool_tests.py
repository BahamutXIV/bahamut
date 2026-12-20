from __future__ import annotations

import contextlib
import importlib.util
import io
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock


sys.dont_write_bytecode = True
REPO_ROOT = Path(__file__).resolve().parents[3]
spec = importlib.util.spec_from_file_location(
    "build_tool", REPO_ROOT / "tools/build.py"
)
build_tool = importlib.util.module_from_spec(spec)
assert spec.loader is not None
spec.loader.exec_module(build_tool)


class BuildToolTests(unittest.TestCase):
    def setUp(self):
        environment = mock.patch.dict(build_tool.os.environ)
        environment.start()
        self.addCleanup(environment.stop)
        build_tool.os.environ.pop("CMAKE_BUILD_PARALLEL_LEVEL", None)
        self.temporary = tempfile.TemporaryDirectory(prefix="build tool ")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name).resolve()
        self.tree = self.root / "build"
        self.tree.mkdir()
        self.presets = json.loads((REPO_ROOT / "CMakePresets.json").read_text())
        self.write_presets()
        self.cache = {
            "CMAKE_HOME_DIRECTORY": str(self.root),
            "CMAKE_GENERATOR": "Visual Studio 17 2022",
            "CMAKE_CONFIGURATION_TYPES": "Debug;Release",
            "CMAKE_BUILD_TYPE": "Release",
            "BAHAMUT_PYTHON_EXECUTABLE": sys.executable,
        }
        self.write_cache()
        self.calls = []

    def write_presets(self):
        (self.root / "CMakePresets.json").write_text(json.dumps(self.presets))

    def write_cache(self):
        (self.tree / "CMakeCache.txt").write_text(
            "".join(f"{k}:STRING={v}\n" for k, v in self.cache.items())
        )

    def invoke(self, args=(), codes=(), environment_error=None):
        returns = iter(codes)

        def record(command, cwd, env):
            self.assertEqual(cwd, self.root)
            self.calls.append(command)
            return next(returns, 0)

        with contextlib.ExitStack() as stack:
            stack.enter_context(
                mock.patch.object(
                    build_tool, "__file__", str(self.root / "tools/build.py")
                )
            )
            stack.enter_context(mock.patch.object(build_tool.sys, "platform", "win32"))
            stack.enter_context(
                mock.patch.object(
                    build_tool.shutil, "which", return_value=sys.executable
                )
            )
            stack.enter_context(
                mock.patch.object(
                    build_tool,
                    "developer_environment",
                    side_effect=environment_error or (lambda _g, env: env),
                )
            )
            stack.enter_context(
                mock.patch.object(build_tool, "run", side_effect=record)
            )
            stack.enter_context(contextlib.redirect_stdout(io.StringIO()))
            stack.enter_context(contextlib.redirect_stderr(io.StringIO()))
            return build_tool.main(list(args))

    def test_launch_orders_build_check_and_launch_with_configured_python(self):
        selected = self.root / "selected python.exe"
        selected.touch()
        self.cache["BAHAMUT_PYTHON_EXECUTABLE"] = str(selected)
        self.write_cache()
        self.assertEqual(self.invoke(["--launch"]), 0)
        self.assertEqual(
            self.calls,
            [
                ["cmake", "--preset", "default"],
                [
                    "cmake",
                    "--build",
                    "--preset",
                    "default",
                    "--parallel",
                    "3",
                    "--target",
                    *build_tool.SERVICE_TARGETS,
                ],
                [str(selected), "tools/dbtool.py", "check"],
                [str(selected), "tools/dbtool.py", "launch", "--config", "Release"],
            ],
        )

    def test_each_child_failure_preserves_code_and_stops_progression(self):
        for phase in range(4):
            for code in (7, -9):
                with self.subTest(phase=phase, code=code):
                    self.calls.clear()
                    self.assertEqual(
                        self.invoke(["--launch"], [0] * phase + [code]), code
                    )
                    self.assertEqual(len(self.calls), phase + 1)

    def build_command(self, args=()):
        self.calls.clear()
        self.assertEqual(self.invoke(["--build-only", *args]), 0)
        return self.calls[-1]

    def test_build_job_count_comes_from_option_then_environment_then_default(self):

        def jobs(command):
            return command[command.index("--parallel") + 1]

        self.assertEqual(jobs(self.build_command()), str(build_tool.DEFAULT_PARALLEL))
        build_tool.os.environ["CMAKE_BUILD_PARALLEL_LEVEL"] = "5"
        self.assertEqual(jobs(self.build_command()), "5")
        self.assertEqual(jobs(self.build_command(["--parallel", "2"])), "2")
        self.assertEqual(jobs(self.build_command(["-j", "4"])), "4")
        for ignored in ("", "0", "-2", "many"):
            with self.subTest(inherited=ignored):
                build_tool.os.environ["CMAKE_BUILD_PARALLEL_LEVEL"] = ignored
                self.assertEqual(
                    jobs(self.build_command()), str(build_tool.DEFAULT_PARALLEL)
                )

    def test_launch_rejects_incompatible_options(self):
        for args in (
            ["--target", "bahamut_map"],
            ["--build-only"],
            ["--preset", "debug"],
        ):
            with self.subTest(args=args), self.assertRaises(SystemExit):
                build_tool.arguments(["--launch", *args])

    def test_target_and_build_only_have_no_database(self):
        self.assertEqual(self.invoke(["--build-only", "--target", "bahamut_auth"]), 0)
        self.assertEqual(
            self.calls,
            [
                [
                    "cmake",
                    "--build",
                    "--preset",
                    "default",
                    "--parallel",
                    "3",
                    "--target",
                    "bahamut_auth",
                ]
            ],
        )

    def test_missing_foreign_and_single_config_caches_stop_before_build(self):
        variants = [
            {},
            {**self.cache, "CMAKE_HOME_DIRECTORY": str(self.root / "other")},
            {
                **self.cache,
                "CMAKE_GENERATOR": "Ninja",
                "CMAKE_CONFIGURATION_TYPES": "",
                "CMAKE_BUILD_TYPE": "Debug",
            },
        ]
        for cache in variants:
            with self.subTest(cache=cache):
                self.cache = cache
                self.write_cache()
                self.calls.clear()
                self.assertEqual(self.invoke(["--build-only"]), 1)
                self.assertEqual(self.calls, [])

    def test_multiconfig_tree_reuses_release_cache_for_debug(self):
        self.assertEqual(self.invoke(["--preset", "debug", "--build-only"]), 0)
        self.assertEqual(
            self.calls, [["cmake", "--build", "--preset", "debug", "--parallel", "3"]]
        )

    def test_single_config_output_layout(self):
        self.cache.update(CMAKE_GENERATOR="Ninja", CMAKE_CONFIGURATION_TYPES="")
        self.write_cache()
        self.assertEqual(self.invoke(["--build-only"]), 0)

    def test_absent_and_mismatched_python_exports_stop_build_only(self):
        for value in ("", str(self.root / "missing.exe"), sys.executable):
            with self.subTest(value=value):
                self.cache["BAHAMUT_PYTHON_EXECUTABLE"] = value
                self.write_cache()
                self.calls.clear()
                with mock.patch.object(
                    build_tool,
                    "select_python",
                    return_value=str(self.root / "different.exe"),
                ):
                    self.assertEqual(
                        self.invoke(["--build-only", "--python", "different.exe"]), 1
                    )
                self.assertEqual(self.calls, [])

    def test_explicit_python_is_one_configure_argument(self):
        with mock.patch.object(
            build_tool, "select_python", return_value=sys.executable
        ):
            self.assertEqual(self.invoke(["--python", sys.executable]), 0)
        self.assertEqual(self.calls[0][-1], f"-DPython3_EXECUTABLE={sys.executable}")

    def test_prerequisite_child_failure_preserves_code(self):
        self.assertEqual(
            self.invoke(environment_error=build_tool.BuildError("VsDevCmd failed", 17)),
            17,
        )
        with mock.patch.object(
            build_tool,
            "select_python",
            side_effect=build_tool.BuildError("Python validation failed", 13),
        ):
            self.assertEqual(self.invoke(["--python", "broken.exe"]), 13)
        self.assertEqual(self.calls, [])

    def test_inherited_or_user_mapping_requires_manual_configure(self):
        self.presets["buildPresets"].append(
            {"name": "inherited", "inherits": "default"}
        )
        self.write_presets()
        for preset in ("inherited", "user"):
            with self.subTest(preset=preset):
                self.calls.clear()
                self.assertEqual(self.invoke(["--preset", preset]), 1)
                self.assertEqual(self.calls, [])
                self.assertEqual(self.invoke(["--preset", preset, "--build-only"]), 0)
                self.assertEqual(len(self.calls), 1)

    def test_unknown_tree_skips_cache_guard_and_reports_explicit_match_limit(self):
        self.presets["configurePresets"][0]["binaryDir"] = "${sourceDir}/$env{TREE}"
        self.write_presets()
        with mock.patch.object(
            build_tool, "select_python", return_value=sys.executable
        ):
            self.assertEqual(
                self.invoke(["--build-only", "--python", sys.executable]), 0
            )
        self.assertEqual(len(self.calls), 1)

    def test_absolute_tree_and_distinct_configure_mapping(self):
        self.presets["configurePresets"][0].update(
            name="configure-release", binaryDir=str(self.tree)
        )
        self.presets["buildPresets"][0]["configurePreset"] = "configure-release"
        self.write_presets()
        self.assertEqual(self.invoke(), 0)
        self.assertEqual(self.calls[0], ["cmake", "--preset", "configure-release"])

    def test_launch_requires_resolved_tree_for_python(self):
        self.presets["configurePresets"][0]["binaryDir"] = "${sourceDir}/$env{TREE}"
        self.write_presets()
        self.assertEqual(self.invoke(["--launch"]), 1)
        self.assertEqual(self.calls, [])

    def test_launch_rejects_tree_that_dbtool_would_not_launch(self):
        self.presets["configurePresets"][0]["binaryDir"] = str(self.root / "other tree")
        self.write_presets()
        self.assertEqual(self.invoke(["--launch"]), 1)
        self.assertEqual(self.calls, [])

    def test_launch_rejects_configuration_that_dbtool_would_not_launch(self):
        self.presets["buildPresets"][0]["configuration"] = "Debug"
        self.write_presets()
        self.assertEqual(self.invoke(["--launch"]), 1)
        self.assertEqual(self.calls, [])

    def test_explicit_generator_mismatch_stops_build_only(self):
        self.presets["configurePresets"][0]["generator"] = "Ninja"
        self.write_presets()
        self.assertEqual(self.invoke(["--build-only"]), 1)
        self.assertEqual(self.calls, [])

    def test_missing_cmake_and_invalid_python(self):
        with mock.patch.object(build_tool.shutil, "which", return_value=None):
            with self.assertRaises(build_tool.BuildError):
                build_tool.select_python("missing", {})
            with mock.patch.object(
                build_tool, "__file__", str(self.root / "tools/build.py")
            ):
                self.assertEqual(build_tool.main([]), 1)
        with mock.patch.object(build_tool.shutil, "which", return_value=sys.executable):
            with mock.patch.object(
                build_tool.subprocess,
                "run",
                return_value=subprocess.CompletedProcess([], 5),
            ):
                with self.assertRaises(build_tool.BuildError):
                    build_tool.select_python(sys.executable, {})

    def test_process_spawn_error_is_actionable(self):
        with mock.patch.object(
            build_tool.subprocess, "run", side_effect=FileNotFoundError("missing")
        ):
            with self.assertRaisesRegex(build_tool.BuildError, "Could not start"):
                build_tool.run(["missing"], self.root, {})

    def test_vs_default_does_not_require_cl(self):
        env = {"PATH": "ordinary"}
        with mock.patch.object(build_tool.sys, "platform", "win32"):
            with mock.patch.object(build_tool.shutil, "which", return_value=None):
                self.assertIs(build_tool.developer_environment(None, env), env)
                self.assertIs(
                    build_tool.developer_environment("Visual Studio 17 2022", env), env
                )

    def test_ninja_reuses_developer_environment_and_requires_ninja(self):
        env = {"PATH": "developer"}
        with mock.patch.object(build_tool.sys, "platform", "win32"):
            with mock.patch.object(
                build_tool.shutil, "which", return_value="installed"
            ):
                self.assertIs(build_tool.developer_environment("Ninja", env), env)
            with mock.patch.object(
                build_tool.shutil, "which", side_effect=["cl", None]
            ):
                with self.assertRaisesRegex(
                    build_tool.BuildError, "Ninja is unavailable"
                ):
                    build_tool.developer_environment("Ninja", env)

    def test_ninja_discovers_environment_without_mutating_parent(self):
        vswhere = self.root / "Microsoft Visual Studio/Installer/vswhere.exe"
        vswhere.parent.mkdir(parents=True)
        vswhere.touch()
        script = self.root / "VS with spaces/Common7/Tools/VsDevCmd.bat"
        script.parent.mkdir(parents=True)
        script.touch()
        env = {"PROGRAMFILES(X86)": str(self.root), "PATH": "ordinary"}
        results = [
            subprocess.CompletedProcess([], 0, str(self.root / "VS with spaces"), ""),
            subprocess.CompletedProcess([], 0, "Path=developer\nINCLUDE=headers\n", ""),
        ]
        with mock.patch.object(build_tool.sys, "platform", "win32"):
            with mock.patch.object(
                build_tool.shutil, "which", side_effect=[None, "cl", "ninja"]
            ):
                with mock.patch.object(
                    build_tool.subprocess, "run", side_effect=results
                ) as run:
                    selected = build_tool.developer_environment("Ninja", env)
        self.assertEqual(env["PATH"], "ordinary")
        self.assertEqual(selected["PATH"], "developer")
        self.assertIn(str(script), run.call_args.args[0])

    def test_unavailable_toolchain_stops_before_configure(self):
        with mock.patch.object(build_tool.sys, "platform", "win32"):
            with mock.patch.object(build_tool.shutil, "which", return_value=None):
                with self.assertRaisesRegex(
                    build_tool.BuildError, "vswhere is missing"
                ):
                    build_tool.developer_environment(
                        "Ninja", {"ProgramFiles(x86)": str(self.root)}
                    )


if __name__ == "__main__":
    unittest.main()
