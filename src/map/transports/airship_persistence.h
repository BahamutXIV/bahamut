#pragma once

#include "actor/character_persistence.h"
#include "airship.h"
#include "crypto/world_session_key.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::string_view kAirshipBookingColumns =
    "character_id,booking_id,version,last_operation_id,last_operation_kind,state,"
    "booked_utc_ms,departure_utc_ms,updated_utc_ms,origin_zone_id,attendant_actor_class_id,"
    "destination_zone_id,destination_choice,route_ticket_item_id,departure_scene,arrival_scene,"
    "destination_x,destination_y,destination_z,destination_rotation,highest_class_level,quoted_gil_fare,"
    "payment_kind,payment_package_id,payment_item_id,payment_amount,payment_format_version,payment_parts,refund_results";
// Written only by PrepareTransfer and cleared by a replacing Book.
inline constexpr std::string_view kAirshipOriginColumns =
    "origin_snapshot_version,origin_x,origin_y,origin_z,origin_rotation,origin_spawn_type,"
    "origin_private_area,origin_private_area_type,origin_return_zone_id,origin_return_x,"
    "origin_return_y,origin_return_z,origin_return_rotation";
inline const std::string kLockAirshipBookingSql =
    "SELECT " + std::string(kAirshipBookingColumns) + "," + std::string(kAirshipOriginColumns) +
    " FROM chara_airship_bookings WHERE character_id = ? FOR UPDATE";

struct AirshipRepositoryResult
{
    AirshipSaveResult                resultCode = AirshipSaveResult::Unknown;
    AirshipBookingError              error      = AirshipBookingError::RepositoryFailed;
    db::DbStatus                     dbStatus;
    std::optional<AirshipBooking>    booking;
    std::optional<CharacterCore>     character;
    std::vector<protocol::SubPacket> clientSends;
    AirshipTransaction               transaction;
    std::uint64_t                    reservedItemIdFloor = 0;

    [[nodiscard]] bool Succeeded() const noexcept
    {
        return resultCode == AirshipSaveResult::Saved && error == AirshipBookingError::None;
    }
};

struct AirshipAdmissionLoadResult
{
    CharacterLoadResult           characterLoad;
    std::optional<AirshipBooking> booking;
    // Read only while session ownership is checked; applied on admission.
    std::optional<crypto::CharacterSessionKey> sessionKey;

    [[nodiscard]] bool Succeeded() const
    {
        return characterLoad.Succeeded();
    }
};

// Closed native airship commands retain the sole inventory transaction owner.
[[nodiscard]] AirshipRepositoryResult SaveAirshipInventoryOperation(
    std::uint32_t characterId, const AirshipTransaction& transaction, const AirshipCatalog* catalog, CharacterCore* expectedCharacter, bool requireActiveLevel50);
// Travel transitions on the same booking owner. Each transaction names the exact
// predecessor booking ID, version, state and last operation ID; a mismatch is a
// Conflict. Prepare moves Booked to TransferPending and persists the validated
// origin snapshot. Claim re-prepares TransferPending under a new version and
// operation, keeping the origin and journey. Accept writes the quoted landing
// with Arrived, and Abort writes a reload placement with RefundDue, each in
// one transaction. Abort restores the captured origin unless the caller passes
// an independently authorized placement.
[[nodiscard]] AirshipRepositoryResult PrepareAirshipTransfer(
    std::uint32_t characterId, const AirshipTransaction& transaction, const AirshipPlacement& origin, std::int64_t nowUtcMillis, const std::function<bool(const AirshipTransaction&)>& retainBeforeCommit = {});
[[nodiscard]] AirshipRepositoryResult ClaimAirshipTransfer(
    std::uint32_t characterId, const AirshipTransaction& transaction, std::int64_t nowUtcMillis, const std::function<bool(const AirshipTransaction&)>& retainBeforeCommit = {});
// The callback retains the computed result expected result before COMMIT. False rolls back.
[[nodiscard]] AirshipRepositoryResult AcceptAirshipArrival(
    std::uint32_t characterId, const AirshipTransaction& transaction, const AirshipPlacement& landing, std::int64_t nowUtcMillis, const std::function<bool(const AirshipTransaction&)>& retainBeforeCommit = {});
[[nodiscard]] AirshipRepositoryResult AbortAirshipTransfer(
    std::uint32_t characterId, const AirshipTransaction& transaction, const AirshipPlacement* authorizedPlacement, std::int64_t nowUtcMillis, const std::function<bool(const AirshipTransaction&)>& retainBeforeCommit = {});
[[nodiscard]] AirshipRepositoryResult ReadAirshipOutcomeFenced(
    std::uint32_t characterId, const AirshipTransaction* pending = nullptr);
[[nodiscard]] AirshipAdmissionLoadResult LoadCharacterForAirshipAdmissionFenced(std::uint32_t characterId);

} // namespace bahamut::map
