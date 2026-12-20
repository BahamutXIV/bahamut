# Logging

Each service opens its own console and file sinks. The default files are under
`logs/`, named for the service. The `bahamut_test` harness uses
`logs/test-server.log`.

`--log=path` overrides a service path.

Service logs append without rotation. Every line carries a timestamp. A startup
banner marks the beginning of each run. The
[live stack runbook](operations/live-stack.md#logs) covers reading these files.

## Line format

The line pattern is the `PATTERN` key in `settings/default/logging.lua`.
The default,
`[%m/%d/%C %H:%M:%S:%e][%n][%l] %v (%!:%#)`, renders as
`[MM/DD/YY HH:MM:SS:mmm][service][level] message (scope:line)`. Setting
`JSON_ENABLED` to true switches every line to one JSON object instead,
carrying `ts`, `service`, `lvl`, a `source` object with `file`, `line`,
and `function`, and `msg`.

## Writing log lines

Include `log/log.h` and call one of the `Show*Fmt` macros, which take a
`{}`-style format string:

| Role | Macro | Gate |
|---|---|---|
| Info | `ShowInfoFmt` | `LOG_INFO` |
| Warning | `ShowWarningFmt` | `LOG_WARNING` |
| Debug | `ShowDebugFmt` | `LOG_DEBUG` |
| Error | `ShowErrorFmt` | always logs |
| Critical | `ShowCriticalFmt` | always logs |

Error and critical lines always reach the sinks. Other roles consult their
`LOG_*` setting before formatting or writing.

Service code writes through the logging macros above, not raw `std::cout` or
`std::cerr`. No automated check enforces this.

## Client script errors

When a client script fails, the client reports the error text to the server in
`0x012D` EventStart chunks of event type 127, with the chunk index in the
trigger actor field
(`xivl-decomp:docs/script/delegate-command-producer.md`). The map server writes
each chunk to `logs/map-server.log` as a warning that starts with
`client script error`, with newlines written as `\n`. It logs 64 chunks per
session and then one line saying the rest are suppressed.

## Logging from Lua

Scripts write through `bahamut.log.debug(message)`, `bahamut.log.info(message)`,
`bahamut.log.warn(message)` and `bahamut.log.error(message)`, never `print`.
Each call takes one string, raises a Lua error for any other argument, and
forwards to the matching `ShowDebugFmt`, `ShowInfoFmt`, `ShowWarningFmt` or
`ShowErrorFmt` role of the process running the script, so the `LOG_*` gates
and the line format above apply. Build the message in Lua with
`string.format` or `..`. The binding lives in `src/common/lua/lua_host.cpp`
and is described in the [Lua API reference](scripting/lua-api.md).

## Debug categories

Debug categories cover verbose output that stays off by default. Each has its
own macro, its own settings key in
`settings/default/logging.lua`, and its own environment variable that
overrides the setting for a single run. A local override also belongs
in the ignored `settings/logging.lua`, read after the tracked default.

| Category | Macro | Settings key | Environment override | Covers |
|---|---|---|---|---|
| Packets | `DebugPacketsFmt` | `DEBUG_PACKETS` | `BAHAMUT_DEBUG_PACKETS` | full hex previews of packets |
| Lua | `DebugLuaFmt` | `DEBUG_LUA` | `BAHAMUT_DEBUG_LUA` | Lua runtime diagnostics |
| Events | `DebugEventsFmt` | `DEBUG_EVENTS` | `BAHAMUT_DEBUG_EVENTS` | map event, coroutine, and signal flow |
| Ipc | `DebugIpcFmt` | `DEBUG_IPC` | `BAHAMUT_DEBUG_IPC` | the world to map exchange |
| Sessions | `DebugSessionsFmt` | `DEBUG_SESSIONS` | `BAHAMUT_DEBUG_SESSIONS` | session lifecycle diagnostics |
| Sockets | `DebugSocketsFmt` | `DEBUG_SOCKETS` | `BAHAMUT_DEBUG_SOCKETS` | per-connection accept/disconnect/error lifecycle |

Turn on `DEBUG_PACKETS` or export `BAHAMUT_DEBUG_PACKETS` for packet hex.
`dbtool.py launch --full-hex` also enables IPC previews.

`dbtool.py launch --lua-diag` enables Lua diagnostics. Map output goes to
`logs/map-server.log`.

## Warning capture

The test harness can attach an in-memory sink to every role logger. It records
the first warning or more severe message and the number of writes without producing
another log line. Install it only after logger initialization. Reinitializing
the loggers replaces their sinks, so the warning capture must be uninstalled and
installed again.

## Windows crash artifacts

Windows services initialize crash reporting before installing process
handlers. A dedicated reporter thread warms both symbol resolvers outside the
fault path. If resolver warm-up fails, the handler uses a bounded fallback on that thread.

The reporter writes the minidump before the text report. A failed dump is
deleted rather than leaving a truncated artifact. Failure reporting avoids CRT
I/O until the dump attempt has completed.

The faulting thread is walked from its captured context. When another thread
faults, the report also captures the main thread. The main thread is suspended
only while raw addresses are collected. Symbol resolution and formatted output
run after resume. That suspended walk uses platform unwind metadata instead of
DbgHelp so it does not allocate while the main thread may hold the process heap
lock.

Access violations record read, write, or execute intent and classify addresses
in the reserved low 64 KiB as null dereferences. Supported MSVC C++ exception
records also report the thrown type and, when safely recoverable, the
`std::exception` message.
