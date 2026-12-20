#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "actor/actor_status_update.h"
#include "actor/status_effect_container.h"
#include "harness/packet_opcode.h"
#include "harness/require.h"
#include "hash/murmur2.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/0x0179_set_actor_status_all.h"
#include "protocol/opcodes.h"

namespace
{

struct PropertyView
{
    std::uint8_t size        = 0;
    std::size_t  valueOffset = 0;
};

std::optional<std::uint16_t> ReadUInt16At(
    const std::vector<std::uint8_t>& bytes,
    std::size_t                      offset)
{
    if (offset > bytes.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(bytes).subspan(offset));
    return reader.ReadUInt16();
}

std::optional<std::uint32_t> ReadUInt32At(
    const std::vector<std::uint8_t>& bytes,
    std::size_t                      offset)
{
    if (offset > bytes.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(bytes).subspan(offset));
    return reader.ReadUInt32();
}

std::optional<PropertyView> FindProperty(
    const bahamut::protocol::SubPacket& packet,
    std::string_view                    name)
{
    const std::uint32_t propertyId = bahamut::hash::MurmurHash2(name);
    std::size_t         offset     = 1;
    while (offset < packet.payload.size() && offset <= packet.payload[0])
    {
        const std::uint8_t size = packet.payload[offset];
        if (size >= 0x60)
        {
            break;
        }

        ++offset;
        std::optional<std::uint32_t> actualPropertyId = ReadUInt32At(packet.payload, offset);
        if (!actualPropertyId.has_value())
        {
            return std::nullopt;
        }

        offset += sizeof(std::uint32_t);
        if (*actualPropertyId == propertyId)
        {
            return PropertyView{ size, offset };
        }

        offset += size;
    }

    return std::nullopt;
}

TEST_CASE("Actor status update builds a packet pair", "[map][actor-status-update]")
{
    bahamut::map::ActorStatusUpdatePlan plan =
        bahamut::map::BuildActorStatusUpdatePlan(0x100, 3, 23129, 0x12345678, 99);

    BAHAMUT_REQUIRE(plan.Succeeded(), "actor status update should build");
    BAHAMUT_REQUIRE(plan.entries.size() == 2, "actor status update should emit status and timer packets");
    BAHAMUT_REQUIRE(plan.entries[0].kind == bahamut::map::ActorStatusUpdateEntryKind::StatusPacket, "actor status update should send status slot first");
    BAHAMUT_REQUIRE(plan.entries[1].kind == bahamut::map::ActorStatusUpdateEntryKind::StatusTimePropertyPacket, "actor status update should send status time second");
    BAHAMUT_REQUIRE((plan.entries[0].HasPacket() && plan.entries[1].HasPacket()), "actor status update entries should carry packets");

    const bahamut::protocol::SubPacket& status     = *plan.entries[0].packet;
    const bahamut::protocol::SubPacket& statusTime = *plan.entries[1].packet;
    const std::optional<PropertyView>   shownTime =
        FindProperty(statusTime, "charaWork.statusShownTime[3]");

    BAHAMUT_REQUIRE(HasOpcode(status, bahamut::protocol::MapServerOpcode::SetActorStatus), "actor status update should use SetActorStatus");
    BAHAMUT_REQUIRE(status.header.sourceId == 0x100, "status packet should preserve actor id");
    BAHAMUT_REQUIRE((status.gameMessage.has_value() && status.gameMessage->timestamp == 99), "status packet should preserve timestamp");
    BAHAMUT_REQUIRE(ReadUInt16At(status.payload, 0) == 3, "status packet should write status slot");
    BAHAMUT_REQUIRE(ReadUInt16At(status.payload, 2) == 23129, "status packet should write client status id");
    BAHAMUT_REQUIRE(HasOpcode(statusTime, bahamut::protocol::MapServerOpcode::SetActorProperty), "actor status update should use SetActorProperty for timer");
    BAHAMUT_REQUIRE(statusTime.header.sourceId == 0x100, "status time packet should preserve actor id");
    BAHAMUT_REQUIRE((statusTime.gameMessage.has_value() && statusTime.gameMessage->timestamp == 99), "status time packet should preserve timestamp");
    BAHAMUT_REQUIRE((shownTime.has_value() && shownTime->size == sizeof(std::uint32_t)), "status time packet should include shown time property");
    BAHAMUT_REQUIRE((shownTime.has_value() && ReadUInt32At(statusTime.payload, shownTime->valueOffset) == 0x12345678), "status time packet should write shown time");
}

TEST_CASE("Actor status update rejects an invalid slot", "[map][actor-status-update]")
{
    bahamut::map::ActorStatusUpdatePlan plan =
        bahamut::map::BuildActorStatusUpdatePlan(
            0x100,
            static_cast<std::uint16_t>(bahamut::protocol::map::kSetActorStatusAllCount),
            23129,
            0);

    BAHAMUT_REQUIRE(!plan.Succeeded(), "actor status update should reject invalid slots");
    BAHAMUT_REQUIRE(plan.error == bahamut::map::ActorStatusUpdateError::InvalidStatusSlot, "invalid status slots should report invalid slot");
    BAHAMUT_REQUIRE(plan.entries.empty(), "invalid status slots should not emit packets");
}

TEST_CASE("Actor status replacement builds clear then set", "[map][actor-status-update]")
{
    bahamut::map::ActorStatusUpdatePlan plan =
        bahamut::map::BuildActorStatusReplacementPlan(0x100, 3, 23129, 0x12345678, 99);

    BAHAMUT_REQUIRE(plan.Succeeded(), "actor status replacement should build");
    BAHAMUT_REQUIRE(plan.entries.size() == 3, "actor status replacement should emit clear, status, and timer packets");
    BAHAMUT_REQUIRE(plan.entries[0].kind == bahamut::map::ActorStatusUpdateEntryKind::StatusClearPacket, "actor status replacement should clear status slot first");
    BAHAMUT_REQUIRE(plan.entries[1].kind == bahamut::map::ActorStatusUpdateEntryKind::StatusPacket, "actor status replacement should set status slot second");
    BAHAMUT_REQUIRE(plan.entries[2].kind == bahamut::map::ActorStatusUpdateEntryKind::StatusTimePropertyPacket, "actor status replacement should send status time third");
    BAHAMUT_REQUIRE((plan.entries[0].HasPacket() && plan.entries[1].HasPacket() && plan.entries[2].HasPacket()), "actor status replacement entries should carry packets");

    const bahamut::protocol::SubPacket& clear      = *plan.entries[0].packet;
    const bahamut::protocol::SubPacket& status     = *plan.entries[1].packet;
    const bahamut::protocol::SubPacket& statusTime = *plan.entries[2].packet;
    const std::optional<PropertyView>   shownTime =
        FindProperty(statusTime, "charaWork.statusShownTime[3]");

    BAHAMUT_REQUIRE(HasOpcode(clear, bahamut::protocol::MapServerOpcode::SetActorStatus), "actor status replacement clear should use SetActorStatus");
    BAHAMUT_REQUIRE(HasOpcode(status, bahamut::protocol::MapServerOpcode::SetActorStatus), "actor status replacement status should use SetActorStatus");
    BAHAMUT_REQUIRE((ReadUInt16At(clear.payload, 0) == 3 && ReadUInt16At(clear.payload, 2) == 0), "actor status replacement clear should zero the slot");
    BAHAMUT_REQUIRE((ReadUInt16At(status.payload, 0) == 3 && ReadUInt16At(status.payload, 2) == 23129), "actor status replacement status should set the slot");
    BAHAMUT_REQUIRE((clear.gameMessage.has_value() && status.gameMessage.has_value() && statusTime.gameMessage.has_value() && clear.gameMessage->timestamp == 99 && status.gameMessage->timestamp == 99 && statusTime.gameMessage->timestamp == 99), "actor status replacement should preserve timestamp");
    BAHAMUT_REQUIRE((shownTime.has_value() && shownTime->size == sizeof(std::uint32_t)), "actor status replacement should include shown time property");
    BAHAMUT_REQUIRE((shownTime.has_value() && ReadUInt32At(statusTime.payload, shownTime->valueOffset) == 0x12345678), "actor status replacement should write shown time");
}

TEST_CASE("Actor status snapshot builds a status all packet", "[map][actor-status-update]")
{
    std::vector<bahamut::map::CharacterStatusEffect> statusEffects(2);
    statusEffects[0].statusId = 223129;
    statusEffects[1].statusId = 223130;

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::map::BuildActorStatusSnapshotPacket(0x100, statusEffects, 42);
    BAHAMUT_REQUIRE(packet.has_value(), "actor status snapshot should build");

    BAHAMUT_REQUIRE(HasOpcode(*packet, bahamut::protocol::MapServerOpcode::SetActorStatusAll), "actor status snapshot should use SetActorStatusAll");
    BAHAMUT_REQUIRE(packet->header.sourceId == 0x100, "actor status snapshot should preserve actor id");
    BAHAMUT_REQUIRE((packet->gameMessage.has_value() && packet->gameMessage->timestamp == 42), "actor status snapshot should preserve timestamp");
    BAHAMUT_REQUIRE(ReadUInt16At(packet->payload, 0) == 23129, "actor status snapshot should write first client status id");
    BAHAMUT_REQUIRE(ReadUInt16At(packet->payload, 2) == 23130, "actor status snapshot should write second client status id");
    BAHAMUT_REQUIRE(ReadUInt16At(packet->payload, 4) == 0, "actor status snapshot should zero-fill empty status slots");
}

TEST_CASE("Actor status snapshot rejects an invalid status effect id", "[map][actor-status-update]")
{
    std::vector<bahamut::map::CharacterStatusEffect> statusEffects(1);
    statusEffects[0].statusId = 55;

    std::optional<bahamut::protocol::SubPacket> packet =
        bahamut::map::BuildActorStatusSnapshotPacket(0x100, statusEffects);

    BAHAMUT_REQUIRE(!packet.has_value(), "actor status snapshot should reject raw status ids");
}

TEST_CASE("Actor status snapshot omits server-only gathering state", "[map][actor-status-update]")
{
    const std::vector<bahamut::map::CharacterStatusEffect> effects = {
        { 230105, 15, 1, 0, 1, 0 },
        { 223129, 30, 1, 0, 1, 0 },
        { 230106, 0, 1, 0, 1, 0 },
        { 223130, 45, 1, 0, 1, 0 },
    };
    const auto packet = bahamut::map::BuildActorStatusSnapshotPacket(0x100, effects);
    BAHAMUT_REQUIRE(packet.has_value(), "snapshot should retain valid internal effects");
    BAHAMUT_REQUIRE(ReadUInt16At(packet->payload, 0) == 23129, "first visible effect should occupy the first client slot");
    BAHAMUT_REQUIRE(ReadUInt16At(packet->payload, 2) == 23130, "second visible effect should occupy the next client slot");
    BAHAMUT_REQUIRE(ReadUInt16At(packet->payload, 4) == 0, "sense and search should not appear in the client snapshot");
    BAHAMUT_REQUIRE((effects[0].ClientStatusId() == 30105 && effects[2].ClientStatusId() == 30106), "sense and search should retain their internal identities");
}

TEST_CASE("Status effect container load from persistence resets and assigns generations", "[map][actor-status-update]")
{
    bahamut::map::StatusEffectContainer container;
    bahamut::map::StatusEffect          prior;
    prior.id = bahamut::map::ToEffectId(23128);
    BAHAMUT_REQUIRE(container.Add(prior) == bahamut::map::AddResult::Applied, "status generation setup should add a prior effect");

    const std::vector<bahamut::map::CharacterStatusEffect> rows = {
        { 223129, 30, 42, 3, 2, 7 },
        { 223130, 60, 75, 5, 1, 9 },
    };
    container.LoadFromPersistence(rows, 5000);
    const std::span<const bahamut::map::StatusEffect> firstLoad = container.Effects();
    BAHAMUT_REQUIRE(firstLoad.size() == rows.size(), "persistence load should restore every valid status row");

    const std::uint64_t firstGeneration  = firstLoad[0].instanceGeneration;
    const std::uint64_t secondGeneration = firstLoad[1].instanceGeneration;
    BAHAMUT_REQUIRE((firstGeneration == 1 && secondGeneration == 2), "persistence load should reset and assign monotonic generations");

    container.LoadFromPersistence(rows, 6000);
    const std::span<const bahamut::map::StatusEffect> secondLoad = container.Effects();
    BAHAMUT_REQUIRE((secondLoad.size() == rows.size() && secondLoad[0].instanceGeneration == firstGeneration && secondLoad[1].instanceGeneration == secondGeneration), "repeated persistence load should reset generation allocation safely");
}

TEST_CASE("Sanction keeps its wall-clock expiry across a persistence load", "[map][actor-status-update]")
{
    constexpr std::uint64_t kExpiresAt = 20000000U;
    const auto              sanction   = bahamut::map::StatusEffect::FromCharacterRow(
        { 223992, 10800, 0, 0, 0, kExpiresAt }, kExpiresAt - 60000U);
    BAHAMUT_REQUIRE(sanction.ExpiresAt() == kExpiresAt, "a reload must not restart the three hours");
    BAHAMUT_REQUIRE(sanction.IsExpired(kExpiresAt), "sanction ends at its stored expiry");
    BAHAMUT_REQUIRE(sanction.ToCharacterRow().extra == kExpiresAt, "the expiry is saved again");
}

} // namespace

