#pragma once

#include <cstddef>
#include <string>

// See docs/logging.md#warning-capture for installation and reinitialization semantics.
namespace bahamut::common
{

// Attaches the warning capture sink to every role logger. Safe to call more than
// once. Only the first call takes effect until UninstallWarningCapture runs.
void InstallWarningCapture();

// Detaches the warning capture sink from every role logger. Safe to call when not
// installed.
void UninstallWarningCapture();

// Clears the seen flag, write count, and captured first line without
// touching install state.
void ResetWarningCapture();

[[nodiscard]] bool        SeenWarningOrError();
[[nodiscard]] std::size_t WarningOrErrorWriteCount();

// First message payload captured since install/reset, bounded to a small
// prefix for use in failure messages.
[[nodiscard]] std::string FirstCapturedLine();

} // namespace bahamut::common
