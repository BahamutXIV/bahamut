#include "ipc/ipc_envelope.h"

#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x01dd_player_search_request.h"

#include <algorithm>
#include <array>
#include <limits>
#include <new>
#include <string>
#include <type_traits>
#include <utility>

namespace bahamut::ipc
{
namespace
{

constexpr std::uint32_t kMagic = 0x43504942;

template <typename T>
struct IsVector : std::false_type
{
};

template <typename T>
struct IsVector<std::vector<T>> : std::true_type
{
};

template <typename T>
struct IsArray : std::false_type
{
};

template <typename T, std::size_t N>
struct IsArray<std::array<T, N>> : std::true_type
{
};

template <typename T>
struct Scalar
{
    T value{};
};

bool ValidScope(const IpcScope& scope, MessageType type)
{
    if (scope.kind != ScopeOf(type) || scope.kind == MessageScope::Invalid)
    {
        return false;
    }
    const bool sessionZero = scope.sessionId == 0 && scope.worldRegistrationGeneration == 0 &&
                             scope.attachmentGeneration == 0;
    switch (scope.kind)
    {
        case MessageScope::Bootstrap:
            return sessionZero && !IsNonzeroNonce(scope.peerIncarnation);
        case MessageScope::Peer:
            return sessionZero && IsNonzeroNonce(scope.peerIncarnation);
        case MessageScope::Session:
            return scope.sessionId != 0 && scope.worldRegistrationGeneration != 0 &&
                   scope.attachmentGeneration != 0 && IsNonzeroNonce(scope.peerIncarnation);
        default:
            return false;
    }
}

template <typename T>
bool IdentityMatches(const IpcScope& scope, const T& message)
{
    if (scope.kind != MessageScope::Session)
    {
        // Peer bodies can carry requester context without claiming an attachment.
        return true;
    }
    if constexpr (requires { message.sessionId; })
    {
        if (message.sessionId != scope.sessionId)
        {
            return false;
        }
    }
    if constexpr (requires { message.worldRegistrationGeneration; })
    {
        if (message.worldRegistrationGeneration != scope.worldRegistrationGeneration)
        {
            return false;
        }
    }
    return true;
}

template <typename T, typename Operation, std::size_t... I>
bool VisitFields(T& object, Operation&& operation, std::index_sequence<I...>)
{
    constexpr std::size_t count = sizeof...(I);
    return (operation(alpaca::detail::get<I, T&, count>(object)) && ...);
}

// Count the retained Alpaca encoding before allocating an output frame.
class BodySizer
{
public:
    explicit BodySizer(std::size_t available)
    : remaining_(available)
    {
    }

    template <typename T>
    bool Add(const T& value)
    {
        if constexpr (std::is_arithmetic_v<T>)
        {
            std::array<std::uint8_t, 16> bytes{};
            return Charge(alpaca::serialize(Scalar<T>{ value }, bytes));
        }
        else if constexpr (std::is_same_v<T, std::string>)
        {
            return value.size() <= std::numeric_limits<std::uint32_t>::max() &&
                   Add(static_cast<std::uint32_t>(value.size())) && Charge(value.size());
        }
        else if constexpr (IsVector<T>::value || IsArray<T>::value)
        {
            if constexpr (IsVector<T>::value)
            {
                if (value.size() > std::numeric_limits<std::uint32_t>::max() ||
                    !Add(static_cast<std::uint32_t>(value.size())))
                {
                    return false;
                }
            }
            for (const auto& element : value)
            {
                if (!Add(element))
                {
                    return false;
                }
            }
            return true;
        }
        else
        {
            constexpr std::size_t count = alpaca::detail::aggregate_arity<T>::size();
            return VisitFields(value, [this](const auto& field)
                               {
                                   return Add(field);
                               },
                               std::make_index_sequence<count>{});
        }
    }

private:
    bool Charge(std::size_t bytes)
    {
        if (bytes > remaining_)
        {
            return false;
        }
        remaining_ -= bytes;
        return true;
    }

    std::size_t remaining_;
};

// Validate a whole strict body without allocation before materializing its fields.
class StrictBodyReader
{
public:
    StrictBodyReader(std::span<const std::uint8_t> bytes, bool materialize)
    : bytes_(bytes)
    , materialize_(materialize)
    {
    }

    bool Complete() const
    {
        return position_ == bytes_.size();
    }

