#!/usr/bin/env python3
"""Configure and build Bahamut with CMake presets. Defaults to Release in build/.

Runs from the repository root:
    cmake --preset <configure preset>
    cmake --build --preset <build preset> [--target <target>]

On Windows, Visual Studio discovers its compiler. For known Ninja generators,
the wrapper reuses the developer shell or loads x64 MSVC through vswhere.
CMake selects Python unless --python supplies an executable.

Ordinary builds do not run tests or database commands. --launch builds Release
services, checks the database with CMake's Python, then starts the stack.

Examples:
    python tools/build.py                       # configure and build Release
    python tools/build.py --preset debug        # configure and build Debug
    python tools/build.py --target bahamut_map   # build just the map server
    python tools/build.py --build-only          # skip configuration
    python tools/build.py --parallel 2          # at most two compiler processes
    python tools/build.py --python "C:/Python312/python.exe"
    python tools/build.py --launch              # build, check, then launch
"""

import argparse
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path


# Visual Studio compiles one source at a time unless the build names a job
# count, so the wrapper always passes one.
DEFAULT_PARALLEL = 3
SERVICE_TARGETS = ("bahamut_auth", "bahamut_lobby", "bahamut_world", "bahamut_map")


class BuildError(Exception):
    def __init__(self, message, returncode=1):
        super().__init__(message)
        self.returncode = returncode


def run(cmd, cwd, env) -> int:
    print("+ " + subprocess.list2cmdline(cmd), flush=True)
    try:
        return subprocess.run(cmd, cwd=cwd, env=env).returncode
    except OSError as error:
        raise BuildError(
            f"Could not start {cmd[0]}: {error}. Check that executable and its PATH."
        ) from error


def parallel_jobs(requested, env):
    """Return the build job count: --parallel, else the environment, else the default."""
    if requested:
        return requested
    try:
        inherited = int(env.get("CMAKE_BUILD_PARALLEL_LEVEL", ""))
    except ValueError:
        return DEFAULT_PARALLEL
    return inherited if inherited > 0 else DEFAULT_PARALLEL


def positive_int(text):
    try:
        value = int(text)
    except ValueError:
        value = 0
    if value < 1:
        raise argparse.ArgumentTypeError(f"{text!r} is not a positive job count")
    return value


def arguments(argv):
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument(
        "-p",
        "--preset",
        default="default",
        help="CMake build preset. Default: default (Release).",
    )
    parser.add_argument(
        "-t", "--target", help="Build one target instead of everything."
    )
    parser.add_argument(
        "-j",
        "--parallel",
        type=positive_int,
        metavar="N",
        help=(
            "Parallel build jobs. Default: CMAKE_BUILD_PARALLEL_LEVEL when set, "
            f"otherwise {DEFAULT_PARALLEL}."
        ),
    )
    parser.add_argument(
        "--build-only", action="store_true", help="Build an existing configured tree."
    )
    parser.add_argument(
        "--python", help="Python executable to select explicitly at configure time."
    )
    parser.add_argument(
        "--launch",
        action="store_true",
        help="Build Release services, check the database, then launch.",
    )
    args = parser.parse_args(argv)
    if args.launch and (args.target or args.build_only or args.preset != "default"):
        parser.error(
            "--launch requires --preset default and cannot use --target or --build-only"
        )
    return args


def preset_metadata(repo_root, preset):
    """Read fields declared in CMakePresets.json. CMake resolves inherited presets."""
    data = json.loads((repo_root / "CMakePresets.json").read_text(encoding="utf-8"))
    build = next((p for p in data.get("buildPresets", []) if p["name"] == preset), {})
    configure_name = build.get("configurePreset")
    configure = next(
        (p for p in data.get("configurePresets", []) if p["name"] == configure_name), {}
    )
    binary_dir = configure.get("binaryDir", "")
    if binary_dir.startswith("${sourceDir}/"):
        binary_dir = str(repo_root / binary_dir[len("${sourceDir}/") :])
    tree = (
        Path(binary_dir)
        if binary_dir and "$" not in binary_dir and Path(binary_dir).is_absolute()
        else None
    )
    configuration = build.get("configuration") or configure.get(
        "cacheVariables", {}
    ).get("CMAKE_BUILD_TYPE")
    if not isinstance(configuration, str) or "$" in configuration:
        configuration = None
    generator = configure.get("generator")
    if generator and "$" in generator:
        generator = None
    return configure_name, tree, configuration, generator


def read_cache(tree):
    cache = {}
    if tree and (tree / "CMakeCache.txt").is_file():
        for line in (tree / "CMakeCache.txt").read_text(encoding="utf-8").splitlines():
            if (
                line
                and not line.startswith(("#", "//"))
                and "=" in line
                and ":" in line.split("=", 1)[0]
            ):
                key, value = line.split("=", 1)
                cache[key.split(":", 1)[0]] = value
    return cache