TEST_CASE("Status effect overwrite policies decide whether an add replaces the held effect", "[map][status][actor-status-update]")
{
    using bahamut::map::AddPolicy;
    using bahamut::map::AddResult;

    const auto apply = [](bahamut::map::StatusEffectContainer& container,
                          const AddPolicy                      policy,
                          const std::uint64_t                  magnitude,
                          const std::uint32_t                  durationMs = 30000U)
    {
        bahamut::map::StatusEffect effect;
        effect.id         = bahamut::map::ToEffectId(23002);
        effect.magnitude  = magnitude;
        effect.durationMs = durationMs;
        return container.Add(effect, policy);
    };
    const auto held = [](const bahamut::map::StatusEffectContainer& container)
    {
        const auto* effect = container.Get(bahamut::map::ToEffectId(23002));
        REQUIRE(effect != nullptr);
        return effect->magnitude;
    };

    SECTION("overwrite 0 never replaces")
    {
        bahamut::map::StatusEffectContainer container;
        CHECK(apply(container, AddPolicy::KeepExisting, 5) == AddResult::Applied);
        CHECK(apply(container, AddPolicy::KeepExisting, 50) == AddResult::Rejected);
        CHECK(held(container) == 5U);
    }

    SECTION("overwrite 1 always takes the latest")
    {
        bahamut::map::StatusEffectContainer container;
        CHECK(apply(container, AddPolicy::Replace, 10) == AddResult::Applied);
        CHECK(apply(container, AddPolicy::Replace, 5) == AddResult::Applied);
        CHECK(held(container) == 5U);
        CHECK(apply(container, AddPolicy::Replace, 10) == AddResult::Applied);
        CHECK(held(container) == 10U);
    }

    SECTION("overwrite 2 keeps a stronger longer instance and replaces an equal")
    {
        bahamut::map::StatusEffectContainer container;
        CHECK(apply(container, AddPolicy::ReplaceIfNotWeaker, 10) == AddResult::Applied);
        const auto generation = container.Get(bahamut::map::ToEffectId(23002))->instanceGeneration;
        CHECK(apply(container, AddPolicy::ReplaceIfNotWeaker, 5, 20000U) == AddResult::Rejected);
        CHECK(held(container) == 10U);
        CHECK(container.Get(bahamut::map::ToEffectId(23002))->instanceGeneration == generation);
        CHECK(apply(container, AddPolicy::ReplaceIfNotWeaker, 10) == AddResult::Applied);
        CHECK(container.Get(bahamut::map::ToEffectId(23002))->instanceGeneration != generation);

        bahamut::map::StatusEffectContainer rising;
        CHECK(apply(rising, AddPolicy::ReplaceIfNotWeaker, 5) == AddResult::Applied);
        CHECK(apply(rising, AddPolicy::ReplaceIfNotWeaker, 10) == AddResult::Applied);
        CHECK(held(rising) == 10U);
    }

    SECTION("overwrite 3 replaces a strictly greater magnitude")
    {
        bahamut::map::StatusEffectContainer container;
        CHECK(apply(container, AddPolicy::ReplaceIfStronger, 10) == AddResult::Applied);
        CHECK(apply(container, AddPolicy::ReplaceIfStronger, 10) == AddResult::Rejected);
        CHECK(apply(container, AddPolicy::ReplaceIfStronger, 11) == AddResult::Applied);
        CHECK(held(container) == 11U);
    }

    SECTION("overwrite 2 accepts a longer or equal duration or magnitude")
    {
        bahamut::map::StatusEffectContainer container;
        CHECK(apply(container, AddPolicy::ReplaceIfNotWeaker, 10, 30000U) == AddResult::Applied);
        // Weaker and shorter loses.
        CHECK(apply(container, AddPolicy::ReplaceIfNotWeaker, 5, 20000U) == AddResult::Rejected);
        CHECK(held(container) == 10U);
        // Weaker but longer replaces.
        CHECK(apply(container, AddPolicy::ReplaceIfNotWeaker, 5, 40000U) == AddResult::Applied);
        CHECK(held(container) == 5U);
        // Stronger but shorter replaces.
        CHECK(apply(container, AddPolicy::ReplaceIfNotWeaker, 9, 10000U) == AddResult::Applied);
        CHECK(held(container) == 9U);
        // Weaker with an equal duration replaces.
        CHECK(apply(container, AddPolicy::ReplaceIfNotWeaker, 3, 10000U) == AddResult::Applied);
        CHECK(held(container) == 3U);
    }

    SECTION("overwrite 3 accepts a strictly longer duration or magnitude")
    {
        bahamut::map::StatusEffectContainer container;
        CHECK(apply(container, AddPolicy::ReplaceIfStronger, 10, 30000U) == AddResult::Applied);
        // Equal on both axes loses.
        CHECK(apply(container, AddPolicy::ReplaceIfStronger, 10, 30000U) == AddResult::Rejected);
        // Weaker and shorter loses.
        CHECK(apply(container, AddPolicy::ReplaceIfStronger, 4, 29000U) == AddResult::Rejected);
        // Equal magnitude but longer replaces.
        CHECK(apply(container, AddPolicy::ReplaceIfStronger, 10, 30001U) == AddResult::Applied);
        // Weaker but longer replaces.
        CHECK(apply(container, AddPolicy::ReplaceIfStronger, 2, 60000U) == AddResult::Applied);
        CHECK(held(container) == 2U);
        // Stronger but shorter replaces.
        CHECK(apply(container, AddPolicy::ReplaceIfStronger, 3, 1000U) == AddResult::Applied);
        CHECK(held(container) == 3U);
    }

    SECTION("a permanent duration ranks longest")
    {
        bahamut::map::StatusEffectContainer container;
        CHECK(apply(container, AddPolicy::ReplaceIfStronger, 10, 30000U) == AddResult::Applied);
        CHECK(apply(container, AddPolicy::ReplaceIfStronger, 10, 0U) == AddResult::Applied);
        CHECK(apply(container, AddPolicy::ReplaceIfStronger, 10, 90000U) == AddResult::Rejected);
        CHECK(bahamut::map::ReplacementAllowed(AddPolicy::ReplaceIfNotWeaker, 5, 30U, 4, 0U));
        CHECK_FALSE(bahamut::map::ReplacementAllowed(AddPolicy::ReplaceIfNotWeaker, 5, 0U, 4, 30U));
    }

    SECTION("overwrite 4 rejects a duplicate")
    {
        bahamut::map::StatusEffectContainer container;
        CHECK(apply(container, AddPolicy::RejectDuplicate, 1) == AddResult::Applied);
        CHECK(apply(container, AddPolicy::RejectDuplicate, 99) == AddResult::Rejected);
        CHECK(held(container) == 1U);
    }

    SECTION("column values map to policies and unknown values replace")
    {
        CHECK(bahamut::map::AddPolicyFromOverwrite(0) == AddPolicy::KeepExisting);
        CHECK(bahamut::map::AddPolicyFromOverwrite(2) == AddPolicy::ReplaceIfNotWeaker);
        CHECK(bahamut::map::AddPolicyFromOverwrite(4) == AddPolicy::RejectDuplicate);
        CHECK(bahamut::map::AddPolicyFromOverwrite(9) == AddPolicy::Replace);
    }
}

