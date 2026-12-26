#pragma once

#include "actor/character_state.h"
#include "db/database.h"
#include "protocol/game/s2c/0x00d6_set_actor_appearance.h"
#include "protocol/game/s2c/0x017c_group_header.h"
#include "protocol/game/s2c/group_members.h"
#include "protocol/sub_packet.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::uint64_t    kRetainerMeetingRelationGroupId     = 5555;
inline constexpr std::uint32_t    kRetainerMeetingRelationMemberFlags = 0x83;
inline constexpr std::uint32_t    kRetainerActorNumber                = 0;
inline constexpr std::uint16_t    kRetainerActorSpawnType             = 0;
inline constexpr std::string_view kRetainerActorNamePrefix            = "_rtnre";
inline constexpr std::string_view kRetainerActorInitPropertyTarget    = "/_init";

enum class RetainerMeetingPlacementError
{
    None,
    ZeroDistance,
    BellZoneMismatch
};

enum class RetainerActorSpawnError
{
    None,
    MissingActorClassPath,
    UnsupportedEventConditions,
    PacketBuildFailed
};

struct RetainerMeetingPlacementResult
{
    RetainerMeetingPlacementError error = RetainerMeetingPlacementError::None;
    CharacterPosition             position;

    [[nodiscard]] bool Succeeded() const;
};

// The summoned retainer of one session: retainers.id and the owning character
// bind the actor the client sees. One per character.
struct RetainerMeetingRetainerState
{
    std::uint32_t                                                        retainerId       = 0;
    std::uint32_t                                                        ownerCharacterId = 0;
    std::uint32_t                                                        actorId          = 0;
    std::uint32_t                                                        actorClassId     = 0;
    std::string                                                          customDisplayName;
    std::string                                                          actorClassPath;
    std::uint32_t                                                        displayNameId       = 0;
    std::uint32_t                                                        propertyFlags       = 0;
    std::string                                                          eventConditionsJson = "{}";
    std::uint16_t                                                        pushCommand         = 0;
    std::uint32_t                                                        pushCommandSub      = 0;
    std::uint8_t                                                         pushCommandPriority = 0;
    std::uint32_t                                                        modelId             = 0;
    std::array<std::uint32_t, protocol::map::kSetActorAppearanceIdCount> appearanceIds       = {};
    CharacterPosition                                                    position;
    // The bell actor whose event summoned the retainer; 0 when none did.
    std::uint32_t bellActorId = 0;
    // The item whose search star the client shows on this actor, 0 when none.
    std::uint32_t searchStarItemId = 0;
};

// The retainer's own event, or the bell event that summoned it, may act on the
// retainer's storage and listings. Any other event owner may not.
[[nodiscard]] inline bool RetainerEventOwnerAdmitted(const RetainerMeetingRetainerState& retainer, std::uint32_t eventOwner) noexcept
{
    return eventOwner == retainer.actorId || (retainer.bellActorId != 0 && eventOwner == retainer.bellActorId);
}

struct RetainerMeetingGroupState
{
    std::uint64_t groupId         = kRetainerMeetingRelationGroupId;
    std::uint32_t locationCode    = 0;
    std::uint64_t sequenceId      = 0;
    std::uint32_t playerActorId   = 0;
    std::uint32_t retainerActorId = 0;
    std::string   playerName;
    std::string   retainerName;
};

struct RetainerMeetingCache
{
    RetainerMeetingGroupState               state;
    protocol::map::GroupHeader              group;
    std::vector<protocol::map::GroupMember> members;
};

enum class RetainerActorSpawnStepKind
{
    AddActorPacket,
    EventConditionPackets,
    SetActorSpeedPacket,
    SetActorPositionPacket,
    SetActorAppearancePacket,
    SetDisplayNamePacket,
    SetActorStatePacket,
    SetActorSubStatPacket,
    SetActorStatusAllPacket,
    SetActorIconPacket,
    SetActorIsZoningPacket,
    ActorInstantiatePacket,
    SetActorPropertyInitPackets,
    EventStatusPackets
};

struct RetainerActorSpawnSourceContract
{
    std::vector<RetainerActorSpawnStepKind> packetOrder;
    bool                                    actorClassPathAvailable    = false;
    bool                                    appearanceAvailable        = false;
    bool                                    eventConditionsAvailable   = false;
    bool                                    propertyFlagsAvailable     = false;
    bool                                    npcInitPropertiesAvailable = false;
    bool                                    marketPacketsAllowed       = false;
};

struct RetainerActorSpawnResult
{
    RetainerActorSpawnError          error = RetainerActorSpawnError::None;
    std::vector<protocol::SubPacket> packets;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] RetainerMeetingPlacementResult BuildRetainerMeetingPlacement(
    CharacterPosition playerPosition,
    CharacterPosition bellPosition);

[[nodiscard]] std::string                BuildRetainerActorName(std::uint32_t actorId);
[[nodiscard]] std::optional<std::string> BuildNpcClassName(std::string_view actorClassPath);
[[nodiscard]] std::optional<std::string> BuildNpcScriptPath(std::string_view actorClassPath);

[[nodiscard]] RetainerActorSpawnSourceContract BuildRetainerActorSpawnSourceContract();
[[nodiscard]] RetainerActorSpawnResult         BuildRetainerActorSpawnPackets(
    const RetainerMeetingRetainerState& retainer,
    std::uint32_t                       timestamp = 0);