def multi_config(cache):
    return bool(cache.get("CMAKE_CONFIGURATION_TYPES")) or cache.get(
        "CMAKE_GENERATOR", ""
    ).startswith(("Visual Studio", "Ninja Multi-Config", "Xcode"))


def guard_cache(cache, repo_root, tree, configuration, build_only, reconfigure):
    if tree is None:
        print(
            "Tree is CMake-owned; Python-side cache and output checks are unavailable."
        )
        return
    if not cache:
        if build_only:
            raise BuildError(
                f"No configured cache at {tree}. Configure first: {reconfigure}"
            )
        return
    source = cache.get("CMAKE_HOME_DIRECTORY")
    if not source or Path(source).resolve() != repo_root.resolve():
        raise BuildError(
            f"Cache at {tree} belongs to {source or 'an unknown source'}. Select a separate binaryDir for this checkout and configure it."
        )
    if (
        build_only
        and configuration
        and not multi_config(cache)
        and cache.get("CMAKE_BUILD_TYPE") != configuration
    ):
        raise BuildError(
            f"Cache at {tree} has {cache.get('CMAKE_BUILD_TYPE') or 'no configuration'}, requested {configuration}. Reconfigure: {reconfigure}"
        )


def select_python(value, env):
    selected = shutil.which(value, path=env.get("PATH"))
    if not selected:
        raise BuildError(
            f"Python executable {value!r} is unavailable. Use --python with the full path to an installed Python executable."
        )
    selected = str(Path(selected).resolve())
    result = subprocess.run(
        [selected, "-c", "import sys; print(sys.executable)"],
        env=env,
        capture_output=True,
        text=True,
    )
    if result.returncode:
        raise BuildError(
            f"Python executable {selected} failed validation ({result.returncode}). Use --python with a working Python installation.",
            result.returncode,
        )
    return selected


def configured_python(cache, explicit, reconfigure):
    selected = cache.get("BAHAMUT_PYTHON_EXECUTABLE")
    if not selected or not Path(selected).is_file():
        raise BuildError(
            f"Configured BAHAMUT_PYTHON_EXECUTABLE is missing or unavailable. Refresh CMake's Python selection: {reconfigure}"
        )
    if explicit and Path(selected).resolve() != Path(explicit).resolve():
        raise BuildError(
            f"Configured Python is {selected}, requested {explicit}. Reconfigure: {reconfigure}"
        )
    return selected


def developer_environment(generator, env):
    if sys.platform != "win32" or not generator or not generator.startswith("Ninja"):
        return env
    if shutil.which("cl", path=env.get("PATH")):
        selected = env
    else:
        vswhere = (
            Path(
                env.get(
                    "PROGRAMFILES(X86)",
                    env.get("ProgramFiles(x86)", "C:/Program Files (x86)"),
                )
            )
            / "Microsoft Visual Studio/Installer/vswhere.exe"
        )
        remedy = "Install Visual Studio C++ build tools and a Windows SDK, then retry from an x64 Developer PowerShell."
        if not vswhere.is_file():
            raise BuildError(
                f"{generator} needs an MSVC environment; vswhere is missing at {vswhere}. {remedy}"
            )
        result = subprocess.run(
            [
                str(vswhere),
                "-latest",
                "-products",
                "*",
                "-requires",
                "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                "-property",
                "installationPath",
            ],
            env=env,
            capture_output=True,
            text=True,
        )
        install = result.stdout.strip()
        script = Path(install) / "Common7/Tools/VsDevCmd.bat"
        if result.returncode or not install or not script.is_file():
            raise BuildError(
                f"No installed MSVC developer environment was found. {remedy}",
                result.returncode or 1,
            )
        # Only the environment bootstrap uses cmd. Build commands remain argument lists.
        result = subprocess.run(
            [
                env.get("COMSPEC", "cmd.exe"),
                "/d",
                "/s",
                "/c",
                "call",
                str(script),
                "-arch=x64",
                "-host_arch=x64",
                "-no_logo",
                ">nul",
                "&&",
                "set",
            ],
            env=env,
            capture_output=True,
            text=True,
            errors="replace",
        )
        if result.returncode:
            raise BuildError(
                f"VsDevCmd failed ({result.returncode}) at {script}: {result.stderr.strip()}. {remedy}",
                result.returncode,
            )
        selected = dict(env)
        for line in result.stdout.splitlines():
            if "=" in line and not line.startswith("="):
                key, value = line.split("=", 1)
                # Windows environment names are case insensitive, including PATH.
                for old in list(selected):
                    if old.upper() == key.upper():
                        del selected[old]
                selected[key.upper()] = value
        if not shutil.which("cl", path=selected.get("PATH")):
            raise BuildError(f"VsDevCmd did not provide cl.exe. {remedy}")
        print(f"MSVC environment: {script}")
    if not shutil.which("ninja", path=selected.get("PATH")):
        raise BuildError(
            "Ninja is unavailable in the selected toolchain. Install Ninja or select a Visual Studio configure preset, then retry."
        )
    return selected


