#pragma once

#include "actor/character_state.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::ipc
{

struct AirshipTransferContext;

}

namespace bahamut::map
{

struct AirshipSchedule
{
    std::uint32_t cycleSeconds         = 0;
    std::uint32_t departureSecond      = 0;
    std::uint32_t boardingCutoffSecond = 0;
};

struct AirshipAttendantClasses
{
    std::uint32_t faezbroes   = 0;
    std::uint32_t lionnellais = 0;
    std::uint32_t hida        = 0;
    std::uint32_t wineburg    = 0;
    std::uint32_t stangyth    = 0;
    std::uint32_t lunnie      = 0;
};

struct AirshipRoute
{
    std::uint32_t                attendantActorClassId = 0;
    std::uint8_t                 destinationChoice     = 0;
    std::uint32_t                destinationZoneId     = 0;
    std::optional<std::uint32_t> ticketItemId;
    std::string                  departureScene;
    std::string                  arrivalScene;
};

struct AirshipExit
{
    std::uint32_t     zoneId = 0;
    CharacterPosition position;
};

// Immutable startup projection of scripts/data/airship.lua. No native route
// values or unconfirmed origin coordinates are supplied as fallback data.
class AirshipCatalog
{
public:
    AirshipCatalog(
        AirshipSchedule           schedule,
        AirshipAttendantClasses   attendants,
        std::uint32_t             landingExitChoice,
        std::vector<AirshipRoute> routes,
        std::vector<AirshipExit>  exits,
        std::vector<AirshipExit>  boarding);

    [[nodiscard]] bool                          Valid() const;
    [[nodiscard]] const AirshipSchedule&        Schedule() const noexcept;
    [[nodiscard]] std::span<const AirshipRoute> Routes() const noexcept;
    [[nodiscard]] const AirshipRoute*           Route(
        std::uint32_t attendantActorClassId,
        std::uint8_t  destinationChoice) const;
    [[nodiscard]] const AirshipExit* Exit(std::uint32_t zoneId) const;
    // Where a booked passenger waits in the origin city; the exit is the arrival point.
    [[nodiscard]] const AirshipExit* Boarding(std::uint32_t zoneId) const;

private:
    AirshipSchedule           schedule_;
    AirshipAttendantClasses   attendants_;
    std::uint32_t             landingExitChoice_ = 0;
    std::vector<AirshipRoute> routes_;
    std::vector<AirshipExit>  exits_;
    std::vector<AirshipExit>  boarding_;
};

enum class AirshipPaymentKind
{
    Gil,
    Ticket,
};

struct AirshipPayment
{
    AirshipPaymentKind           kind = AirshipPaymentKind::Gil;
    std::optional<std::uint32_t> ticketItemId;
    std::uint32_t                amount = 0;
};

struct AirshipQuote
{
    AirshipRoute      route;
    CharacterPosition destinationExit;
    std::uint16_t     highestClassLevel = 0;
    std::uint32_t     gilFare           = 0;
    AirshipPayment    payment;
};

enum class AirshipQuoteError
{
    None,
    Refused,
};

struct AirshipQuoteResult
{
    AirshipQuoteError           error = AirshipQuoteError::Refused;
    std::optional<AirshipQuote> quote;

