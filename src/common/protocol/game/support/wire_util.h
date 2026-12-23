#pragma once

#include "protocol/byte_buffer.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::protocol::game::support
{

// Zero-fills the writer's unused capacity.
[[nodiscard]] std::vector<std::uint8_t> PadPayload(protocol::ByteWriter& writer);

[[nodiscard]] bool WriteZeroBytes(protocol::ByteWriter& writer, std::size_t count);

[[nodiscard]] bool WriteAsciiLimited(
    protocol::ByteWriter& writer,
    std::string_view      value,
    std::size_t           limit);

// Truncates the limit to the writer's remaining capacity.
[[nodiscard]] bool WriteAsciiLimitedToRemaining(
    protocol::ByteWriter& writer,
    std::string_view      value,
    std::size_t           limit);

// Writes min(rows, maxRows) rows, each cut on a UTF-8 boundary below rowBytes
// and zero-filled to the next rowBytes boundary.
[[nodiscard]] bool WriteFixedWidthTextRows(
    protocol::ByteWriter&             writer,
    std::span<const std::string_view> rows,
    std::size_t                       maxRows,
    std::size_t                       rowBytes);

// Copies bytes to the first NUL or field end without charset validation;
// later bytes are padding.
[[nodiscard]] std::string ReadNulTerminatedText(std::span<const std::uint8_t> bytes);

// Index of the first NUL byte at or after start.
[[nodiscard]] std::optional<std::size_t> FindNullTerminator(
    std::span<const std::uint8_t> bytes,
    std::size_t                   start);

// Copies the first end bytes as text without charset validation.
[[nodiscard]] std::string ReadAsciiString(
    std::span<const std::uint8_t> bytes,
    std::size_t                   end);

[[nodiscard]] bool IsValidUtf8(std::span<const std::uint8_t> bytes);

// Returns the largest complete UTF-8 prefix no longer than maxBytes.
[[nodiscard]] std::optional<std::size_t> Utf8PrefixLength(
    std::string_view value,
    std::size_t      maxBytes);

// At most maxBytes of value, never ending inside a multibyte sequence. Other
// bytes are left as they are.
[[nodiscard]] std::string_view Utf8Truncated(
    std::string_view value,
    std::size_t      maxBytes);

// Replaces every byte that is not part of a valid UTF-8 sequence with '?'.
[[nodiscard]] std::string SanitizeUtf8(std::string_view value);

[[nodiscard]] bool CanWriteAt(
    std::span<const std::uint8_t> payload,
    std::size_t                   offset,
    std::size_t                   count);

[[nodiscard]] bool WriteUInt8At(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    std::uint8_t               value);

[[nodiscard]] bool WriteUInt16At(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    std::uint16_t              value);

[[nodiscard]] bool WriteUInt32At(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    std::uint32_t              value);

[[nodiscard]] bool WriteUInt64At(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    std::uint64_t              value);

[[nodiscard]] bool WriteFloat32At(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    float                      value);

void WriteAsciiLimitedAtUnchecked(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    std::size_t                limit,
    std::string_view           value);

// Silently stops at the payload boundary.
void WriteAsciiLimitedAtTruncating(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    std::size_t                limit,
    std::string_view           value);

// Fails when offset is outside the payload and clamps limit to remaining capacity.
[[nodiscard]] bool WriteAsciiLimitedAtClamped(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    std::size_t                limit,
    std::string_view           value);

// Fails unless the value plus its NUL fits within fieldSize and the field fits the payload.
[[nodiscard]] bool WriteNullTerminatedAsciiAt(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    std::size_t                fieldSize,
    std::string_view           value);

} // namespace bahamut::protocol::game::support
