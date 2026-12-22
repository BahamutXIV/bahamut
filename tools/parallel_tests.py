"""Run bahamut_test as parallel native and Lua shards, then bahamut_unit_test.

Each process gets a server-side clone of the source database, its own temp
directory under the system temp and its own console log, so fixture rows and
fixed temp paths do not collide. All processes still append to the shared
``logs/test-server.log``.
The source database is only read. Clones are named
``<source>_p<pid>_shard<N>`` and ``<source>_p<pid>_lua<N>`` and are dropped when
the run ends unless ``--keep-databases`` is set.

Native cases and Lua files are balanced by earlier durations, with test counts
as the fallback. Lua file selection further restricts the user's selectors.

``--part K/N`` runs one of N disjoint parts, so separate machines can share the
suite. The parts depend only on the inventory and together cover all of it.

Run from repo root:

    python tools/parallel_tests.py --database bahamut_merge_test
    python tools/parallel_tests.py --database bahamut_merge_test --shards 6 -- --keep-going
"""

from __future__ import annotations

import argparse
import dataclasses
import heapq
import json
import math
import os
import statistics
import subprocess
import sys
import tempfile
import time
from collections import Counter
from datetime import datetime
from pathlib import Path
from xml.etree import ElementTree

REPO_ROOT = Path(__file__).resolve().parents[1]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from tools import database, dbtool  # noqa: E402


DEFAULT_EXE = Path("build") / "bin" / "Release" / "bahamut_test.exe"
UNIT_EXE_NAME = "bahamut_unit_test"
# Each process holds about 1 GB of production data.
DEFAULT_SHARDS = 4
DEFAULT_LUA_SHARDS = 3
TIMINGS_ROOT = REPO_ROOT / "out" / "parallel-tests"
SELECTION_VARIABLES = (
    "BAHAMUT_TEST_NATIVE_FILTER",
    "BAHAMUT_TEST_NATIVE_SHARD",
    "BAHAMUT_TEST_NATIVE_CASES",
    "BAHAMUT_TEST_NATIVE_LIST",
    "BAHAMUT_TEST_NATIVE_REPORT",
    "BAHAMUT_TEST_SKIP_LUA",
    "BAHAMUT_TEST_SKIP_NATIVE",
    "BAHAMUT_TEST_LUA_FILES",
    "BAHAMUT_TEST_LUA_LIST",
)
NATIVE_LIST_REPORT = "native-inventory.xml"


@dataclasses.dataclass
class Job:
    name: str
    database: str
    environment: dict[str, str]
    arguments: list[str]
    log: Path
    report: Path | None = None
    process: subprocess.Popen | None = None
    started: float = 0.0
    finished: float = 0.0
    returncode: int | None = None


def clone_database(cursor, source: str, target: str, owned: list[str]) -> None:
    """Create ``target`` as a copy of every base table in ``source``.

    ``SHOW CREATE TABLE`` keeps foreign keys, checks, table options and the
    AUTO_INCREMENT counter, which ``CREATE TABLE ... LIKE`` would drop.
    """
    cursor.execute(
        "SELECT default_character_set_name, default_collation_name "
        "FROM information_schema.schemata WHERE schema_name = ?",
        (source,),
    )
    row = cursor.fetchone()
    if row is None:
        raise database.DbToolError(f"source database does not exist: {source}")
    charset, collation = row

    cursor.execute(
        f"CREATE DATABASE {dbtool.QuoteIdentifier(target)} "
        f"CHARACTER SET {charset} COLLATE {collation}"
    )
    owned.append(target)
    cursor.execute(
        "SELECT table_name FROM information_schema.tables "
        "WHERE table_schema = ? AND table_type = 'BASE TABLE' ORDER BY table_name",
        (source,),
    )
    tables = [name for (name,) in cursor.fetchall()]
    cursor.execute(f"USE {dbtool.QuoteIdentifier(target)}")
    for table in tables:
        source_table = (
            f"{dbtool.QuoteIdentifier(source)}.{dbtool.QuoteIdentifier(table)}"
        )
        target_table = (
            f"{dbtool.QuoteIdentifier(target)}.{dbtool.QuoteIdentifier(table)}"
        )
        cursor.execute(f"SHOW CREATE TABLE {source_table}")
        # Unqualified foreign key targets resolve against the target schema.
        cursor.execute(cursor.fetchone()[1])
        # Generated columns cannot be inserted; the clone recomputes them.
        cursor.execute(
            "SELECT column_name FROM information_schema.columns "
            "WHERE table_schema = ? AND table_name = ? AND is_generated = 'NEVER' "
            "ORDER BY ordinal_position",
            (source, table),
        )
        columns = ", ".join(
            dbtool.QuoteIdentifier(name) for (name,) in cursor.fetchall()
        )
        cursor.execute(
            f"INSERT INTO {target_table} ({columns}) SELECT {columns} FROM {source_table}"
        )