    template <typename T>
    bool Read(T& value)
    {
        if constexpr (std::is_integral_v<T>)
        {
            static_assert(std::is_unsigned_v<T> || std::is_same_v<T, bool>);
            if constexpr (sizeof(T) <= 2)
            {
                if (sizeof(T) > Remaining())
                {
                    return false;
                }
                if constexpr (std::is_same_v<T, bool>)
                {
                    if (bytes_[position_] > 1)
                    {
                        return false;
                    }
                }
                std::uint16_t decoded = bytes_[position_++];
                if constexpr (sizeof(T) == 2)
                {
                    decoded |= static_cast<std::uint16_t>(bytes_[position_++]) << 8;
                }
                value = static_cast<T>(decoded);
                return true;
            }
            else
            {
                value                      = 0;
                constexpr std::size_t bits = std::numeric_limits<T>::digits;
                for (std::size_t shift = 0; shift < bits; shift += 7)
                {
                    if (Remaining() == 0)
                    {
                        return false;
                    }
                    const std::uint8_t byte = bytes_[position_++];
                    const T            part = static_cast<T>(byte & 0x7F);
                    if (part > (std::numeric_limits<T>::max() >> shift))
                    {
                        return false;
                    }
                    value |= part << shift;
                    if ((byte & 0x80) == 0)
                    {
                        return shift == 0 || part != 0;
                    }
                }
                return false;
            }
        }
        else if constexpr (std::is_same_v<T, std::string>)
        {
            std::uint32_t length = 0;
            if (!Read(length) || length > Remaining())
            {
                return false;
            }
            if (materialize_)
            {
                value.assign(reinterpret_cast<const char*>(bytes_.data() + position_), length);
            }
            position_ += length;
            return true;
        }
        else if constexpr (IsVector<T>::value)
        {
            std::uint32_t count = 0;
            if (!Read(count) || count > Remaining() || count > value.max_size() ||
                count > std::numeric_limits<std::size_t>::max() / sizeof(typename T::value_type))
            {
                return false;
            }
            if (materialize_)
            {
                value.reserve(count);
            }
            for (std::uint32_t index = 0; index < count; ++index)
            {
                typename T::value_type element{};
                if (!Read(element))
                {
                    return false;
                }
                if (materialize_)
                {
                    value.push_back(std::move(element));
                }
            }
            return true;
        }
        else if constexpr (IsArray<T>::value)
        {
            for (auto& element : value)
            {
                if (!Read(element))
                {
                    return false;
                }
            }
            return true;
        }
        else
        {
            constexpr std::size_t count = alpaca::detail::aggregate_arity<T>::size();
            return VisitFields(value, [this](auto& field)
                               {
                                   return Read(field);
                               },
                               std::make_index_sequence<count>{});
        }
    }

private:
    std::size_t Remaining() const
    {
        return bytes_.size() - position_;
    }