    [[nodiscard]] bool Succeeded() const noexcept;
};

// The ticket availability is specific to the requested route. A quote reads
// class state and selects payment; it does not check funds, debit or admit.
[[nodiscard]] AirshipQuoteResult MakeAirshipQuote(
    const AirshipCatalog& catalog,
    const CharacterCore&  character,
    std::uint32_t         attendantActorClassId,
    std::uint8_t          destinationChoice,
    bool                  routeTicketAvailable,
    bool                  requireActiveLevel50);

// Preserves the source's fractional residue: floor only for cycle/cutoff
// selection, then add whole seconds to the original UTC millisecond value.
[[nodiscard]] std::optional<std::int64_t> NextAirshipDepartureUtcMillis(
    const AirshipSchedule& schedule,
    std::int64_t           nowUtcMillis);

struct AirshipOperationId
{
    std::array<std::uint64_t, 2>                           words{};
    [[nodiscard]] bool                                     Valid() const noexcept;
    [[nodiscard]] std::string                              ToString() const;
    [[nodiscard]] static std::optional<AirshipOperationId> Parse(std::string_view value);
    bool                                                   operator==(const AirshipOperationId&) const = default;
};

[[nodiscard]] AirshipOperationId NewAirshipOperationId();

enum class AirshipFinancialState : std::uint8_t
{
    Booked          = 1,
    TransferPending = 2,
    RefundDue       = 3,
    Refunded        = 4,
    Arrived         = 5,
};

enum class AirshipOperationKind : std::uint8_t
{
    Book            = 1,
    MarkRefundDue   = 2,
    Refund          = 3,
    PrepareTransfer = 4,
    MarkArrived     = 5,
};

enum class AirshipSaveResult
{
    Saved,
    NotSaved,
    Unknown,
    Conflict,
};

enum class AirshipBookingError
{
    None,
    MissingCharacter,
    InvalidRequest,
    StaleQuote,
    InsufficientPayment,
    ActiveBooking,
    StaleBooking,
    RefundFull,
    InvalidSnapshot,
    RepositoryFailed,
    ResyncRequired,
};

// Persisted row presence is distinct from the loader's effective modifiers.
struct AirshipPaymentPart
{
    std::uint16_t          packageId    = 0;
    std::uint16_t          originalSlot = 0;
    CharacterInventoryItem originalItem;
    std::uint32_t          chargedQuantity = 0;
    std::uint32_t          maxStack        = 0;
    bool                   isRare          = false;
    bool                   isExclusive     = false;
};

struct AirshipRefundPart
{
    std::uint32_t ordinal      = 0;
    std::uint16_t packageId    = 0;
    std::uint64_t serverItemId = 0;
    std::uint32_t quantity     = 0;
};

// NO_ANIM, as for the airship exit and a plain city zone-in.
inline constexpr std::uint8_t kAirshipLandingSpawnType = 15;

// A persisted character placement. Transient content-instance IDs are never
// part of it.
struct AirshipPlacement
{
    std::uint32_t                         zoneId = 0;
    CharacterPosition                     position;
    std::uint8_t                          spawnType = 0;
    std::optional<std::string>            privateArea;
    std::uint32_t                         privateAreaType = 0;
    std::optional<CharacterContentReturn> contentReturn;
};

// Absent covers bookings saved before or without a captured origin. Malformed
// keeps the financial row readable but forbids restoring the origin.
enum class AirshipOriginStatus : std::uint8_t
{
    Absent,
    Captured,
    Malformed,
};

inline constexpr std::uint16_t kAirshipOriginSnapshotVersion = 1;

struct AirshipBooking
{
    std::uint32_t                   characterId = 0;
    AirshipOperationId              bookingId;
    std::uint64_t                   version = 0;
    AirshipOperationId              lastOperationId;
    AirshipOperationKind            lastOperationKind  = AirshipOperationKind::Book;
    AirshipFinancialState           state              = AirshipFinancialState::Booked;
    std::int64_t                    bookedUtcMillis    = 0;
    std::int64_t                    departureUtcMillis = 0;
    std::int64_t                    updatedUtcMillis   = 0;
    std::uint32_t                   originZoneId       = 0;
    AirshipQuote                    quote;
    std::vector<AirshipPaymentPart> paymentParts;
    std::vector<AirshipRefundPart>  refundParts;
    // Reload placement captured by PrepareTransfer; its zone is originZoneId.
    AirshipOriginStatus             originStatus = AirshipOriginStatus::Absent;
    std::optional<AirshipPlacement> origin;
};

struct AirshipTransaction
{
    AirshipOperationId            operationId;
    AirshipOperationKind          kind = AirshipOperationKind::Book;
    AirshipOperationId            expectedBookingId;
    std::uint64_t                 expectedVersion = 0;
    AirshipFinancialState         expectedState   = AirshipFinancialState::Booked;
    std::optional<AirshipBooking> immutableRequest;
    std::uint64_t                 registrationGeneration = 0;
    std::uint64_t                 reservedItemIdFloor    = 0;
    // Travel operations also require the predecessor's last operation.
    AirshipOperationId expectedLastOperationId;
};

// Presentation is registration-local; the financial obligation stays in AirshipBooking.
// The ferry voyage reuses it with an empty bookingId.
struct TransportSceneReceipt
{
    enum class Phase
    {
        Waiting,
        Invited,
        Playing,
        Complete,
    };
    AirshipOperationId bookingId;
    std::uint64_t      registrationGeneration      = 0;
    std::uint64_t      worldRegistrationGeneration = 0;
    std::uint32_t      characterId                 = 0;
    std::uint32_t      attendantActorId            = 0;
    std::string        eventName;
    std::uint8_t       eventType              = 1;
    Phase              phase                  = Phase::Invited;
    std::int64_t       phaseDeadlineUtcMillis = 0;
    std::uint8_t       sceneIndex             = 0;
    bool               playSeen               = false;
    std::uint64_t      lastNoticeSerial       = 0;
};

using AirshipSceneReceipt = TransportSceneReceipt;

// The scene starts from a client-order notice kick of this type on the attendant.
inline constexpr std::uint8_t kTransportSceneEventType = 5;

// The pending identity authorizes a projection, not a saved arrival.
[[nodiscard]] std::optional<AirshipPlacement> PendingAirshipLanding(
    const AirshipBooking& booking, const ipc::AirshipTransferContext& context);

[[nodiscard]] bool                                           SameAirshipQuote(const AirshipQuote& left, const AirshipQuote& right);
[[nodiscard]] bool                                           ValidAirshipBooking(const AirshipBooking& booking);
[[nodiscard]] std::string                                    EncodeAirshipPaymentParts(std::span<const AirshipPaymentPart> parts);
[[nodiscard]] std::optional<std::vector<AirshipPaymentPart>> DecodeAirshipPaymentParts(std::string_view text);
[[nodiscard]] std::string                                    EncodeAirshipRefundParts(std::span<const AirshipRefundPart> parts);
[[nodiscard]] std::optional<std::vector<AirshipRefundPart>>  DecodeAirshipRefundParts(std::string_view text);

} // namespace bahamut::map