def check_cloneable(cursor, source: str) -> None:
    """Refuse schemas whose objects a table copy would silently drop."""
    for label, query in (
        (
            "views",
            "SELECT COUNT(*) FROM information_schema.views WHERE table_schema = ?",
        ),
        (
            "triggers",
            "SELECT COUNT(*) FROM information_schema.triggers WHERE trigger_schema = ?",
        ),
        (
            "routines",
            "SELECT COUNT(*) FROM information_schema.routines WHERE routine_schema = ?",
        ),
    ):
        cursor.execute(query, (source,))
        if cursor.fetchone()[0]:
            raise database.DbToolError(
                f"{source} has {label}; a table clone would omit them"
            )


def create_clones(
    settings: database.DatabaseSettings,
    source: str,
    targets: list[str],
    owned: list[str] | None = None,
) -> list[str]:
    created = [] if owned is None else owned
    connection = database.Connect(settings)
    try:
        cursor = connection.cursor()
        # Read committed copies without holding shared locks on source rows.
        cursor.execute("SET SESSION TRANSACTION ISOLATION LEVEL READ COMMITTED")
        cursor.execute("SET SESSION foreign_key_checks = 0")
        check_cloneable(cursor, source)
        for target in targets:
            clone_database(cursor, source, target, created)
    finally:
        connection.close()
    return created


def drop_databases(settings: database.DatabaseSettings, names: list[str]) -> None:
    if not names:
        return
    connection = database.Connect(settings)
    try:
        cursor = connection.cursor()
        for name in names:
            cursor.execute(f"DROP DATABASE IF EXISTS {dbtool.QuoteIdentifier(name)}")
    finally:
        connection.close()


def summary_line(log: Path) -> str:
    """Return the last native or Lua result line from a console log."""
    markers = (
        "All tests passed",
        "test cases:",
        "No tests ran",
        "[  PASSED  ]",
        "[  FAILED  ]",
        "tests ran",
    )
    found = ""
    try:
        with log.open("r", encoding="utf-8", errors="replace") as handle:
            for line in handle:
                if any(marker in line for marker in markers):
                    found = line.strip()
    except OSError:
        return ""
    return found


def clear_native_report(path: Path) -> None:
    path.unlink(missing_ok=True)


def _parse_native_report(path: Path, listing: bool) -> list[str]:
    if not path.is_file():
        raise ValueError(f"native report is missing: {path}")
    try:
        root = ElementTree.parse(path).getroot()
    except (ElementTree.ParseError, OSError) as exc:
        raise ValueError(f"native report is malformed: {path}: {exc}") from exc
    if listing:
        if root.tag != "MatchingTests":
            raise ValueError(f"native inventory has unexpected root: {path}")
        matching = root
        names = []
        for case in matching.findall("TestCase"):
            name = case.findtext("Name")
            if (
                not name
                or case.findtext("ClassName") is None
                or case.findtext("Tags") is None
            ):
                raise ValueError(
                    f"native inventory has an incomplete test case: {path}"
                )
            source = case.find("SourceInfo")
            if (
                source is None
                or source.findtext("File") is None
                or source.findtext("Line") is None
            ):
                raise ValueError(
                    f"native inventory has incomplete source information: {path}"
                )
            names.append(name)
        return names

    if root.tag != "Catch2TestRun":
        raise ValueError(f"native report has unexpected root: {path}")
    if root.find("OverallResults") is None or root.find("OverallResultsCases") is None:
        raise ValueError(f"native result has incomplete overall results: {path}")
    names = []
    for case in root.findall("TestCase"):
        name = case.get("name")
        result = case.find("OverallResult")
        if not name or result is None or "success" not in result.attrib:
            raise ValueError(f"native result has an incomplete test case: {path}")
        names.append(name)
    return names


