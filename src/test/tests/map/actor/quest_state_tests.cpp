#include <catch2/catch_test_macros.hpp>

#include <string_view>

#include "actor/quest_state.h"
#include "harness/require.h"

namespace
{

bahamut::map::QuestEnpc MakeEnpc(
    std::uint32_t classId,
    std::uint8_t  flagType,
    bool          talk,
    bool          emote,
    bool          push)
{
    bahamut::map::QuestEnpc enpc;
    enpc.actorClassId   = classId;
    enpc.questFlagType  = flagType;
    enpc.isSpawned      = true;
    enpc.isTalkEnabled  = talk;
    enpc.isEmoteEnabled = emote;
    enpc.isPushEnabled  = push;
    return enpc;
}

TEST_CASE("Adding a new enpc returns New", "[map][quest-state]")
{
    bahamut::map::QuestState state;
    bahamut::map::QuestEnpc  enpc = MakeEnpc(1001, 2, true, false, false);

    bahamut::map::AddEnpcOutcome outcome = state.AddEnpc(enpc);

    BAHAMUT_REQUIRE(outcome.kind == bahamut::map::AddEnpcOutcomeKind::New, "first add should return New outcome");
    BAHAMUT_REQUIRE(outcome.snapshot.actorClassId == 1001, "new outcome should carry the inserted enpc");
    BAHAMUT_REQUIRE(state.HasEnpc(1001), "current should hold the inserted enpc");
}

TEST_CASE("A recycled unchanged enpc returns Unchanged", "[map][quest-state]")
{
    bahamut::map::QuestState state;
    bahamut::map::QuestEnpc  enpc = MakeEnpc(2002, 1, true, true, false);

    state.AddEnpc(enpc);
    state.BeginSequenceSwap();

    bahamut::map::AddEnpcOutcome outcome = state.AddEnpc(enpc);

    BAHAMUT_REQUIRE(outcome.kind == bahamut::map::AddEnpcOutcomeKind::Unchanged, "re-adding identical enpc after swap should return Unchanged");
    BAHAMUT_REQUIRE(state.HasEnpc(2002), "current should hold the recycled enpc");
}

TEST_CASE("A recycled changed enpc returns Updated", "[map][quest-state]")
{
    bahamut::map::QuestState state;
    bahamut::map::QuestEnpc  original = MakeEnpc(3003, 2, true, false, false);

    state.AddEnpc(original);
    state.BeginSequenceSwap();

    bahamut::map::QuestEnpc      updated = MakeEnpc(3003, 1, true, true, true);
    bahamut::map::AddEnpcOutcome outcome = state.AddEnpc(updated);

    BAHAMUT_REQUIRE(outcome.kind == bahamut::map::AddEnpcOutcomeKind::Updated, "re-adding mutated enpc after swap should return Updated");
    BAHAMUT_REQUIRE(outcome.snapshot.questFlagType == 1, "updated outcome should carry the new state");
}

TEST_CASE("Quest state swap moves current to old", "[map][quest-state]")
{
    bahamut::map::QuestState state;
    state.AddEnpc(MakeEnpc(4004, 2, true, false, false));
    state.AddEnpc(MakeEnpc(4005, 1, true, true, false));

    state.BeginSequenceSwap();

    BAHAMUT_REQUIRE(state.Current().empty(), "current should empty after swap");
    BAHAMUT_REQUIRE(state.Old().size() == 2, "old should hold both pre-swap enpcs");
}

TEST_CASE("Draining stale enpcs clears old", "[map][quest-state]")
{
    bahamut::map::QuestState state;
    state.AddEnpc(MakeEnpc(5005, 2, true, false, false));
    state.BeginSequenceSwap();

    std::vector<bahamut::map::QuestEnpc> drained = state.DrainStaleEnpcs();

    BAHAMUT_REQUIRE(drained.size() == 1, "drain should return one stale enpc");
    BAHAMUT_REQUIRE(drained[0].actorClassId == 5005, "drained enpc should match the stale class id");
    BAHAMUT_REQUIRE(state.Old().empty(), "old should empty after drain");
}

TEST_CASE("Quest state swap clears recently pushed", "[map][quest-state]")
{
    bahamut::map::QuestState state;
    state.MarkRecentlyPushed(6006);

    state.BeginSequenceSwap();

    BAHAMUT_REQUIRE(!state.WasRecentlyPushed(6006), "swap should clear recently-pushed dedupe set");
}

TEST_CASE("Alias rows share a class without collision", "[map][quest-state]")
{
    bahamut::map::QuestState state;
    bahamut::map::QuestEnpc  fence = MakeEnpc(1090008, 2, false, true, false);
    fence.uniqueId                 = "Arc200_Fence";
    bahamut::map::QuestEnpc stairs = MakeEnpc(1090008, 2, false, true, false);
    stairs.uniqueId                = "Fsh306_Stairs";
    state.AddEnpc(fence);
    state.AddEnpc(stairs);

    state.BeginSequenceSwap();
    state.AddEnpc(stairs);
    std::vector<bahamut::map::QuestEnpc> drained = state.DrainStaleEnpcs();

    BAHAMUT_REQUIRE((drained.size() == 1 && drained[0].uniqueId == "Arc200_Fence"), "swap should drain only the alias that was not re-armed");
    BAHAMUT_REQUIRE((state.HasEnpc(1090008, "Fsh306_Stairs") && !state.HasEnpc(1090008, "Arc200_Fence")), "the re-armed alias should stay current");
    BAHAMUT_REQUIRE(!state.HasEnpc(1090008), "alias rows should not answer for the class-wide row");
}

TEST_CASE("Finding an enpc for an actor prefers the alias row", "[map][quest-state]")
{
    bahamut::map::QuestState state;
    bahamut::map::QuestEnpc  fence = MakeEnpc(1090008, 2, false, true, false);
    fence.uniqueId                 = "Arc200_Fence";
    state.AddEnpc(fence);

    BAHAMUT_REQUIRE(state.FindEnpcForActor(1090008, "Arc200_Fence") != nullptr, "the armed alias should project onto its actor");
    BAHAMUT_REQUIRE(state.FindEnpcForActor(1090008, "Fsh306_Stairs") == nullptr, "an alias row should not project onto a sibling alias");

    state.AddEnpc(MakeEnpc(1090008, 1, true, false, false));
    const bahamut::map::QuestEnpc* sibling = state.FindEnpcForActor(1090008, "Fsh306_Stairs");
    const bahamut::map::QuestEnpc* own     = state.FindEnpcForActor(1090008, "Arc200_Fence");
    BAHAMUT_REQUIRE((sibling != nullptr && sibling->uniqueId.empty()), "the class-wide row should cover aliases without their own row");
    BAHAMUT_REQUIRE((own != nullptr && own->uniqueId == "Arc200_Fence"), "an alias row should win over the class-wide row");
}

TEST_CASE("Recently pushed is tracked per alias", "[map][quest-state]")
{
    bahamut::map::QuestState state;
    state.MarkRecentlyPushed(1090008, "Arc200_Fence");

    BAHAMUT_REQUIRE(state.WasRecentlyPushed(1090008, "Arc200_Fence"), "the pushed alias should be remembered");
    BAHAMUT_REQUIRE((!state.WasRecentlyPushed(1090008, "Fsh306_Stairs") && !state.WasRecentlyPushed(1090008)), "a push on one alias should not suppress its siblings");
}

TEST_CASE("Quest actor id mapping round-trips", "[map][quest-state]")
{
    const std::uint32_t questId = 0x10001;
    const std::uint32_t actorId = bahamut::map::QuestActorIdFromId(questId);
    BAHAMUT_REQUIRE(actorId == 0xA0F10001U, "quest actor id should pack prefix with id");
    BAHAMUT_REQUIRE(bahamut::map::QuestIdFromActorId(actorId) == questId, "quest id should round-trip through actor id");
}

TEST_CASE("Quest flag graphic mapping covers known bytes and unknown bytes", "[map][quest-state]")
{
    BAHAMUT_REQUIRE(bahamut::map::QuestFlagGraphicFromByte(0) == bahamut::map::QuestFlagGraphic::None, "byte 0 should map to None graphic");
    BAHAMUT_REQUIRE(bahamut::map::QuestFlagGraphicFromByte(1) == bahamut::map::QuestFlagGraphic::Map, "byte 1 should map to Map graphic");
    BAHAMUT_REQUIRE(bahamut::map::QuestFlagGraphicFromByte(2) == bahamut::map::QuestFlagGraphic::Plate, "byte 2 should map to Plate graphic");
    BAHAMUT_REQUIRE(bahamut::map::QuestFlagGraphicFromByte(99) == bahamut::map::QuestFlagGraphic::None, "unknown byte should map to None graphic");
}

} // namespace
