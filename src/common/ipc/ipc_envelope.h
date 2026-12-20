#pragma once

#include "ipc.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace bahamut::ipc
{

inline constexpr std::size_t kEnvelopeHeaderBytes = 48;
inline constexpr std::size_t kEnvelopeMaxBytes    = 4194304;
// The smallest live frame: the header, type byte and 32-byte PeerEstablished body.
inline constexpr std::size_t kEnvelopeMinBytes = 81;

struct IpcScope
{
    MessageScope  kind                        = MessageScope::Invalid;
    std::uint32_t sessionId                   = 0;
    std::uint64_t worldRegistrationGeneration = 0;
    std::uint64_t attachmentGeneration        = 0;
    PeerNonce     peerIncarnation{};

    bool operator==(const IpcScope&) const = default;
};

struct IpcEnvelope
{
    IpcScope   scope;
    AnyMessage message;
};

[[nodiscard]] bool IsNonzeroNonce(const PeerNonce& nonce);

[[nodiscard]] bool ValidRecruitmentStatusCommand(const RecruitmentStatusCommand& command);
[[nodiscard]] bool ValidRecruitmentStatusResult(const RecruitmentStatusResult& result);
// Checks body validity and the complete echoed context; peer authorization remains with the owner.
[[nodiscard]] bool RecruitmentStatusResultMatchesCommand(
    const RecruitmentStatusResult& result, const RecruitmentStatusCommand& command);

// Validates the bounded header and type before any normal body allocation.
[[nodiscard]] std::optional<IpcScope> InspectEnvelope(
    std::span<const std::uint8_t> frame, std::size_t maxMessageBytes = kEnvelopeMaxBytes);

// These v1 entry points never accept the raw type-byte-only body format.
// Association, direction and attachment authorization remain with the owner.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> EncodeEnvelope(
    const IpcScope& scope, const AnyMessage& message, std::size_t maxMessageBytes = kEnvelopeMaxBytes, bool* allocationFailure = nullptr);
[[nodiscard]] std::optional<IpcEnvelope> DecodeEnvelope(
    std::span<const std::uint8_t> frame,
    std::size_t                   maxMessageBytes   = kEnvelopeMaxBytes,
    bool*                         allocationFailure = nullptr);

} // namespace bahamut::ipc