def validate_native_coverage(expected: list[str], reports: list[Path]) -> None:
    expected_counts = Counter(expected)
    if not expected:
        raise ValueError("native inventory selected no test cases")
    if any(count != 1 for count in expected_counts.values()):
        raise ValueError("native inventory contains duplicate test cases")

    actual: list[str] = []
    for report in reports:
        names = _parse_native_report(report, listing=False)
        counts = Counter(names)
        duplicates = sorted(name for name, count in counts.items() if count > 1)
        if duplicates:
            raise ValueError(
                f"native shard report contains duplicate test cases: {', '.join(duplicates)}"
            )
        actual.extend(names)

    actual_counts = Counter(actual)
    missing = sorted(set(expected_counts) - set(actual_counts))
    unexpected = sorted(set(actual_counts) - set(expected_counts))
    duplicates = sorted(name for name, count in actual_counts.items() if count > 1)
    if missing or unexpected or duplicates:
        details = []
        if missing:
            details.append(f"missing: {', '.join(missing)}")
        if unexpected:
            details.append(f"unexpected: {', '.join(unexpected)}")
        if duplicates:
            details.append(f"duplicate: {', '.join(duplicates)}")
        raise ValueError("native shard coverage mismatch (" + "; ".join(details) + ")")


def list_native_cases(
    exe: Path, out_dir: Path, stem: str, selection: dict[str, str]
) -> list[str]:
    report = (out_dir / f"{stem}.xml").resolve()
    log = out_dir / f"{stem}.log"
    clear_native_report(report)
    environment = {
        key: value
        for key, value in os.environ.items()
        if key not in SELECTION_VARIABLES
    }
    environment["BAHAMUT_TEST_NATIVE_LIST"] = "1"
    environment["BAHAMUT_TEST_NATIVE_REPORT"] = str(report)
    # Old binaries fail before settings/Lua initialization on both skip flags
    # and this intentionally unknown probe option; list-aware binaries ignore it.
    environment["BAHAMUT_TEST_SKIP_NATIVE"] = "1"
    environment["BAHAMUT_TEST_SKIP_LUA"] = "1"
    environment.update(selection)

    with log.open("wb") as handle:
        completed = subprocess.run(
            [str(exe), "--native-inventory-only"],
            cwd=REPO_ROOT,
            env=environment,
            stdout=handle,
            stderr=subprocess.STDOUT,
            check=False,
        )
    if completed.returncode != 0:
        raise ValueError(
            f"native inventory process failed ({completed.returncode}); see {log}"
        )
    return _parse_native_report(report, listing=True)


def preflight_native_inventory(exe: Path, args, out_dir: Path) -> list[str]:
    selection = {}
    if args.native_filter:
        selection["BAHAMUT_TEST_NATIVE_FILTER"] = args.native_filter
    names = list_native_cases(exe, out_dir, NATIVE_LIST_REPORT[:-4], selection)
    if len(names) != len(set(names)):
        raise ValueError("native inventory contains duplicate test cases")
    return names


def write_native_cases(out_dir: Path, plan: list[list[str]]) -> list[Path]:
    files = []
    for index, names in enumerate(plan):
        path = (out_dir / f"native{index}.cases.txt").resolve()
        path.write_text(
            "".join(f"{catch_case_spec(name)}\n" for name in names), encoding="utf-8"
        )
        files.append(path)
    return files


def verify_native_cases(
    exe: Path, out_dir: Path, plan: list[list[str]], files: list[Path]
) -> None:
    """List each case file through Catch2 and require exactly its planned cases."""
    for index, (names, path) in enumerate(zip(plan, files)):
        listed = list_native_cases(
            exe,
            out_dir,
            f"native{index}-cases",
            {"BAHAMUT_TEST_NATIVE_CASES": str(path)},
        )
        if sorted(listed) != sorted(names):
            raise ValueError(f"case file {path.name} selects a different case set")


def load_native_timings(run_dir: Path) -> dict[str, float]:
    """Return per-case seconds from an earlier run's native result reports."""
    timings: dict[str, float] = {}
    for report in sorted(run_dir.glob("native[0-9]*.xml")):
        try:
            root = ElementTree.parse(report).getroot()
        except (ElementTree.ParseError, OSError):
            continue
        if root.tag != "Catch2TestRun":
            continue
        for case in root.findall("TestCase"):
            name = case.get("name")
            result = case.find("OverallResult")
            if not name or result is None:
                continue
            try:
                seconds = float(result.get("durationInSeconds", ""))
            except ValueError:
                continue
            timings[name] = max(seconds, timings.get(name, 0.0))
    return timings


