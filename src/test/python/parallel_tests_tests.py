from __future__ import annotations

import contextlib
import io
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock


sys.dont_write_bytecode = True
REPO_ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO_ROOT))

from tools import parallel_tests  # noqa: E402


def inventory_xml(names: list[str]) -> str:
    cases = "".join(
        f"<TestCase><Name>{name}</Name><ClassName></ClassName>"
        "<Tags></Tags><SourceInfo><File>tests.cpp</File><Line>1</Line>"
        "</SourceInfo></TestCase>"
        for name in names
    )
    return f"<MatchingTests>{cases}</MatchingTests>"


def result_xml(names: list[str], durations: dict[str, float] | None = None) -> str:
    cases = "".join(
        f'<TestCase name="{name}" tags=""><OverallResult success="true" '
        f'skips="0" durationInSeconds="{(durations or {}).get(name, 0.0)}" />'
        "</TestCase>"
        for name in names
    )
    return (
        "<Catch2TestRun>"
        f'{cases}<OverallResults successes="0" failures="0" '
        'expectedFailures="0" skips="0" />'
        '<OverallResultsCases successes="0" failures="0" '
        'expectedFailures="0" skips="0" />'
        "</Catch2TestRun>"
    )


class NativeCoverageTests(unittest.TestCase):
    def setUp(self) -> None:
        temporary = tempfile.TemporaryDirectory(prefix="bahamut-parallel-tests-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)

    def write(self, name: str, contents: str) -> Path:
        path = self.root / name
        path.write_text(contents, encoding="utf-8")
        return path

    def test_clone_does_not_own_existing_target(self) -> None:
        cursor = mock.Mock()
        cursor.fetchone.return_value = ("utf8mb4", "utf8mb4_bin")

        def fail_create(statement, *_params):
            if statement.startswith("CREATE DATABASE"):
                raise RuntimeError("target already exists")

        cursor.execute.side_effect = fail_create
        owned: list[str] = []
        with self.assertRaisesRegex(RuntimeError, "target already exists"):
            parallel_tests.clone_database(cursor, "source", "existing", owned)
        self.assertEqual(owned, [])
        with mock.patch.object(parallel_tests.database, "Connect") as connect:
            parallel_tests.drop_databases(mock.Mock(), owned)
        connect.assert_not_called()

    def test_clone_owns_target_after_create_before_copy(self) -> None:
        cursor = mock.Mock()
        cursor.fetchone.return_value = ("utf8mb4", "utf8mb4_bin")

        def fail_copy(statement, *_params):
            if statement.startswith("SELECT table_name"):
                raise RuntimeError("copy failed")

        cursor.execute.side_effect = fail_copy
        owned: list[str] = []
        with self.assertRaisesRegex(RuntimeError, "copy failed"):
            parallel_tests.clone_database(cursor, "source", "partial", owned)
        self.assertEqual(owned, ["partial"])

    def test_run_with_temp_cleans_only_owned_clones_on_failure(self) -> None:
        report = self.write("native0.xml", result_xml(["case-a"]))
        job = parallel_tests.Job(
            "native0", "clone", {}, [], self.root / "native0.log", report
        )
        args = SimpleNamespace(
            database="source", keep_databases=False, no_lua=True, lua_shards=2
        )
        output = self.root / "out"
        output.mkdir()
        maria_error = type("MariaError", (Exception,), {})

        for owned_names in ([], ["clone0"]):
            with self.subTest(owned_names=owned_names):

                def fail_create(_settings, _source, _targets, owned):
                    owned.extend(owned_names)
                    raise maria_error("clone failed")

                with contextlib.ExitStack() as stack:
                    stack.enter_context(
                        mock.patch.object(
                            parallel_tests,
                            "preflight_native_inventory",
                            return_value=["case-a"],
                        )
                    )
                    stack.enter_context(
                        mock.patch.object(
                            parallel_tests, "build_jobs", return_value=[job]
                        )
                    )
                    stack.enter_context(
                        mock.patch.object(
                            parallel_tests, "create_clones", side_effect=fail_create
                        )
                    )
                    drop = stack.enter_context(
                        mock.patch.object(parallel_tests, "drop_databases")
                    )
                    stack.enter_context(
                        mock.patch.object(
                            parallel_tests.database,
                            "ImportMariaDb",
                            return_value=SimpleNamespace(Error=maria_error),
                        )
                    )
                    with self.assertRaises(parallel_tests.database.DbToolError):
                        parallel_tests.run_with_temp(
                            args,
                            self.root / "bahamut_test.exe",
                            mock.Mock(),
                            output,
                            self.root / "temp",
                        )
                if owned_names:
                    drop.assert_called_once_with(mock.ANY, owned_names)
                else:
                    drop.assert_not_called()

    def unit_run(self, names, filter_spec=""):
        """Run list_unit_cases against a stubbed executable listing `names`."""
        args = SimpleNamespace(native_filter=filter_spec)
        seen = []

        def fake_run(command, *, env, **_kwargs):
            seen.append(command)
            report = next(c for c in command if c.startswith("xml::out="))
            Path(report.removeprefix("xml::out=")).write_text(
                inventory_xml(names), encoding="utf-8"
            )
            return SimpleNamespace(returncode=0)

        with mock.patch.object(parallel_tests.subprocess, "run", side_effect=fake_run):
            listed = parallel_tests.list_unit_cases(
                self.root / "bahamut_unit_test.exe", args, self.root
            )
        return listed, seen[0]

    def test_unit_inventory_lists_cases_and_passes_the_filter(self) -> None:
        listed, command = self.unit_run(["case-a", "case-b"], "[eorzea-time]")
        self.assertEqual(listed, ["case-a", "case-b"])
        self.assertIn("--list-tests", command)
        self.assertEqual(command[-1], "[eorzea-time]")

    def test_unit_inventory_may_select_nothing(self) -> None:
        listed, _command = self.unit_run([], "[map]")
        self.assertEqual(listed, [])

    def test_unit_run_is_skipped_when_no_unit_case_is_selected(self) -> None:
        with mock.patch.object(parallel_tests.subprocess, "run") as run:
            code = parallel_tests.run_unit_tests(
                self.root / "u.exe", SimpleNamespace(native_filter="x"), self.root, []
            )
        self.assertEqual(code, 0)
        run.assert_not_called()

    def test_unit_run_checks_coverage_of_the_listed_cases(self) -> None:
        for reported, expected_code in ((["u1", "u2"], 0), (["u1"], 1)):
            with self.subTest(reported=reported):

                def fake_run(command, **_kwargs):
                    report = next(c for c in command if c.startswith("xml::out="))
                    Path(report.removeprefix("xml::out=")).write_text(
                        result_xml(reported), encoding="utf-8"
                    )
                    return SimpleNamespace(returncode=0)

                with (
                    mock.patch.object(
                        parallel_tests.subprocess, "run", side_effect=fake_run
                    ),
                    contextlib.redirect_stdout(io.StringIO()),
                    contextlib.redirect_stderr(io.StringIO()),
                ):
                    code = parallel_tests.run_unit_tests(
                        self.root / "u.exe",
                        SimpleNamespace(native_filter=""),
                        self.root,
                        ["u1", "u2"],
                    )
                self.assertEqual(code, expected_code)

    def test_unit_only_selection_is_not_an_empty_selection(self) -> None:
        args = SimpleNamespace(
            database="source",
            keep_databases=False,
            no_lua=True,
            lua_shards=0,
            native_filter="[eorzea-time]",
            shards=2,
            test_args=[],
        )
        for unit_cases, expected_code in ((2, 0), (0, 1)):
            with self.subTest(unit_cases=unit_cases), contextlib.ExitStack() as stack:
                stack.enter_context(
                    mock.patch.object(
                        parallel_tests, "preflight_native_inventory", return_value=[]
                    )
                )
                clones = stack.enter_context(
                    mock.patch.object(parallel_tests, "create_clones")
                )
                stack.enter_context(contextlib.redirect_stdout(io.StringIO()))
                stack.enter_context(contextlib.redirect_stderr(io.StringIO()))
                code = parallel_tests.run_with_temp(
                    args,
                    self.root / "bahamut_test.exe",
                    mock.Mock(),
                    self.root,
                    self.root / "temp",
                    unit_cases,
                )
                self.assertEqual(code, expected_code)
                clones.assert_not_called()

    def test_coverage_accepts_exact_union(self) -> None:
        reports = [
            self.write("native0.xml", result_xml(["case-a"])),
            self.write("native1.xml", result_xml(["case-b", "case-c"])),
        ]
        parallel_tests.validate_native_coverage(["case-a", "case-b", "case-c"], reports)

    def test_coverage_accepts_empty_individual_shard(self) -> None:
        reports = [
            self.write("native0.xml", result_xml(["case-a"])),
            self.write("native1.xml", result_xml([])),
        ]
        parallel_tests.validate_native_coverage(["case-a"], reports)

    def test_coverage_rejects_missing_case(self) -> None:
        reports = [self.write("native.xml", result_xml(["case-a"]))]
        with self.assertRaisesRegex(ValueError, "missing: case-b"):
            parallel_tests.validate_native_coverage(["case-a", "case-b"], reports)

    def test_coverage_rejects_duplicate_case(self) -> None:
        reports = [self.write("native.xml", result_xml(["case-a", "case-a"]))]
        with self.assertRaisesRegex(ValueError, "duplicate test cases"):
            parallel_tests.validate_native_coverage(["case-a"], reports)

    def test_coverage_rejects_duplicate_expected_case(self) -> None:
        reports = [self.write("native.xml", result_xml(["case-a"]))]
        with self.assertRaisesRegex(ValueError, "duplicate test cases"):
            parallel_tests.validate_native_coverage(["case-a", "case-a"], reports)

    def test_coverage_rejects_case_repeated_across_shards(self) -> None:
        reports = [
            self.write("native0.xml", result_xml(["case-a"])),
            self.write("native1.xml", result_xml(["case-a", "case-b"])),
        ]
        with self.assertRaisesRegex(ValueError, "duplicate: case-a"):
            parallel_tests.validate_native_coverage(["case-a", "case-b"], reports)

    def test_coverage_rejects_unexpected_case(self) -> None:
        reports = [self.write("native.xml", result_xml(["case-a", "case-x"]))]
        with self.assertRaisesRegex(ValueError, "unexpected: case-x"):
            parallel_tests.validate_native_coverage(["case-a"], reports)

    def test_coverage_rejects_empty_inventory(self) -> None:
        reports = [self.write("native.xml", result_xml([]))]
        with self.assertRaisesRegex(ValueError, "selected no test cases"):
            parallel_tests.validate_native_coverage([], reports)

    def test_coverage_rejects_missing_report(self) -> None:
        with self.assertRaisesRegex(ValueError, "report is missing"):
            parallel_tests.validate_native_coverage(
                ["case-a"], [self.root / "missing.xml"]
            )

    def test_coverage_rejects_malformed_report(self) -> None:
        report = self.write("native.xml", "<Catch2TestRun>")
        with self.assertRaisesRegex(ValueError, "report is malformed"):
            parallel_tests.validate_native_coverage(["case-a"], [report])

    def test_coverage_rejects_incomplete_report(self) -> None:
        report = self.write("native.xml", "<Catch2TestRun />")
        with self.assertRaisesRegex(ValueError, "incomplete overall results"):
            parallel_tests.validate_native_coverage(["case-a"], [report])

    def test_inventory_preflight_sets_guarded_native_list_state(self) -> None:
        args = SimpleNamespace(native_filter="case-a")

        def fake_run(command, *, env, **kwargs):
            Path(env["BAHAMUT_TEST_NATIVE_REPORT"]).write_text(
                inventory_xml(["case-a"]), encoding="utf-8"
            )
            self.assertEqual(
                command,
                [str(self.root / "bahamut_test.exe"), "--native-inventory-only"],
            )
            self.assertEqual(env["BAHAMUT_TEST_NATIVE_LIST"], "1")
            self.assertEqual(env["BAHAMUT_TEST_NATIVE_FILTER"], "case-a")
            self.assertEqual(env["BAHAMUT_TEST_SKIP_NATIVE"], "1")
            self.assertEqual(env["BAHAMUT_TEST_SKIP_LUA"], "1")
            self.assertNotIn("BAHAMUT_TEST_NATIVE_SHARD", env)
            return SimpleNamespace(returncode=0)

        with (
            mock.patch.object(parallel_tests, "REPO_ROOT", self.root),
            mock.patch.dict(
                os.environ,
                {
                    "BAHAMUT_TEST_NATIVE_SHARD": "0/4",
                    "BAHAMUT_TEST_NATIVE_LIST": "old",
                    "BAHAMUT_TEST_NATIVE_REPORT": "old.xml",
                },
                clear=True,
            ),
            mock.patch.object(parallel_tests.subprocess, "run", side_effect=fake_run),
        ):
            report = parallel_tests.preflight_native_inventory(
                self.root / "bahamut_test.exe", args, self.root
            )
        self.assertEqual(report, ["case-a"])

    def test_inventory_preflight_rejects_stale_report_when_child_writes_nothing(
        self,
    ) -> None:
        stale = self.root / "native-inventory.xml"
        stale.write_text(inventory_xml(["stale"]), encoding="utf-8")
        args = SimpleNamespace(native_filter=None)

        def fake_run(_command, **kwargs):
            self.assertFalse(Path(kwargs["env"]["BAHAMUT_TEST_NATIVE_REPORT"]).exists())
            return SimpleNamespace(returncode=0)

        with (
            mock.patch.object(parallel_tests, "REPO_ROOT", self.root),
            mock.patch.dict(os.environ, {}, clear=True),
            mock.patch.object(parallel_tests.subprocess, "run", side_effect=fake_run),
        ):
            with self.assertRaisesRegex(ValueError, "report is missing"):
                parallel_tests.preflight_native_inventory(
                    self.root / "bahamut_test.exe", args, self.root
                )
        self.assertFalse(stale.exists())

    def test_build_jobs_clears_inherited_inventory_state(self) -> None:
        args = SimpleNamespace(
            database="source",
            shards=2,
            native_filter=None,
            test_args=[],
            no_lua=False,
        )
        temp_root = self.root / "temp"
        temp_root.mkdir()
        for index in range(2):
            (self.root / f"native{index}.xml").write_text(
                result_xml(["stale"]), encoding="utf-8"
            )
        with mock.patch.dict(
            os.environ,
            {
                "BAHAMUT_TEST_NATIVE_LIST": "1",
                "BAHAMUT_TEST_NATIVE_REPORT": "inherited.xml",
                "BAHAMUT_TEST_NATIVE_SHARD": "7/8",
            },
            clear=True,
        ):
            jobs = parallel_tests.build_jobs(args, self.root, temp_root)
        self.assertFalse((self.root / "native0.xml").exists())
        self.assertFalse((self.root / "native1.xml").exists())
        for job in jobs:
            self.assertNotIn("BAHAMUT_TEST_NATIVE_LIST", job.environment)
            if job.name.startswith("native"):
                self.assertEqual(
                    job.environment["BAHAMUT_TEST_NATIVE_SHARD"], f"{job.name[-1]}/2"
                )
                self.assertTrue(
                    Path(job.environment["BAHAMUT_TEST_NATIVE_REPORT"]).is_absolute()
                )
            else:
                self.assertNotIn("BAHAMUT_TEST_NATIVE_SHARD", job.environment)
                self.assertNotIn("BAHAMUT_TEST_NATIVE_REPORT", job.environment)

    def test_run_with_temp_propagates_failing_child(self) -> None:
        report = self.write("native0.xml", result_xml(["case-a"]))
        job = parallel_tests.Job(
            "native0", "clone", {}, [], self.root / "native0.log", report
        )
        args = SimpleNamespace(
            database="source", keep_databases=False, no_lua=True, lua_shards=2
        )
        output = self.root / "out"
        output.mkdir()

        def fake_run_jobs(_exe, jobs):
            jobs[0].returncode = 7

        with contextlib.ExitStack() as stack:
            stack.enter_context(
                mock.patch.object(
                    parallel_tests,
                    "preflight_native_inventory",
                    return_value=["case-a"],
                )
            )
            stack.enter_context(
                mock.patch.object(parallel_tests, "build_jobs", return_value=[job])
            )
            stack.enter_context(mock.patch.object(parallel_tests, "create_clones"))
            stack.enter_context(
                mock.patch.object(parallel_tests, "run_jobs", side_effect=fake_run_jobs)
            )
            stack.enter_context(mock.patch.object(parallel_tests, "drop_databases"))
            stack.enter_context(
                mock.patch.object(
                    parallel_tests.database,
                    "ImportMariaDb",
                    return_value=SimpleNamespace(Error=Exception),
                )
            )
            self.assertEqual(
                parallel_tests.run_with_temp(
                    args,
                    self.root / "bahamut_test.exe",
                    mock.Mock(),
                    output,
                    self.root / "temp",
                ),
                1,
            )


class BalancedShardTests(unittest.TestCase):
    def setUp(self) -> None:
        temporary = tempfile.TemporaryDirectory(prefix="bahamut-parallel-tests-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)

    def test_native_plan_balances_every_case_once(self) -> None:
        timings = {"a": 9.0, "b": 5.0, "c": 4.0, "d": 3.0, "e": 1.0}
        plan = parallel_tests.plan_native_cases(
            ["a", "b", "c", "d", "e", "new"], timings, 2
        )
        self.assertEqual(
            sorted(name for group in plan for name in group),
            ["a", "b", "c", "d", "e", "new"],
        )
        loads = [sum(timings.get(name, 4.0) for name in group) for group in plan]
        self.assertEqual(sorted(loads), [13.0, 13.0])

    def test_native_plan_keeps_count_shards_without_usable_timings(self) -> None:
        self.assertIsNone(parallel_tests.plan_native_cases(["a"], {"other": 1.0}, 2))
        self.assertIsNone(parallel_tests.plan_native_cases(["a", "b*"], {"a": 1.0}, 2))
        self.assertIsNone(
            parallel_tests.plan_native_cases(["Case", "case"], {"case": 1.0}, 2)
        )

    def test_case_spec_escapes_catch2_separators(self) -> None:
        self.assertEqual(
            parallel_tests.catch_case_spec('fires once, then "holds" a\\b [x]'),
            '"fires once\\, then \\"holds\\" a\\\\b [x]"',
        )
        self.assertIsNone(parallel_tests.catch_case_spec(" padded"))
        self.assertIsNone(parallel_tests.catch_case_spec("exclude:case"))

    def test_native_timings_read_result_reports_only(self) -> None:
        (self.root / "native0.xml").write_text(
            result_xml(["a", "b"], {"a": 2.5, "b": 1.0}), encoding="utf-8"
        )
        (self.root / "native1.xml").write_text("<truncated", encoding="utf-8")
        (self.root / "native-inventory.xml").write_text(
            inventory_xml(["c"]), encoding="utf-8"
        )
        self.assertEqual(
            parallel_tests.load_native_timings(self.root), {"a": 2.5, "b": 1.0}
        )

    def test_build_jobs_uses_case_files_in_place_of_shards(self) -> None:
        args = SimpleNamespace(
            database="source",
            shards=2,
            native_filter="map/*",
            test_args=["--", "--keep-going"],
            no_lua=False,
        )
        temp_root = self.root / "temp"
        temp_root.mkdir()
        cases = [self.root / "native0.cases.txt", self.root / "native1.cases.txt"]
        with mock.patch.dict(
            os.environ, {"BAHAMUT_TEST_NATIVE_FILTER": "stale"}, clear=True
        ):
            jobs = parallel_tests.build_jobs(args, self.root, temp_root, cases)
        self.assertEqual([job.name for job in jobs], ["native0", "native1"])
        for index, job in enumerate(jobs[:2]):
            self.assertEqual(
                job.environment["BAHAMUT_TEST_NATIVE_CASES"], str(cases[index])
            )
            self.assertNotIn("BAHAMUT_TEST_NATIVE_SHARD", job.environment)
            self.assertNotIn("BAHAMUT_TEST_NATIVE_FILTER", job.environment)

    def run_planned(self, listed: list[str], part=(1, 1)) -> list:
        (self.root / "native0.xml").write_text(
            result_xml(["a", "b"], {"a": 2.0, "b": 1.0}), encoding="utf-8"
        )
        args = SimpleNamespace(
            database="source",
            keep_databases=False,
            shards=2,
            timings_dir=self.root,
            no_lua=True,
            lua_shards=2,
            part=part,
        )
        output = self.root / "out"
        output.mkdir()
        captured = []

        def fake_build_jobs(_args, _out, _temp, native_cases, _lua_files):
            captured.append(native_cases)
            return []

        with contextlib.ExitStack() as stack:
            for name, value in (
                (
                    "preflight_native_inventory",
                    ["a", "b"] if part[1] == 1 else ["a", "x", "b", "y"],
                ),
                ("create_clones", None),
                ("run_jobs", None),
                ("drop_databases", None),
                ("validate_native_coverage", None),
            ):
                stack.enter_context(
                    mock.patch.object(parallel_tests, name, return_value=value)
                )
            stack.enter_context(
                mock.patch.object(
                    parallel_tests,
                    "list_native_cases",
                    side_effect=lambda _exe, _out, stem, _selection: (
                        listed if stem == "native0-cases" else ["b"]
                    ),
                )
            )
            stack.enter_context(
                mock.patch.object(
                    parallel_tests, "build_jobs", side_effect=fake_build_jobs
                )
            )
            stack.enter_context(
                mock.patch.object(
                    parallel_tests.database,
                    "ImportMariaDb",
                    return_value=SimpleNamespace(Error=Exception),
                )
            )
            parallel_tests.run_with_temp(
                args, self.root / "bahamut_test.exe", mock.Mock(), output, self.root
            )
        return captured

    def test_run_uses_verified_case_files(self) -> None:
        (native_cases,) = self.run_planned(["a"])
        self.assertEqual(
            [path.read_text(encoding="utf-8") for path in native_cases],
            ['"a"\n', '"b"\n'],
        )

    def test_run_falls_back_to_count_shards_when_a_case_file_misselects(self) -> None:
        (native_cases,) = self.run_planned(["a", "b"])
        self.assertIsNone(native_cases)

    def test_part_runs_only_its_own_cases(self) -> None:
        (native_cases,) = self.run_planned(["a"], part=(1, 2))
        self.assertEqual(
            [path.read_text(encoding="utf-8") for path in native_cases],
            ['"a"\n', '"b"\n'],
        )

    def test_part_never_falls_back_to_the_whole_inventory(self) -> None:
        self.assertEqual(self.run_planned(["a", "b"], part=(1, 2)), [])

    def test_parts_cover_every_case_once(self) -> None:
        names = [f"case-{index}" for index in range(11)]
        parts = [parallel_tests.select_native_part(names, (k, 3)) for k in (1, 2, 3)]
        self.assertEqual(sorted(sum(parts, [])), sorted(names))

    def test_part_argument_is_validated(self) -> None:
        self.assertEqual(parallel_tests.parse_part("2/4"), (2, 4))
        for value in ("0/4", "5/4", "1", "1/", "a/b", "-1/2"):
            with (
                self.subTest(value=value),
                self.assertRaises(parallel_tests.argparse.ArgumentTypeError),
            ):
                parallel_tests.parse_part(value)


def lua_result(names: list[str], durations: dict[str, float] | None = None) -> str:
    return json.dumps(
        {
            "reportFormat": "CTRF",
            "results": {
                "summary": {"tests": len(names)},
                "tests": [
                    {
                        "name": name,
                        "suite": ["specs", "fixture"],
                        "status": "passed",
                        "filePath": "scripts/tests/specs/fixture.lua",
                        "duration": (durations or {}).get(name, 1000),
                    }
                    for name in names
                ],
            },
        }
    )


class LuaShardTests(unittest.TestCase):
    def setUp(self) -> None:
        temporary = tempfile.TemporaryDirectory(prefix="bahamut-lua-shards-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.args = SimpleNamespace(
            database="source",
            shards=1,
            lua_shards=2,
            no_lua=False,
            native_filter=None,
            test_args=["--", "--file", "fixture", "--filter", "alpha"],
            keep_databases=False,
        )

    def write(self, name: str, contents: str) -> Path:
        path = self.root / name
        path.write_text(contents, encoding="utf-8")
        return path

    def expected(self, *names: str) -> list[tuple[str, str]]:
        return [(f"specs::fixture > {name}", "specs/fixture.lua") for name in names]

    def test_plan_keeps_files_whole_and_balances_by_duration(self) -> None:
        expected = [("a", "a.lua"), ("b", "a.lua"), ("c", "b.lua"), ("d", "c.lua")]
        plan = parallel_tests.plan_lua_files(
            expected, {"a": 5, "b": 4, "c": 5, "d": 4}, 2
        )
        self.assertEqual(plan, [["a.lua"], ["b.lua", "c.lua"]])
        self.assertEqual(parallel_tests.plan_lua_files(expected, {}, 2), plan)

    def test_parts_keep_files_whole_and_cover_every_test_once(self) -> None:
        expected = [(f"t{index}", f"{index % 5}.lua") for index in range(17)]
        parts = [parallel_tests.select_lua_part(expected, (k, 3)) for k in (1, 2, 3)]
        self.assertEqual(sorted(sum(parts, [])), sorted(expected))
        sources = [{source for _, source in part} for part in parts]
        self.assertEqual(sum(len(group) for group in sources), 5)

    def test_plan_more_shards_than_files(self) -> None:
        plan = parallel_tests.plan_lua_files(self.expected("a", "b"), {}, 3)
        self.assertEqual(plan, [["specs/fixture.lua"], [], []])
        files = parallel_tests.write_lua_files(self.root, plan)
        jobs = parallel_tests.build_jobs(
            self.args, self.root, self.root, lua_files=files
        )
        self.assertEqual([job.name for job in jobs], ["native0", "lua0"])
        lua = jobs[1]
        self.assertEqual(lua.log.name, "lua0.log")
        self.assertTrue(lua.database.endswith("_lua0"))
        self.assertEqual(lua.environment["BAHAMUT_TEST_LUA_FILES"], str(files[0]))
        self.assertEqual(lua.arguments[:-2], ["--file", "fixture", "--filter", "alpha"])
        self.assertEqual(lua.arguments[-2:], ["--output", str(lua.report)])

    def test_jobs_have_independent_environments_reports_and_temp(self) -> None:
        files = parallel_tests.write_lua_files(self.root, [["a.lua"], ["b.lua"]])
        stale = self.write("lua0.json", lua_result(["stale"]))
        with mock.patch.dict(
            os.environ,
            {
                "BAHAMUT_TEST_LUA_LIST": "stale.json",
                "BAHAMUT_TEST_LUA_FILES": "stale.txt",
                "BAHAMUT_TEST_NATIVE_LIST": "1",
            },
        ):
            jobs = parallel_tests.build_jobs(
                self.args, self.root, self.root, lua_files=files
            )
        self.assertFalse(stale.exists())
        self.assertEqual([job.name for job in jobs], ["native0", "lua0", "lua1"])
        self.assertEqual(len({job.environment["TMP"] for job in jobs}), 3)
        for job in jobs:
            self.assertNotIn("BAHAMUT_TEST_LUA_LIST", job.environment)
            self.assertNotIn("BAHAMUT_TEST_NATIVE_LIST", job.environment)
        self.assertNotIn("BAHAMUT_TEST_LUA_FILES", jobs[0].environment)

    def test_argument_defaults_and_disabling(self) -> None:
        with mock.patch.object(parallel_tests, "run", return_value=0) as run:
            self.assertEqual(parallel_tests.main(["--database", "source"]), 0)
            self.assertEqual(run.call_args.args[0].lua_shards, 3)
            parallel_tests.main(["--database", "source", "--lua-shards", "0"])
            self.assertEqual(parallel_tests.lua_shard_count(run.call_args.args[0]), 0)
            parallel_tests.main(["--database", "source", "--no-lua"])
            self.assertEqual(parallel_tests.lua_shard_count(run.call_args.args[0]), 0)

    def test_reserved_output_and_negative_count_are_refused(self) -> None:
        for values in (["--", "--output", "x.json"], ["--output=x.json"]):
            self.args.test_args = values
            with self.assertRaisesRegex(
                parallel_tests.database.DbToolError, "--output"
            ):
                parallel_tests.lua_arguments(self.args)
        self.args.exe = str(self.write("bahamut_test.exe", ""))
        self.args.lua_shards = -1
        with self.assertRaisesRegex(
            parallel_tests.database.DbToolError, "--lua-shards"
        ):
            parallel_tests.run(self.args)

    def test_preflight_preserves_selectors_and_clears_inherited_selection(self) -> None:
        def fake_run(command, *, env, **_kwargs):
            self.assertEqual(command[1:], ["--file", "fixture", "--filter", "alpha"])
            self.assertEqual(env["BAHAMUT_TEST_SKIP_NATIVE"], "1")
            self.assertNotIn("BAHAMUT_TEST_LUA_FILES", env)
            self.assertNotIn("BAHAMUT_TEST_SKIP_LUA", env)
            self.assertNotIn("BAHAMUT_TEST_NATIVE_LIST", env)
            Path(env["BAHAMUT_TEST_LUA_LIST"]).write_text(
                json.dumps(
                    {
                        "tests": [
                            {"identity": identity, "filePath": source}
                            for identity, source in self.expected("a", "b")
                        ]
                    }
                ),
                encoding="utf-8",
            )
            return SimpleNamespace(returncode=0)

        with (
            mock.patch.dict(
                os.environ,
                {"BAHAMUT_TEST_LUA_FILES": "old", "BAHAMUT_TEST_SKIP_LUA": "1"},
            ),
            mock.patch.object(parallel_tests.subprocess, "run", side_effect=fake_run),
        ):
            self.assertEqual(
                parallel_tests.preflight_lua_inventory(
                    Path("exe"), self.args, self.root
                ),
                self.expected("a", "b"),
            )

    def test_preflight_rejects_missing_stale_malformed_and_empty_inventory(
        self,
    ) -> None:
        for contents in (None, "{", '{"tests": []}'):
            with self.subTest(contents=contents):
                self.write("lua-inventory.json", '{"tests": []}')

                def fake_run(_command, *, env, **_kwargs):
                    report = Path(env["BAHAMUT_TEST_LUA_LIST"])
                    self.assertFalse(report.exists())
                    if contents is not None:
                        report.write_text(contents, encoding="utf-8")
                    return SimpleNamespace(returncode=0)

                with mock.patch.object(
                    parallel_tests.subprocess, "run", side_effect=fake_run
                ):
                    with self.assertRaises(ValueError):
                        parallel_tests.preflight_lua_inventory(
                            Path("exe"), self.args, self.root
                        )

    def test_timings_use_ctrf_milliseconds_and_ignore_skipped(self) -> None:
        data = json.loads(lua_result(["a", "b"], {"a": 3500, "b": 0}))
        data["results"]["tests"][1]["status"] = "skipped"
        self.write("lua0.json", json.dumps(data))
        self.write("lua1.json", "{")
        self.write("lua-inventory.json", '{"tests": []}')
        self.assertEqual(
            parallel_tests.load_lua_timings(self.root), {"specs::fixture > a": 3.5}
        )
        with mock.patch.object(parallel_tests, "TIMINGS_ROOT", self.root / "absent"):
            self.assertEqual(
                parallel_tests.find_timings(SimpleNamespace(timings="auto"), self.root),
                self.root,
            )

    def test_coverage_accepts_exact_union_and_ignores_unselected_skips(self) -> None:
        data = json.loads(lua_result(["a", "unselected"]))
        data["results"]["tests"][1]["status"] = "skipped"
        reports = [
            self.write("lua0.json", json.dumps(data)),
            self.write("lua1.json", lua_result(["b"])),
        ]
        parallel_tests.validate_lua_coverage(self.expected("a", "b"), reports)

    def test_coverage_rejects_missing_extras_and_duplicates(self) -> None:
        for names, message in (
            (["a"], "missing:"),
            (["a", "b", "extra"], "unexpected:"),
            (["a", "b", "a"], "count mismatch:"),
        ):
            with self.subTest(names=names):
                report = self.write("lua0.json", lua_result(names))
                with self.assertRaisesRegex(ValueError, message):
                    parallel_tests.validate_lua_coverage(
                        self.expected("a", "b"), [report]
                    )
        reports = [
            self.write("lua0.json", lua_result(["a"])),
            self.write("lua1.json", lua_result(["a", "b"])),
        ]
        with self.assertRaisesRegex(ValueError, "count mismatch:"):
            parallel_tests.validate_lua_coverage(self.expected("a", "b"), reports)

    def test_coverage_counts_repeated_identities(self) -> None:
        report = self.write("lua0.json", lua_result(["a", "a"]))
        parallel_tests.validate_lua_coverage(self.expected("a", "a"), [report])
        with self.assertRaisesRegex(ValueError, "count mismatch:"):
            parallel_tests.validate_lua_coverage(self.expected("a", "a", "a"), [report])

    def test_coverage_rejects_missing_malformed_and_incomplete_reports(self) -> None:
        for contents in (
            None,
            "{",
            '{"reportFormat": "CTRF", "results": {"tests": []}}',
        ):
            with self.subTest(contents=contents):
                report = self.root / "lua0.json"
                report.unlink(missing_ok=True)
                if contents is not None:
                    report.write_text(contents, encoding="utf-8")
                with self.assertRaisesRegex(ValueError, "invalid Lua report"):
                    parallel_tests.validate_lua_coverage(self.expected("a"), [report])

    def test_preflight_failure_does_not_clone(self) -> None:
        with (
            mock.patch.object(
                parallel_tests, "preflight_native_inventory", return_value=["native"]
            ),
            mock.patch.object(
                parallel_tests, "preflight_lua_inventory", side_effect=ValueError("bad")
            ),
            mock.patch.object(parallel_tests, "create_clones") as clone,
        ):
            self.assertEqual(
                parallel_tests.run_with_temp(
                    self.args, Path("exe"), mock.Mock(), self.root, self.root
                ),
                1,
            )
        clone.assert_not_called()

    def test_coverage_failure_fails_otherwise_successful_run(self) -> None:
        report = self.write("lua0.json", lua_result(["a"]))
        job = parallel_tests.Job(
            "lua0", "clone", {}, [], self.root / "lua0.log", report, returncode=0
        )
        with contextlib.ExitStack() as stack:
            for name, value in (
                ("preflight_native_inventory", ["native"]),
                ("preflight_lua_inventory", self.expected("a", "b")),
                ("build_jobs", [job]),
                ("create_clones", None),
                ("run_jobs", None),
                ("validate_native_coverage", None),
            ):
                stack.enter_context(
                    mock.patch.object(parallel_tests, name, return_value=value)
                )
            stack.enter_context(
                mock.patch.object(
                    parallel_tests.database,
                    "ImportMariaDb",
                    return_value=SimpleNamespace(Error=Exception),
                )
            )
            self.assertEqual(
                parallel_tests.run_with_temp(
                    self.args, Path("exe"), mock.Mock(), self.root, self.root
                ),
                1,
            )


if __name__ == "__main__":
    unittest.main()