[[nodiscard]] RetainerMeetingCache BuildRetainerMeetingCache(
    std::uint32_t    playerActorId,
    std::string_view playerName,
    std::uint32_t    retainerActorId,
    std::string_view retainerName,
    std::uint32_t    locationCode,
    std::uint64_t    sequenceId = 0);

[[nodiscard]] std::optional<std::vector<protocol::SubPacket>> BuildRetainerMeetingGroupPackets(
    const RetainerMeetingCache& cache,
    std::uint32_t               timestamp = 0);

[[nodiscard]] std::optional<protocol::SubPacket> BuildRetainerMeetingInitWorkPacket(
    const RetainerMeetingCache& cache,
    std::uint32_t               timestamp = 0);

[[nodiscard]] std::optional<protocol::SubPacket> BuildRetainerMeetingDeletePacket(
    std::uint32_t playerActorId,
    std::uint64_t groupId   = kRetainerMeetingRelationGroupId,
    std::uint32_t timestamp = 0);

inline constexpr std::string_view kGetPlayerRetainerSql =
    "SELECT retainers.id, retainers.name, retainers.actor_class_id, "
    "actor_class.class_path, actor_class.display_name_id, "
    "actor_class.property_flags, actor_class.event_conditions, "
    "COALESCE(actor_push_commands.push_command, 0), "
    "COALESCE(actor_push_commands.push_command_sub, 0), "
    "COALESCE(actor_push_commands.push_command_priority, 0), "
    "actor_class_graphic.base, actor_class_graphic.size, "
    "actor_class_graphic.hair_style, actor_class_graphic.hair_highlight_color, "
    "actor_class_graphic.hair_variation, actor_class_graphic.face_type, "
    "actor_class_graphic.characteristics, actor_class_graphic.characteristics_color, "
    "actor_class_graphic.face_eyebrows, actor_class_graphic.face_iris_size, "
    "actor_class_graphic.face_eye_shape, actor_class_graphic.face_nose, "
    "actor_class_graphic.face_features, actor_class_graphic.face_mouth, "
    "actor_class_graphic.ears, actor_class_graphic.hair_color, "
    "actor_class_graphic.skin_color, actor_class_graphic.eye_color, "
    "actor_class_graphic.voice, actor_class_graphic.main_hand, "
    "actor_class_graphic.off_hand, actor_class_graphic.sp_main_hand, "
    "actor_class_graphic.sp_off_hand, actor_class_graphic.throwing, "
    "actor_class_graphic.pack, actor_class_graphic.pouch, "
    "actor_class_graphic.head, actor_class_graphic.body, "
    "actor_class_graphic.legs, actor_class_graphic.hands, "
    "actor_class_graphic.feet, actor_class_graphic.waist, "
    "actor_class_graphic.neck, actor_class_graphic.left_ear, "
    "actor_class_graphic.right_ear, actor_class_graphic.left_index, "
    "actor_class_graphic.right_index, actor_class_graphic.left_finger, "
    "actor_class_graphic.right_finger "
    "FROM chara_retainers "
    "INNER JOIN retainers ON chara_retainers.retainer_id = retainers.id "
    "LEFT JOIN actor_class ON retainers.actor_class_id = actor_class.id "
    "LEFT JOIN actor_push_commands ON retainers.actor_class_id = actor_push_commands.actor_class_id "
    "LEFT JOIN actor_class_graphic ON retainers.actor_class_id = actor_class_graphic.id "
    "WHERE chara_retainers.character_id = ? "
    "ORDER BY retainers.id "
    "LIMIT 1 OFFSET ?";

inline constexpr std::string_view kCharacterOwnsRetainerSql =
    "SELECT retainer_id FROM chara_retainers WHERE character_id = ? AND retainer_id = ?";

enum class RetainerRepositoryError
{
    None,
    NotFound,
    QueryFailed,
    InvalidRow
};

struct PlayerRetainer
{
    std::uint32_t                                                        id = 0;
    std::string                                                          name;
    std::uint32_t                                                        actorClassId = 0;
    std::string                                                          actorClassPath;
    std::uint32_t                                                        displayNameId       = 0;
    std::uint32_t                                                        propertyFlags       = 0;
    std::string                                                          eventConditionsJson = "{}";
    std::uint16_t                                                        pushCommand         = 0;
    std::uint32_t                                                        pushCommandSub      = 0;
    std::uint8_t                                                         pushCommandPriority = 0;
    std::uint32_t                                                        modelId             = 0;
    std::array<std::uint32_t, protocol::map::kSetActorAppearanceIdCount> appearanceIds       = {};
};

struct RetainerLoadResult
{
    RetainerRepositoryError       error = RetainerRepositoryError::None;
    db::DbStatus                  dbStatus;
    std::optional<PlayerRetainer> retainer;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] RetainerLoadResult LoadPlayerRetainer(
    std::uint32_t characterId,
    std::uint32_t retainerIndex);

// False when the character does not hold the retainer or the query fails.
[[nodiscard]] bool CharacterOwnsRetainer(
    std::uint32_t characterId,
    std::uint32_t retainerId);

} // namespace bahamut::map