def find_timings(args, out_dir: Path) -> Path | None:
    """Return the run directory whose durations balance this run."""
    choice = getattr(args, "timings", "none") or "none"
    if choice == "none":
        return None
    if choice != "auto":
        directory = Path(choice).resolve()
        if not directory.is_dir():
            raise database.DbToolError(f"timings directory does not exist: {directory}")
        return directory
    # A reused --out directory still holds the previous run's reports.
    candidates = [out_dir]
    if TIMINGS_ROOT.is_dir():
        candidates += sorted(
            (path for path in TIMINGS_ROOT.iterdir() if path.is_dir()), reverse=True
        )
    for candidate in candidates:
        if load_native_timings(candidate) or load_lua_timings(candidate):
            return candidate
    return None


def balance(weights: dict[str, float], count: int) -> list[list[str]]:
    """Assign items to ``count`` groups, longest first, each to the lightest group."""
    groups: list[list[str]] = [[] for _ in range(count)]
    # Equal loads go to the group with fewer items, so zero durations still spread.
    heap = [(0.0, 0, index) for index in range(count)]
    for name in sorted(weights, key=lambda item: (-weights[item], item)):
        load, size, index = heapq.heappop(heap)
        groups[index].append(name)
        heapq.heappush(heap, (load + weights[name], size + 1, index))
    return groups


def parse_part(value: str) -> tuple[int, int]:
    """Read a one-based K/N part."""
    index, _, count = value.partition("/")
    if not (index.isdecimal() and count.isdecimal() and 1 <= int(index) <= int(count)):
        raise argparse.ArgumentTypeError("expected K/N with 1 <= K <= N")
    return int(index), int(count)


def select_native_part(expected: list[str], part: tuple[int, int]) -> list[str]:
    # Slow cases sit together in the inventory, so striding spreads them.
    return expected[part[0] - 1 :: part[1]]


def select_lua_part(
    expected: list[tuple[str, str]], part: tuple[int, int]
) -> list[tuple[str, str]]:
    # Lua files stay whole, and local timings would differ between machines.
    files = set(plan_lua_files(expected, {}, part[1])[part[0] - 1])
    return [(identity, source) for identity, source in expected if source in files]


def catch_case_spec(name: str) -> str | None:
    """Quote an exact Catch2 case name, or None when a spec cannot express it."""
    # Catch2 trims and lowercases name patterns, treats edge '*' as a wildcard
    # and reads an 'exclude:' prefix as negation.
    if (
        name != name.strip()
        or name.startswith("*")
        or name.endswith("*")
        or name.lower().startswith("exclude:")
    ):
        return None
    escaped = "".join("\\" + char if char in '\\,"' else char for char in name)
    return f'"{escaped}"'


def plan_native_cases(
    expected: list[str], timings: dict[str, float], count: int
) -> list[list[str]] | None:
    """Balance native cases by duration, or None to keep Catch2 count shards."""
    known = [timings[name] for name in expected if name in timings]
    if not known:
        return None
    if len({name.lower() for name in expected}) != len(expected) or any(
        catch_case_spec(name) is None for name in expected
    ):
        return None
    fallback = statistics.median(known)
    return balance({name: timings.get(name, fallback) for name in expected}, count)


def lua_arguments(args) -> list[str]:
    values = list(args.test_args)
    if values[:1] == ["--"]:
        values.pop(0)
    if any(value == "--output" or value.startswith("--output=") for value in values):
        raise database.DbToolError(
            "passthrough --output is reserved for Lua shard reports"
        )
    return values


def lua_shard_count(args) -> int:
    return 0 if args.no_lua else args.lua_shards


def preflight_lua_inventory(exe: Path, args, out_dir: Path) -> list[tuple[str, str]]:
    report = (out_dir / "lua-inventory.json").resolve()
    log = out_dir / "lua-inventory.log"
    report.unlink(missing_ok=True)
    environment = {
        key: value
        for key, value in os.environ.items()
        if key not in SELECTION_VARIABLES
    }
    environment["BAHAMUT_TEST_SKIP_NATIVE"] = "1"
    environment["BAHAMUT_TEST_LUA_LIST"] = str(report)
    with log.open("wb") as handle:
        completed = subprocess.run(
            [str(exe), *lua_arguments(args)],
            cwd=REPO_ROOT,
            env=environment,
            stdout=handle,
            stderr=subprocess.STDOUT,
            check=False,
        )
    if completed.returncode != 0:
        raise ValueError(
            f"Lua inventory process failed ({completed.returncode}); see {log}"
        )
    try:
        tests = json.loads(report.read_text(encoding="utf-8"))["tests"]
        if not isinstance(tests, list):
            raise ValueError("tests must be an array")
        expected = []
        for test in tests:
            identity, source = test["identity"], test["filePath"]
            if not isinstance(identity, str) or not identity:
                raise ValueError("missing test identity")
            if (
                not isinstance(source, str)
                or not source
                or Path(source).is_absolute()
                or ".." in Path(source).parts
                or Path(source).suffix != ".lua"
            ):
                raise ValueError("invalid source file")
            # Identities may repeat within a file; coverage compares counts.
            expected.append((identity, source))
    except (OSError, ValueError, KeyError, TypeError) as exc:
        raise ValueError(f"invalid Lua inventory {report}: {exc}") from exc
    if not expected:
        raise ValueError("Lua inventory selected no test cases")
    return expected