TEST_CASE("Crowd-control diminishing returns cover eleven groups", "[map][status][actor-status-update]")
{
    using bahamut::map::StatusEffectContainer;

    struct Group
    {
        std::uint32_t statusId;
        std::uint64_t windowMillis;
    };

    // Stun resets at 30 s, Petrification, Pacification and Amnesia at 300 s,
    // and the other groups at 180 s.
    constexpr std::array<Group, 12> groups{ {
        { 228021U, 180000U }, // Heavy
        { 223003U, 180000U }, // Slow
        { 223004U, 300000U }, // Petrification
        { 223005U, 180000U }, // Paralysis
        { 223006U, 180000U }, // Silence
        { 223007U, 180000U }, // Blind
        { 223013U, 300000U }, // Pacification
        { 223014U, 300000U }, // Amnesia
        { 223015U, 30000U },  // Stun
        { 228011U, 180000U }, // Bind
        { 228013U, 180000U }, // Bind II
        { 228001U, 180000U }, // Sleep
    } };
    for (const Group& group : groups)
    {
        CAPTURE(group.statusId);
        StatusEffectContainer holder;
        CHECK(holder.AdjustControlDuration(group.statusId, 30U, 1000U) == 30U);
        CHECK(holder.AdjustControlDuration(group.statusId, 30U, 2000U) == 15U);
        CHECK(holder.AdjustControlDuration(group.statusId, 30U, 3000U) == 7U);
        CHECK(holder.AdjustControlDuration(group.statusId, 30U, 4000U) == 0U);
        // The window starts at the first application and is not restarted.
        CHECK(holder.AdjustControlDuration(group.statusId, 30U, 1000U + group.windowMillis - 1U) == 0U);
        CHECK(holder.AdjustControlDuration(group.statusId, 30U, 1000U + group.windowMillis) == 30U);
    }

    SECTION("Bind and Bind II share one group and other groups stay independent")
    {
        StatusEffectContainer holder;
        CHECK(holder.AdjustControlDuration(228011U, 20U, 1000U) == 20U);
        CHECK(holder.AdjustControlDuration(228013U, 20U, 2000U) == 10U);
        CHECK(holder.AdjustControlDuration(228001U, 20U, 2000U) == 20U);
        CHECK(holder.AdjustControlDuration(223007U, 20U, 2000U) == 20U);
    }

    SECTION("a preview spends no step until it is recorded")
    {
        StatusEffectContainer holder;
        CHECK(holder.PreviewControlDuration(228001U, 30U, 1000U) == 30U);
        CHECK(holder.PreviewControlDuration(228001U, 30U, 1000U) == 30U);
        holder.RecordControlStep(228001U, 30U, 1000U);
        CHECK(holder.PreviewControlDuration(228001U, 30U, 2000U) == 15U);
        CHECK(holder.PreviewControlDuration(228001U, 30U, 2000U) == 15U);
        holder.RecordControlStep(228001U, 30U, 2000U);
        holder.RecordControlStep(228001U, 30U, 3000U);
        CHECK(holder.PreviewControlDuration(228001U, 30U, 4000U) == 0U);
        // An expired window previews a fresh ladder without resetting it.
        CHECK(holder.PreviewControlDuration(228001U, 30U, 1000U + 180000U) == 30U);
        CHECK(holder.PreviewControlDuration(228001U, 30U, 4000U) == 0U);
        // Other statuses and zero durations record nothing.
        holder.RecordControlStep(223009U, 30U, 1000U);
        holder.RecordControlStep(223006U, 0U, 1000U);
        CHECK(holder.PreviewControlDuration(223006U, 30U, 1000U) == 30U);
    }

    SECTION("other statuses and zero durations pass through")
    {
        StatusEffectContainer holder;
        for (int pass = 0; pass < 5; ++pass)
        {
            CHECK(holder.AdjustControlDuration(223009U, 30U, 1000U) == 30U); // Slowcast
            CHECK(holder.AdjustControlDuration(223011U, 30U, 1000U) == 30U); // Poison
        }
        CHECK(holder.AdjustControlDuration(228001U, 0U, 1000U) == 0U);
        CHECK(holder.AdjustControlDuration(228001U, 30U, 1000U) == 30U);
    }
}
