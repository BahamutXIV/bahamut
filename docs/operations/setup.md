# Setup

Reference for the build wrapper, build directories, Python selection, and
database tooling. For the shortest first run, read
[getting started](../getting-started.md). Retail client, capture, replay, and
deployed host validation use separate manual tracks.

## Requirements

- CMake 3.21 or newer.
- A C++20 compiler. On Windows, use Visual Studio 2022 C++ build tools with
  an x64 toolchain and Windows SDK.
- PowerShell on Windows.
- Python 3.14, the version CI uses, for CMake code generation,
  `tools\dbtool.py` and Python-backed tests.
- PyYAML, Jinja2 and jsonschema in CMake's selected Python interpreter for
  native code generation. `tools/requirements.txt` lists them.
- The tracked `ext/` dependency drops, or equivalent local roots configured
  through the documented CMake variables.
- Git and network access for the first configure, which downloads the Catch2
  test framework from GitHub for the test targets.
- On Windows, clone to a reasonably short path. MSVC's build tooling can
  exceed the 260-character path limit under a deep clone directory and fail
  with FileTracker FTK1011 errors.

Native dependency roots default to the tracked `ext/` tree. The
[dependency inventory](../../ext/README.md#build-roots) owns the complete root
table. Set a CMake root with `-DBAHAMUT_LUAJIT_ROOT=<path>` when configuring.
Windows LuaJIT, OpenSSL crypto and MariaDB Connector/C drops must
include their runtime DLLs as well as headers and import libraries. Configure
fails if a required runtime DLL is missing. MariaDB Connector/C is required on
every platform.

CMake cache entries:

| Entry | Default | Effect |
|---|---|---|
| `BAHAMUT_WARNINGS_AS_ERRORS` | ON | Compiler warnings in first-party code fail the build. The Linux CI, macOS CI and Docker presets set it OFF |
| `BAHAMUT_EXT_DIR` | `ext/` | Parent of the default dependency roots |
| `BAHAMUT_<NAME>_ROOT` | Per dependency | One root each for MariaDB, LuaJIT, Asio, OpenSSL, fmt, spdlog, PCG and yaml-cpp. The [dependency inventory](../../ext/README.md#build-roots) lists each default directory, including ZeroMQ |
| `BAHAMUT_PYTHON_EXECUTABLE` | CMake's Python | Output only, see [Python](#python) |

## Configure and build

Build Release from the repository root:

```powershell
python tools/build.py
```

The wrapper configures with CMake, then builds. It reports the preset,
configuration, targets, build directory and selected Python.
Normal builds do not run tests or database commands. The wrapper builds with
three parallel jobs. Set `--parallel N` or `CMAKE_BUILD_PARALLEL_LEVEL` to
change that. `--parallel` wins when both are set.

On Windows, use normal PowerShell or Developer PowerShell. Visual Studio
discovers its compiler without `cl.exe` on PATH. For a known Ninja generator,
the wrapper reuses the developer shell or loads the installed x64 MSVC
environment through `vswhere` and `VsDevCmd`. Ninja must be available there.

Choose Debug, build one target, or skip configuration:

```powershell
python tools/build.py --preset debug
python tools/build.py --target bahamut_map
python tools/build.py --build-only
```

To run CMake directly:

```powershell
cmake --preset default
cmake --build --preset default
```

Visual Studio builds compile up to the `--parallel` count of sources at once
across all projects. Without `--parallel`, they compile one source at a time.

### Build directories

The `default` and `debug` presets both use `build/`. Single-config generators
require reconfiguration when switching between Release and Debug. Visual Studio
and Ninja Multi-Config can build both configurations from one directory.

Visual Studio and Ninja Multi-Config put executables and runtime libraries in
`build/bin/Release` or `build/bin/Debug`. Ninja puts them in `build/bin`.
Put temporary builds under the ignored `out/builds/` directory. The root
`build-linux` directory is reserved for the Docker preset.

`CMakePresets.json` defines the repository presets. CMake selects the generator.
CI uses the `ci-windows` and `ci-linux` presets. The Docker build uses the
`docker` preset. The macOS CI legs use the `ci-macos` preset, but macOS is not a
supported server platform. The `ci-*` presets optimize Debug builds, and the
local `debug` preset does not.

The map, world and test targets precompile their standard-library and
third-party headers. The CI and Docker presets set
`CMAKE_DISABLE_PRECOMPILE_HEADERS=ON` because their compiler caches cannot
reuse those compiles. Set it for a local tree that needs the same check.

### Python

CMake selects Python using its preset and normal discovery. To choose an
interpreter explicitly:

```powershell
python tools/build.py --python "C:/Python312/python.exe"
```

`--python` sets `Python3_EXECUTABLE` during configuration. CMake records its
selection in `BAHAMUT_PYTHON_EXECUTABLE`, which the wrapper uses for later
database commands. This cache entry is an output. Do not set it yourself.
With `--build-only`, an explicit `--python` must match that recorded selection.

Install these packages explicitly into the selected interpreter if any is
missing:

```powershell
& "C:/Python312/python.exe" -m pip install pyyaml jinja2 jsonschema
```

### Custom presets and failures

For `--build-only`, a missing cache or a different single-config build type
requires reconfiguration. A cache from another checkout needs a separate build
directory.

The wrapper reads fields declared directly in `CMakePresets.json`. CMake
resolves inheritance, user presets, macros and conditions. If the wrapper
cannot find a build preset's configure preset, configure with CMake first:

```powershell
cmake --preset <configure-name>
python tools/build.py --preset <build-name> --build-only
```

Use Developer PowerShell for Ninja if the wrapper cannot determine the generator.

If the wrapper cannot resolve the build directory, it reports that CMake
controls the path and cannot check the cache. Keep temporary
user-preset builds under `out/builds/`. `--launch` requires the default preset,
Release configuration and canonical `build/` directory used by dbtool.

Fix a failed configure or build before running tests or launching services.
The wrapper stops on failure and returns the subprocess exit code.

## Testing

After building, run the [complete local suite](../testing.md#complete-local-suite).

## Database setup

Install and start MariaDB Server. The Docker stack uses MariaDB 11.4. The
configured account must be able to create the configured database, because
`setup` creates it when it is absent. [Docker](../../docker/README.md) provides
the database without a local install.

Tracked defaults live in `settings\default\network.lua`. Local credentials and
overrides belong in ignored `settings\network.lua` or the canonical
`BAHAMUT_NETWORK_SQL_*` environment variables described in
[server configuration](configuration.md#sql-environment-and-logging-aliases).

Install the Python dependency when using `dbtool.py`:

```powershell
python -m pip install -r tools\requirements.txt
```

Run `python tools\dbtool.py check` to inspect the configured target without
changing it. It reports the cause and one next action. `settings` and the
offline `plan` remain available if MariaDB cannot be inspected. Use
`setup --if-empty` for an absent or empty database, and inspect the cause before repairing a partial schema. Read the
[database maintenance guide](../database/maintenance.md#check-and-refresh) before
refreshing existing content.

Create an account with `python tools\dbtool.py create-account <username>`, then
start the stack as described in the [live stack runbook](live-stack.md).

Use a dedicated test schema for the complete suite. Retail client, capture,
replay, and deployed host checks are not normal setup steps.