def read_lua_results(report: Path) -> list[dict]:
    try:
        data = json.loads(report.read_text(encoding="utf-8"))
        results = data["results"]
        tests = results["tests"]
        if data["reportFormat"] != "CTRF" or not isinstance(tests, list):
            raise ValueError("expected CTRF tests")
        if results["summary"]["tests"] != len(tests):
            raise ValueError("incomplete test results")
        for test in tests:
            if (
                not isinstance(test["name"], str)
                or not test["name"]
                or not isinstance(test.get("suite", []), list)
                or not all(isinstance(part, str) for part in test.get("suite", []))
                or test["status"] not in ("passed", "failed", "skipped")
                or not isinstance(test["filePath"], str)
                or not test["filePath"]
            ):
                raise ValueError("incomplete test identity")
        return tests
    except (OSError, ValueError, KeyError, TypeError) as exc:
        raise ValueError(f"invalid Lua report {report}: {exc}") from exc


def lua_identity(test: dict) -> str:
    # Matches TestCase::FullName, which the inventory reports.
    suite = "::".join(test.get("suite", []))
    return f"{suite} > {test['name']}" if suite else test["name"]


def load_lua_timings(run_dir: Path) -> dict[str, float]:
    timings: dict[str, float] = {}
    for report in sorted(run_dir.glob("lua*.json")):
        try:
            tests = read_lua_results(report)
        except ValueError:
            continue
        for test in tests:
            if test["status"] == "skipped":
                continue
            seconds = test.get("duration")
            if (
                not isinstance(seconds, (int, float))
                or not math.isfinite(seconds)
                or seconds < 0
            ):
                continue
            identity = lua_identity(test)
            timings[identity] = max(seconds / 1000, timings.get(identity, 0.0))
    return timings


def plan_lua_files(
    expected: list[tuple[str, str]], timings: dict[str, float], count: int
) -> list[list[str]]:
    weights: dict[str, float] = {}
    for identity, source in expected:
        weights[source] = weights.get(source, 0.0) + timings.get(identity, 1.0)
    return balance(weights, count)


def write_lua_files(out_dir: Path, plan: list[list[str]]) -> list[Path]:
    files = []
    for index, sources in enumerate(plan):
        path = (out_dir / f"lua{index}.files.txt").resolve()
        path.write_text(
            "".join(f"{source}\n" for source in sorted(sources)), encoding="utf-8"
        )
        files.append(path)
    return files


def validate_lua_coverage(expected: list[tuple[str, str]], reports: list[Path]) -> None:
    actual: list[str] = []
    for report in reports:
        actual.extend(
            lua_identity(test)
            for test in read_lua_results(report)
            if test["status"] != "skipped"
        )
    counts = Counter(actual)
    expected_counts = Counter(identity for identity, _source in expected)
    missing = sorted(expected_counts.keys() - counts.keys())
    unexpected = sorted(counts.keys() - expected_counts.keys())
    miscounted = sorted(
        name
        for name, count in counts.items()
        if name in expected_counts and count != expected_counts[name]
    )
    if not expected or missing or unexpected or miscounted:
        details = []
        for label, names in (
            ("missing", missing),
            ("unexpected", unexpected),
            ("count mismatch", miscounted),
        ):
            if names:
                details.append(f"{label}: {', '.join(names)}")
        raise ValueError("Lua shard coverage mismatch (" + "; ".join(details) + ")")


