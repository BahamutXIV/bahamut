"""Run Bahamut's public repository sanity checks."""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
from pathlib import Path

from tools.ci.sanity_checks import general, git, markdown


ROOT = Path(__file__).resolve().parents[3]


def tracked_files(base: str | None) -> list[Path]:
    if base:
        command = [
            "git",
            "diff",
            "--name-only",
            "--diff-filter=ACMR",
            f"{base}...HEAD",
        ]
    else:
        command = ["git", "ls-files"]
    result = subprocess.run(
        command, cwd=ROOT, check=True, capture_output=True, text=True
    )
    return [
        ROOT / line for line in result.stdout.splitlines() if (ROOT / line).is_file()
    ]


def run(label: str, command: list[str]) -> bool:
    print(f"\n{label}")
    print("-" * len(label))
    result = subprocess.run(command, cwd=ROOT, check=False)
    return result.returncode == 0


def run_findings(label: str, findings: list[str]) -> bool:
    print(f"\n{label}")
    print("-" * len(label))
    if findings:
        print("\n".join(findings))
        return False
    print("OK")
    return True


def run_title_check() -> bool:
    title = os.environ.get(git.TITLE_ENV)
    if title is None:
        print("\nPull Request Title\n------------------")
        print(f"skipped: {git.TITLE_ENV} is not set")
        return True
    return run_findings("Pull Request Title", git.check(title))


def require_tool(name: str) -> bool:
    if shutil.which(name):
        return True
    print(f"required tool is not on PATH: {name}", file=sys.stderr)
    return False


def clang_format(paths: list[Path]) -> bool:
    files = [
        str(path.relative_to(ROOT))
        for path in paths
        if path.suffix.lower() in {".cpp", ".h", ".hpp"}
        and path.relative_to(ROOT).parts[0] == "src"
    ]
    if not files:
        return True
    if not require_tool("clang-format"):
        return False
    # A list, not a generator, so every chunk reports instead of stopping early.
    return all(
        [
            run(
                "Clang Format",
                ["clang-format", "--dry-run", "--Werror", *files[index : index + 50]],
            )
            for index in range(0, len(files), 50)
        ]
    )


def ruff(paths: list[Path], base: str | None) -> bool:
    if not require_tool("ruff"):
        return False
    if base:
        files = [str(path.relative_to(ROOT)) for path in paths if path.suffix == ".py"]
    else:
        files = ["tools", "src/test/python"]
    if not files:
        return True
    return run("Ruff", ["ruff", "check", "--no-cache", *files]) and run(
        "Ruff Format", ["ruff", "format", "--check", "--no-cache", *files]
    )


def shellcheck(paths: list[Path], base: str | None) -> bool:
    candidates = {
        ".githooks/pre-commit",
        ".githooks/pre-push",
        "docker/entrypoint.sh",
        "tools/deploy.sh",
    }
    changed = {
        path.relative_to(ROOT).as_posix()
        for path in paths
        if path.relative_to(ROOT).as_posix() in candidates
    }
    if not base:
        changed = candidates
    if not changed:
        return True
    if not require_tool("shellcheck"):
        return False
    return run(
        "ShellCheck",
        [
            "shellcheck",
            "-x",
            "--source-path=SCRIPTDIR",
            "-S",
            "warning",
            *sorted(changed),
        ],
    )


def main(argv: list[str] | None = None) -> int:
    args = sys.argv[1:] if argv is None else argv
    if len(args) > 1:
        print("usage: python -m tools.ci.sanity_checks [base-ref]", file=sys.stderr)
        return 2

    base = args[0] if args else None
    paths = tracked_files(base)
    checks = [
        run_title_check(),
        run_findings("General", general.check(ROOT, paths)),
        run_findings("Markdown", markdown.check(ROOT, paths)),
        run("Generated Tables", [sys.executable, "-m", "tools.codegen", "--check"]),
        run(
            "Constant Parity", [sys.executable, "-m", "tools.ci.check_constant_parity"]
        ),
        run(
            "Client Dialogue",
            [sys.executable, "-m", "tools.ci.check_client_dialogue"],
        ),
        run("Packet Tree", [sys.executable, "-m", "tools.ci.check_packet_tree"]),
        run("MapObj Replay", [sys.executable, "-m", "tools.ci.check_mapobj_replay"]),
        run(
            "Lua Globals",
            [
                sys.executable,
                "-m",
                "tools.ci.check_lua_globals",
                "scripts",
                "--exclude",
                "scripts/tests",
            ],
        ),
        run(
            "Module Lua Globals",
            [sys.executable, "-m", "tools.ci.check_lua_globals", "modules"],
        ),
        run(
            "Lua Returns",
            [sys.executable, "-m", "tools.ci.check_lua_returns", "scripts"],
        ),
        run(
            "Lua Binding Usage",
            [sys.executable, "-m", "tools.ci.sanity_checks.lua_binding_usage", "."],
        ),
        run("Lua Semicolons", [sys.executable, "-m", "tools.ci.check_lua_semicolons"]),
        run("SQL", [sys.executable, "-m", "tools.ci.sanity_checks.sql"]),
        clang_format(paths),
        run("Lua Format", [sys.executable, "-m", "tools.format_lua", "check"]),
        run(
            "Lua Formatter Tests",
            [
                sys.executable,
                "-m",
                "unittest",
                "tools.ci.sanity_checks.test_format_lua",
            ],
        ),
        run(
            "Client Dialogue Tests",
            [
                sys.executable,
                "-m",
                "unittest",
                "tools.ci.sanity_checks.test_client_dialogue",
            ],
        ),
        ruff(paths, base),
        shellcheck(paths, base),
    ]

    if all(checks):
        print("\nAll sanity checks passed.")
        return 0
    print("\nSanity checks failed.", file=sys.stderr)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