def main(argv=None) -> int:
    args = arguments(argv)
    repo_root = Path(__file__).resolve().parent.parent
    try:
        configure, tree, configuration, generator = preset_metadata(
            repo_root, args.preset
        )
        targets = list(SERVICE_TARGETS) if args.launch else [args.target]
        print(
            f"Preset: {args.preset}; configure: {configure or 'CMake-owned'}; configuration: {configuration or 'CMake-owned'}"
        )
        print(
            f"Tree: {tree or 'CMake-owned'}; targets: {args.target or ('services' if args.launch else 'all')}; Python: {args.python or 'CMake-selected'}",
            flush=True,
        )
        if args.launch and (
            tree is None
            or tree.resolve() != (repo_root / "build").resolve()
            or configuration != "Release"
        ):
            raise BuildError(
                "--launch needs the canonical ${sourceDir}/build default tree and Release configuration to verify configured Python and the services selected by dbtool."
            )
        env = dict(os.environ)
        if not shutil.which("cmake", path=env.get("PATH")):
            raise BuildError(
                "CMake is unavailable. Install CMake 3.21 or newer, add its bin directory to PATH, then retry this command."
            )
        explicit = select_python(args.python, env) if args.python else None
        retry = ["python", "tools/build.py", "--preset", args.preset]
        if explicit:
            retry += ["--python", explicit]
        if args.target:
            retry += ["--target", args.target]
        reconfigure = subprocess.list2cmdline(retry)
        cache = read_cache(tree)
        guard_cache(cache, repo_root, tree, configuration, args.build_only, reconfigure)
        if args.build_only and tree:
            configured_python(cache, explicit, reconfigure)
            if generator and cache.get("CMAKE_GENERATOR") != generator:
                raise BuildError(
                    f"Cached generator is {cache.get('CMAKE_GENERATOR')}, requested {generator}. Configure a separate binaryDir with the requested generator."
                )
        if tree is None and explicit:
            print(
                "Explicit Python cache agreement cannot be verified for this CMake-owned tree."
            )
        env = developer_environment(
            generator or cache.get("CMAKE_GENERATOR") or env.get("CMAKE_GENERATOR"), env
        )
        if not args.build_only:
            if not configure:
                raise BuildError(
                    f"Configure mapping for {args.preset} is CMake-owned. Run cmake --preset <configure-name>, then python tools/build.py --preset {args.preset} --build-only."
                )
            command = ["cmake", "--preset", configure]
            if explicit:
                command.append(f"-DPython3_EXECUTABLE={explicit}")
            rc = run(command, repo_root, env)
            if rc:
                print(
                    f"Configure failed ({rc}). Fix the CMake diagnostic above, using ext/README.md for dependency root overrides, then retry: {subprocess.list2cmdline(command)}"
                )
                return rc
            cache = read_cache(tree)
            guard_cache(cache, repo_root, tree, configuration, True, reconfigure)
        python = configured_python(cache, explicit, reconfigure) if tree else None
        if tree:
            print(
                f"Generator: {cache.get('CMAKE_GENERATOR')}; configured Python: {python}"
            )
            env = developer_environment(cache.get("CMAKE_GENERATOR"), env)
        jobs = parallel_jobs(args.parallel, env)
        print(f"Parallel jobs: {jobs}", flush=True)
        command = ["cmake", "--build", "--preset", args.preset, "--parallel", str(jobs)]
        if args.launch or args.target:
            command += ["--target", *targets]
        rc = run(command, repo_root, env)
        if rc:
            print(
                f"Build failed ({rc}) for {args.preset} at {tree or 'the CMake-owned tree'}. Fix the build diagnostic above, then retry: {subprocess.list2cmdline(command)}"
            )
            return rc
        if not args.launch:
            return 0
        rc = run([python, "tools/dbtool.py", "check"], repo_root, env)
        if rc:
            retry = subprocess.list2cmdline([python, "tools/dbtool.py", "check"])
            if sys.platform == "win32":
                retry = "& " + retry
            print(
                f"Database check failed ({rc}). Correct the target/settings reported by dbtool, then retry: {retry}"
            )
            return rc
        return run(
            [python, "tools/dbtool.py", "launch", "--config", "Release"], repo_root, env
        )
    except (BuildError, OSError, ValueError) as error:
        print(f"Build prerequisite failed: {error}", file=sys.stderr)
        return getattr(error, "returncode", 1)


if __name__ == "__main__":
    sys.exit(main())