def build_jobs(
    args,
    out_dir: Path,
    temp_root: Path,
    native_cases: list[Path] | None = None,
    lua_files: list[Path] | None = None,
    native: bool = True,
) -> list[Job]:
    base = {
        key: value
        for key, value in os.environ.items()
        if key not in SELECTION_VARIABLES
    }
    prefix = f"{args.database}_p{os.getpid()}"
    passthrough = lua_arguments(args)
    jobs: list[Job] = []
    for index in range(args.shards if native else 0):
        environment = dict(base)
        environment["BAHAMUT_TEST_SKIP_LUA"] = "1"
        if native_cases is not None:
            # The cases come from the filtered inventory, so no filter is passed.
            environment["BAHAMUT_TEST_NATIVE_CASES"] = str(native_cases[index])
        else:
            environment["BAHAMUT_TEST_NATIVE_SHARD"] = f"{index}/{args.shards}"
            if args.native_filter:
                environment["BAHAMUT_TEST_NATIVE_FILTER"] = args.native_filter
        report = (out_dir / f"native{index}.xml").resolve()
        clear_native_report(report)
        environment["BAHAMUT_TEST_NATIVE_REPORT"] = str(report)
        # Native cases take their selection from the environment, not argv.
        jobs.append(
            Job(
                f"native{index}",
                f"{prefix}_shard{index}",
                environment,
                [],
                out_dir / f"native{index}.log",
                report,
            )
        )
    for index, files in enumerate(lua_files or []):
        if not files.read_text(encoding="utf-8").strip():
            continue
        environment = dict(base)
        environment["BAHAMUT_TEST_SKIP_NATIVE"] = "1"
        environment["BAHAMUT_TEST_LUA_FILES"] = str(files)
        report = (out_dir / f"lua{index}.json").resolve()
        report.unlink(missing_ok=True)
        jobs.append(
            Job(
                f"lua{index}",
                f"{prefix}_lua{index}",
                environment,
                [*passthrough, "--output", str(report)],
                out_dir / f"lua{index}.log",
                report,
            )
        )
    for job in jobs:
        database.ValidateIdentifier(job.database, "clone database")
        temp = temp_root / job.name
        temp.mkdir()
        job.environment["BAHAMUT_NETWORK_SQL_DATABASE"] = job.database
        job.environment["TMP"] = str(temp)
        job.environment["TEMP"] = str(temp)
        job.environment["TMPDIR"] = str(temp)
    return jobs


def stop_jobs(jobs: list[Job]) -> None:
    for job in jobs:
        if job.process is not None and job.process.poll() is None:
            job.process.terminate()
    for job in jobs:
        if job.process is not None:
            job.process.wait()


def run_jobs(exe: Path, jobs: list[Job]) -> None:
    try:
        for job in jobs:
            with job.log.open("wb") as handle:
                job.started = time.monotonic()
                job.process = subprocess.Popen(
                    [str(exe), *job.arguments],
                    cwd=REPO_ROOT,
                    env=job.environment,
                    stdout=handle,
                    stderr=subprocess.STDOUT,
                )
        pending = list(jobs)
        while pending:
            time.sleep(2)
            for job in list(pending):
                code = job.process.poll()
                if code is None:
                    continue
                job.returncode = code
                job.finished = time.monotonic()
                pending.remove(job)
                status = "ok" if code == 0 else f"FAILED ({code})"
                print(
                    f"{job.name}: {status} in {job.finished - job.started:.0f} s - {summary_line(job.log)}",
                    flush=True,
                )
    except BaseException:
        stop_jobs(jobs)
        raise


def unit_command(unit_exe: Path, args, *options: str) -> list[str]:
    """Catch2 command line selecting the same native filter as the shards."""
    command = [str(unit_exe), *options]
    if args.native_filter:
        command.append(args.native_filter)
    return command


def list_unit_cases(unit_exe: Path, args, out_dir: Path) -> list[str]:
    """List the unit cases the native filter selects; none is a valid answer."""
    report = (out_dir / "unit-inventory.xml").resolve()
    log = out_dir / "unit-inventory.log"
    clear_native_report(report)
    command = unit_command(
        unit_exe,
        args,
        "--list-tests",
        "--colour-mode",
        "none",
        "--reporter",
        f"xml::out={report}",
    )
    with log.open("wb") as handle:
        completed = subprocess.run(
            command,
            cwd=REPO_ROOT,
            env=unit_environment(),
            stdout=handle,
            stderr=subprocess.STDOUT,
            check=False,
        )
    if completed.returncode != 0:
        raise ValueError(
            f"unit inventory process failed ({completed.returncode}); see {log}"
        )
    names = _parse_native_report(report, listing=True)
    if len(names) != len(set(names)):
        raise ValueError("unit inventory contains duplicate test cases")
    return names


def unit_environment() -> dict[str, str]:
    return {
        key: value
        for key, value in os.environ.items()
        if key not in SELECTION_VARIABLES
    }