    std::span<const std::uint8_t> bytes_;
    bool                          materialize_;
    std::size_t                   position_ = 0;
};

template <typename T>
constexpr bool kStrictBody = std::is_same_v<T, PlayerSearchPeerCollectRequest> ||
                             std::is_same_v<T, PlayerSearchPeerCollectResult> ||
                             std::is_same_v<T, RecruitmentStatusCommand> ||
                             std::is_same_v<T, RecruitmentStatusResult> ||
                             std::is_same_v<T, SocialPresenceResult>;

template <typename T>
bool ValidMessageBody(const T& message)
{
    if constexpr (std::is_same_v<T, RecruitmentStatusCommand>)
    {
        return ValidRecruitmentStatusCommand(message);
    }
    else if constexpr (std::is_same_v<T, RecruitmentStatusResult>)
    {
        return ValidRecruitmentStatusResult(message);
    }
    else if constexpr (std::is_same_v<T, PlayerSearchPeerCollectRequest>)
    {
        return message.sessionId != 0 && message.queryId != 0 &&
               protocol::map::ParsePlayerSearchFilters(message.searchFilters).has_value();
    }
    else if constexpr (std::is_same_v<T, PlayerSearchPeerCollectResult>)
    {
        return message.sessionId != 0 && message.queryId != 0 &&
               (!message.searchFailed || message.searchRows.empty());
    }
    else
    {
        return true;
    }
}

template <typename T>
bool ValidRecruitmentStatusContext(const T& message)
{
    const auto validBinding = [](const RecruitmentStatusBinding& binding)
    {
        return binding.sessionId != 0 && binding.worldRegistrationGeneration != 0 &&
               binding.attachmentGeneration != 0;
    };
    return message.operationId != 0 && message.listingKey != 0 &&
           (message.stage == kRecruitmentStatusAcceptance || message.stage == kRecruitmentStatusFinalJoin || message.stage == kRecruitmentStatusPartyInvite) &&
           message.targetRoles >= 1 && message.targetRoles <= 3 &&
           validBinding(message.poster) && validBinding(message.applicant) &&
           message.poster.sessionId != message.applicant.sessionId;
}

template <typename T>
std::optional<T> ReadBody(std::span<const std::uint8_t> body)
{
    if constexpr (ScopeOf(kMessageTypeV<T>) == MessageScope::Bootstrap)
    {
        T              value;
        constexpr bool hello = std::is_same_v<T, PeerHello>;
        if (body.size() != (hello ? 17 : 33))
        {
            return std::nullopt;
        }
        std::copy_n(body.begin() + 1, 16, value.mapNonce.begin());
        if (!IsNonzeroNonce(value.mapNonce))
        {
            return std::nullopt;
        }
        if constexpr (!hello)
        {
            std::copy_n(body.begin() + 17, 16, value.peerIncarnation.begin());
            if (!IsNonzeroNonce(value.peerIncarnation))
            {
                return std::nullopt;
            }
        }
        return value;
    }
    else if constexpr (kStrictBody<T>)
    {
        T                scanValue;
        StrictBodyReader scan(body.subspan(1), false);
        if (!scan.Read(scanValue) || !scan.Complete())
        {
            return std::nullopt;
        }
        T                value;
        StrictBodyReader reader(body.subspan(1), true);
        if (!reader.Read(value) || !reader.Complete() || !ValidMessageBody(value))
        {
            return std::nullopt;
        }
        return value;
    }
    else
    {
        return FromBytesWithHeader<T>(body);
    }
}

} // namespace

bool IsNonzeroNonce(const PeerNonce& nonce)
{
    return std::any_of(nonce.begin(), nonce.end(), [](std::uint8_t byte)
                       {
                           return byte != 0;
                       });
}

bool ValidRecruitmentStatusCommand(const RecruitmentStatusCommand& command)
{
    return ValidRecruitmentStatusContext(command) &&
           (command.phase == kRecruitmentStatusAcquire || command.phase == kRecruitmentStatusRelease);
}

bool ValidRecruitmentStatusResult(const RecruitmentStatusResult& result)
{
    if (!ValidRecruitmentStatusContext(result) ||
        result.status < kRecruitmentStatusHeld || result.status > kRecruitmentStatusReleased)
    {
        return false;
    }
    if (result.status == kRecruitmentStatusRestricted)
    {
        if (result.restrictedRoles == 0 || (result.restrictedRoles & result.targetRoles) != result.restrictedRoles)
        {
            return false;
        }
    }
    else if (result.restrictedRoles != 0)
    {
        return false;
    }
    if (result.status == kRecruitmentStatusUnavailable || result.status == kRecruitmentStatusReleased)
    {
        return result.posterLocalGeneration == 0 && result.applicantLocalGeneration == 0;
    }
    return (result.posterLocalGeneration != 0) == ((result.targetRoles & kRecruitmentStatusPoster) != 0) &&
           (result.applicantLocalGeneration != 0) == ((result.targetRoles & kRecruitmentStatusApplicant) != 0);
}

bool RecruitmentStatusResultMatchesCommand(
    const RecruitmentStatusResult& result, const RecruitmentStatusCommand& command)
{
    return ValidRecruitmentStatusCommand(command) && ValidRecruitmentStatusResult(result) &&
           result.operationId == command.operationId && result.stage == command.stage &&
           result.listingKey == command.listingKey && result.targetRoles == command.targetRoles &&
           result.poster == command.poster && result.applicant == command.applicant;
}

std::optional<std::vector<std::uint8_t>> EncodeEnvelope(
    const IpcScope& scope, const AnyMessage& message, std::size_t maxMessageBytes, bool* allocationFailure)
try
{
    if (allocationFailure)
    {
        *allocationFailure = false;
    }
    if (maxMessageBytes < kEnvelopeMinBytes || maxMessageBytes > kEnvelopeMaxBytes)
    {
        return std::nullopt;
    }
    const auto body = std::visit([&]<typename T>(const T& value) -> std::optional<std::vector<std::uint8_t>>
                                 {
                                     if (!ValidScope(scope, kMessageTypeV<T>) || !IdentityMatches(scope, value) || !ValidMessageBody(value))
                                     {
                                         return std::nullopt;
                                     }
                                     if constexpr (ScopeOf(kMessageTypeV<T>) == MessageScope::Bootstrap)
                                     {
                                         constexpr bool hello = std::is_same_v<T, PeerHello>;
                                         if (!IsNonzeroNonce(value.mapNonce))
                                         {
                                             return std::nullopt;
                                         }
                                         protocol::ByteWriter writer(hello ? 17 : 33);
                                         if (!writer.WriteUInt8(static_cast<std::uint8_t>(kMessageTypeV<T>)) || !writer.WriteBytes(value.mapNonce))
                                         {
                                             return std::nullopt;
                                         }
                                         if constexpr (!hello)
                                         {
                                             if (!IsNonzeroNonce(value.peerIncarnation) || !writer.WriteBytes(value.peerIncarnation))
                                             {
                                                 return std::nullopt;
                                             }
                                         }
                                         return writer.Data();
                                     }
                                     else
                                     {
                                         BodySizer sizer(maxMessageBytes - kEnvelopeHeaderBytes - 1);
                                         if (!sizer.Add(value))
                                         {
                                             return std::nullopt;
                                         }
                                         return ToBytesWithHeader(value);
                                     }
                                 },
                                 message);
    if (!body || body->size() > maxMessageBytes - kEnvelopeHeaderBytes)
    {
        return std::nullopt;
    }
    protocol::ByteWriter writer(kEnvelopeHeaderBytes + body->size());
    if (!writer.WriteUInt32(kMagic) || !writer.WriteUInt8(1) ||
        !writer.WriteUInt8(static_cast<std::uint8_t>(scope.kind)) || !writer.WriteUInt16(kEnvelopeHeaderBytes) ||
        !writer.WriteUInt32(static_cast<std::uint32_t>(body->size())) || !writer.WriteUInt32(scope.sessionId) ||
        !writer.WriteUInt64(scope.worldRegistrationGeneration) || !writer.WriteUInt64(scope.attachmentGeneration) ||
        !writer.WriteBytes(scope.peerIncarnation) || !writer.WriteBytes(*body))
    {
        return std::nullopt;
    }
    return writer.Data();
}
catch (const std::bad_alloc&)
{
    if (allocationFailure)
    {
        *allocationFailure = true;
    }
    return std::nullopt;
}

std::optional<IpcScope> InspectEnvelope(std::span<const std::uint8_t> frame, std::size_t maxMessageBytes)
{
    if (maxMessageBytes < kEnvelopeMinBytes || maxMessageBytes > kEnvelopeMaxBytes ||
        frame.size() > maxMessageBytes || frame.size() <= kEnvelopeHeaderBytes)
    {
        return std::nullopt;
    }
    protocol::ByteReader reader(frame.first(kEnvelopeHeaderBytes));
    const auto           magic        = reader.ReadUInt32();
    const auto           version      = reader.ReadUInt8();
    const auto           kind         = reader.ReadUInt8();
    const auto           headerLength = reader.ReadUInt16();
    const auto           bodyLength   = reader.ReadUInt32();
    if (magic != kMagic || version != 1 || headerLength != kEnvelopeHeaderBytes ||
        !bodyLength || *bodyLength == 0 || *bodyLength != frame.size() - kEnvelopeHeaderBytes)
    {
        return std::nullopt;
    }
    IpcScope scope;
    scope.kind                        = static_cast<MessageScope>(*kind);
    scope.sessionId                   = *reader.ReadUInt32();
    scope.worldRegistrationGeneration = *reader.ReadUInt64();
    scope.attachmentGeneration        = *reader.ReadUInt64();
    for (auto& byte : scope.peerIncarnation)
    {
        byte = *reader.ReadUInt8();
    }
    const auto body = frame.subspan(kEnvelopeHeaderBytes);
    const auto type = static_cast<MessageType>(body.front());
    if (!ValidScope(scope, type))
    {
        return std::nullopt;
    }
    return scope;
}

std::optional<IpcEnvelope> DecodeEnvelope(std::span<const std::uint8_t> frame, std::size_t maxMessageBytes, bool* allocationFailure)
try
{
    if (allocationFailure)
    {
        *allocationFailure = false;
    }
    const auto scope = InspectEnvelope(frame, maxMessageBytes);
    if (!scope)
    {
        return std::nullopt;
    }
    const auto body    = frame.subspan(kEnvelopeHeaderBytes);
    const auto type    = static_cast<MessageType>(body.front());
    auto       message = ReadTypedBody(type, [&]<typename T>() -> std::optional<AnyMessage>
                                       {
                                     auto value = ReadBody<T>(body);
                                     if (!value || !IdentityMatches(*scope, *value))
                                     {
                                         return std::nullopt;
                                     }
                                     return AnyMessage{ std::move(*value) };
                                       });
    if (!message)
    {
        return std::nullopt;
    }
    return IpcEnvelope{ *scope, std::move(*message) };
}
catch (const std::bad_alloc&)
{
    if (allocationFailure)
    {
        *allocationFailure = true;
    }
    return std::nullopt;
}

} // namespace bahamut::ipc