def run_unit_tests(unit_exe: Path, args, out_dir: Path, expected: list[str]) -> int:
    """Run the selected database-free unit cases once; no cases selected is a pass."""
    if not expected:
        return 0
    environment = unit_environment()
    report = (out_dir / "unit.xml").resolve()
    clear_native_report(report)
    command = unit_command(
        unit_exe,
        args,
        "--reporter",
        "console",
        "--reporter",
        f"xml::out={report}",
    )
    log = out_dir / "unit.log"
    started = time.monotonic()
    with log.open("wb") as handle:
        code = subprocess.run(
            command,
            cwd=REPO_ROOT,
            env=environment,
            stdout=handle,
            stderr=subprocess.STDOUT,
        ).returncode
    try:
        validate_native_coverage(expected, [report])
    except ValueError as exc:
        print(f"unit coverage failed: {exc}", file=sys.stderr)
        code = code or 1
    status = "ok" if code == 0 else f"FAILED ({code})"
    print(
        f"unit: {status} in {time.monotonic() - started:.0f} s - {summary_line(log)}",
        flush=True,
    )
    return code


def run(args) -> int:
    exe = (REPO_ROOT / args.exe).resolve()
    if not exe.is_file():
        raise database.DbToolError(f"missing test executable: {exe}")
    database.ValidateIdentifier(args.database, "database")
    if args.shards < 1:
        raise database.DbToolError("--shards must be at least 1")
    if args.lua_shards < 0:
        raise database.DbToolError("--lua-shards must be non-negative")
    lua_arguments(args)
    unit_exe = exe.with_name(UNIT_EXE_NAME + exe.suffix)
    if not unit_exe.is_file():
        raise database.DbToolError(f"missing unit test executable: {unit_exe}")

    settings = database.LoadDatabaseSettings()
    out_dir = (
        Path(args.out).resolve()
        if args.out
        else REPO_ROOT
        / "out"
        / "parallel-tests"
        / datetime.now().strftime("%Y%m%d-%H%M%S")
    )
    out_dir.mkdir(parents=True, exist_ok=True)
    try:
        unit_expected = list_unit_cases(unit_exe, args, out_dir)
    except ValueError as exc:
        print(f"unit coverage preflight failed: {exc}", file=sys.stderr)
        return 1
    args.timings_dir = find_timings(args, out_dir)
    # libzmq on Windows places AF_UNIX signaler sockets under TMP, and those
    # paths fail past 108 characters, so temp roots stay short.
    with tempfile.TemporaryDirectory(
        prefix="bt", ignore_cleanup_errors=True
    ) as temp_root:
        shard_code = run_with_temp(
            args, exe, settings, out_dir, Path(temp_root), len(unit_expected)
        )
    unit_code = run_unit_tests(unit_exe, args, out_dir, unit_expected)
    return 1 if shard_code or unit_code else 0


def run_with_temp(
    args,
    exe: Path,
    settings: database.DatabaseSettings,
    out_dir: Path,
    temp_root: Path,
    unit_cases: int = 0,
) -> int:
    started = time.monotonic()
    try:
        expected = preflight_native_inventory(exe, args, out_dir)
    except ValueError as exc:
        print(f"native coverage preflight failed: {exc}", file=sys.stderr)
        return 1
    if not expected and not unit_cases:
        print("native coverage preflight selected no test cases", file=sys.stderr)
        return 1
    if not expected:
        print("no bahamut_test cases selected; unit cases only", flush=True)

    part = getattr(args, "part", (1, 1))
    split = part[1] > 1
    if split and expected:
        selected = len(expected)
        expected = select_native_part(expected, part)
        print(
            f"part {part[0]}/{part[1]}: {len(expected)} of {selected} native cases",
            flush=True,
        )

    timings_dir = getattr(args, "timings_dir", None)
    native_cases = None
    for stale in out_dir.glob("native*.cases.txt"):
        stale.unlink()
    plan = (
        plan_native_cases(expected, load_native_timings(timings_dir), args.shards)
        if timings_dir is not None and expected
        else None
    )
    if plan is None and split and expected:
        # Catch2 count shards always cover the whole inventory.
        if any(catch_case_spec(name) is None for name in expected):
            print("--part needs case names a Catch2 spec can express", file=sys.stderr)
            return 1
        plan = [expected[index :: args.shards] for index in range(args.shards)]
    if plan is not None:
        native_cases = write_native_cases(out_dir, plan)
        try:
            verify_native_cases(exe, out_dir, plan, native_cases)
        except ValueError as exc:
            if split:
                print(f"native case files rejected: {exc}", file=sys.stderr)
                return 1
            print(f"native case files rejected, using count shards: {exc}", flush=True)
            native_cases = None
    if expected:
        print(
            "native shards "
            + (
                f"balanced by {timings_dir}"
                if native_cases and timings_dir is not None
                else "split by case count"
            ),
            flush=True,
        )

    lua_expected = []
    lua_files = None
    if lua_shard_count(args):
        try:
            lua_expected = preflight_lua_inventory(exe, args, out_dir)
        except ValueError as exc:
            print(f"Lua coverage preflight failed: {exc}", file=sys.stderr)
            return 1
        if split:
            lua_expected = select_lua_part(lua_expected, part)
        lua_timings = load_lua_timings(timings_dir) if timings_dir is not None else {}
        lua_plan = plan_lua_files(lua_expected, lua_timings, lua_shard_count(args))
        lua_files = write_lua_files(out_dir, lua_plan)
        print(
            f"Lua files balanced across {sum(bool(group) for group in lua_plan)} shards",
            flush=True,
        )
    jobs = (
        build_jobs(args, out_dir, temp_root, native_cases, lua_files)
        if expected
        else build_jobs(args, out_dir, temp_root, None, lua_files, native=False)
    )
    if not jobs:
        return 0
    clones = [job.database for job in jobs]
    created: list[str] = []

    mariadb = database.ImportMariaDb()
    try:
        try:
            clone_started = time.monotonic()
            create_clones(settings, args.database, clones, created)
        except mariadb.Error as exc:
            raise database.DbToolError(f"database clone failed: {exc}") from exc
        print(
            f"cloned {args.database} into {len(clones)} databases in {time.monotonic() - clone_started:.1f} s",
            flush=True,
        )
        run_jobs(exe, jobs)
    finally:
        if not args.keep_databases and created:
            drop_databases(settings, created)

    failed = [job for job in jobs if job.returncode != 0]
    native = [job for job in jobs if job.name.startswith("native")]
    try:
        if expected:
            validate_native_coverage(
                expected,
                [job.report for job in native if job.report is not None],
            )
    except ValueError as exc:
        print(f"native coverage failed: {exc}", file=sys.stderr)
        failed = failed or native
    lua = [job for job in jobs if job.name.startswith("lua")]
    coverage_failed = False
    if lua_expected:
        try:
            validate_lua_coverage(
                lua_expected, [job.report for job in lua if job.report is not None]
            )
            print(
                f"Lua coverage: {len(lua_expected)} tests matched the inventory",
                flush=True,
            )
        except ValueError as exc:
            print(f"Lua coverage failed: {exc}", file=sys.stderr)
            coverage_failed = True
    print(f"total {time.monotonic() - started:.0f} s; logs in {out_dir}")
    for job in failed:
        print(f"failed: {job.name} ({job.log})")
    return 1 if failed or coverage_failed else 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument(
        "--database",
        required=True,
        help="source test database to clone; it is only read",
    )
    parser.add_argument(
        "--shards", type=int, default=DEFAULT_SHARDS, help="native shard processes"
    )
    parser.add_argument(
        "--exe",
        default=str(DEFAULT_EXE),
        help="bahamut_test path relative to the repo root",
    )
    parser.add_argument(
        "--out", help="console log directory (default out/parallel-tests/<timestamp>)"
    )
    parser.add_argument(
        "--native-filter", help="Catch2 test spec applied to every shard"
    )
    parser.add_argument("--no-lua", action="store_true", help="run native shards only")
    parser.add_argument(
        "--lua-shards",
        type=int,
        default=DEFAULT_LUA_SHARDS,
        help="Lua shard processes (default 3, 0 disables Lua)",
    )
    parser.add_argument(
        "--part",
        type=parse_part,
        default=(1, 1),
        metavar="K/N",
        help="run only the K-th of N disjoint parts of the suite",
    )
    parser.add_argument(
        "--timings",
        default="auto",
        help="earlier run directory to balance by; 'auto' takes the newest under "
        "out/parallel-tests, 'none' uses test counts",
    )
    parser.add_argument(
        "--keep-databases", action="store_true", help="keep the clones for inspection"
    )
    parser.add_argument(
        "test_args",
        nargs=argparse.REMAINDER,
        help="arguments after -- go to each Lua process; --output is reserved",
    )
    args = parser.parse_args(argv)
    try:
        return run(args)
    except database.DbToolError as exc:
        print(f"parallel_tests: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
