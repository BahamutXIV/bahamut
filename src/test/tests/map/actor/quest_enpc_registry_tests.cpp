#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "actor/quest_enpc_registry.h"
#include "actor/quest_state.h"
#include "harness/require.h"
#include "protocol/byte_buffer.h"

namespace
{

std::optional<std::uint16_t> ReadUInt16At(
    const std::vector<std::uint8_t>& payload,
    std::size_t                      offset)
{
    if (offset + sizeof(std::uint16_t) > payload.size())
    {
        return std::nullopt;
    }

    bahamut::protocol::ByteReader reader(std::span<const std::uint8_t>(payload).subspan(offset));
    return reader.ReadUInt16();
}

bool PayloadMatchesString(
    const std::vector<std::uint8_t>& payload,
    std::size_t                      offset,
    std::string_view                 value)
{
    if (offset + value.size() > payload.size())
    {
        return false;
    }

    for (std::size_t index = 0; index < value.size(); ++index)
    {
        if (payload[offset + index] != static_cast<std::uint8_t>(value[index]))
        {
            return false;
        }
    }

    return true;
}

TEST_CASE("Starter registry has Yda and Papalymo", "[map][quest-enpc-registry]")
{
    bahamut::map::QuestEnpcRegistry registry = bahamut::map::MakeStarterQuestEnpcRegistry();

    BAHAMUT_REQUIRE(registry.Size() == 494, "starter registry should hold 494 entries");
    BAHAMUT_REQUIRE(registry.Lookup(bahamut::map::kQuestEnpcYdaActorClassId) != nullptr, "starter registry should contain Yda by class id");
    BAHAMUT_REQUIRE(registry.Lookup(bahamut::map::kQuestEnpcPapalymoActorClassId) != nullptr, "starter registry should contain Papalymo by class id");
    BAHAMUT_REQUIRE(registry.Lookup(1000841) != nullptr, "starter registry should contain the Man0u1 Momodi entry");
    BAHAMUT_REQUIRE(registry.Lookup(9999999) == nullptr, "lookup for an unknown class id should return nullptr");
}

TEST_CASE("Starter registry has the Gridania opener enpcs", "[map][quest-enpc-registry]")
{
    bahamut::map::QuestEnpcRegistry registry = bahamut::map::MakeStarterQuestEnpcRegistry();

    struct GridaniaEnpcExpectation
    {
        std::uint32_t    actorClassId;
        std::string_view uniqueId;
    };

    constexpr GridaniaEnpcExpectation kGridaniaEnpcs[] = {
        { 1000017, "Farrimond" },
        { 1000683, "Cecilia" },
        { 1000680, "Swethyna" },
        { 1000876, "Tkebbe" },
        { 1000951, "Lonsygg" },
        { 1099046, "Gridania_Opening_Exit" },
        { 1099047, "Gridania_Blocker1" },
    };

    for (const GridaniaEnpcExpectation& expected : kGridaniaEnpcs)
    {
        const bahamut::map::QuestEnpcRegistryEntry* entry = registry.Lookup(expected.actorClassId);
        BAHAMUT_REQUIRE(entry != nullptr, "Gridania opener ENpc should be registered");
        BAHAMUT_REQUIRE((entry->actorId == 0 && entry->uniqueId == expected.uniqueId), "Gridania opener ENpc should resolve by its seed unique_id");
    }

    const bahamut::map::QuestEnpcRegistryEntry* farrimond = registry.Lookup(1000017);
    const bahamut::map::QuestEnpcRegistryEntry* guildPush = registry.Lookup(1099046);
    const bahamut::map::QuestEnpcRegistryEntry* blocker   = registry.Lookup(1099047);

    BAHAMUT_REQUIRE((farrimond->conditions.talkEventConditions.size() == 1 && farrimond->conditions.pushWithCircleEventConditions.empty()), "Gridania crowd ENpc should be talk-only");
    BAHAMUT_REQUIRE((guildPush->conditions.talkEventConditions.empty() && guildPush->conditions.pushWithCircleEventConditions.size() == 1), "Gridania guild trigger should be push-only");
    BAHAMUT_REQUIRE((blocker->conditions.talkEventConditions.empty() && blocker->conditions.pushWithCircleEventConditions.size() == 1), "Gridania boundary blocker should be push-only");
}

TEST_CASE("Starter registry has the city opener enpcs", "[map][quest-enpc-registry]")
{
    bahamut::map::QuestEnpcRegistry registry = bahamut::map::MakeStarterQuestEnpcRegistry();

    const bahamut::map::QuestEnpcRegistryEntry* welltraveled = registry.Lookup(1000438);
    const bahamut::map::QuestEnpcRegistryEntry* rostnsthal   = registry.Lookup(1001652);
    const bahamut::map::QuestEnpcRegistryEntry* ascilia      = registry.Lookup(1000042);
    const bahamut::map::QuestEnpcRegistryEntry* limsaExit    = registry.Lookup(1090025);
    const bahamut::map::QuestEnpcRegistryEntry* uldahExit    = registry.Lookup(1099046);
    const bahamut::map::QuestEnpcRegistryEntry* uldahStopper = registry.Lookup(1090373);
    const bahamut::map::QuestEnpcRegistryEntry* hob          = registry.Lookup(1000151);

    BAHAMUT_REQUIRE((welltraveled != nullptr && rostnsthal != nullptr && ascilia != nullptr && limsaExit != nullptr && uldahExit != nullptr && uldahStopper != nullptr && hob != nullptr), "city-opener ENpc entries should all be registered");

    BAHAMUT_REQUIRE((welltraveled->conditions.talkEventConditions.size() == 1 && welltraveled->conditions.pushWithCircleEventConditions.empty()), "talk-only ENpc should carry one talkDefault and no push");
    BAHAMUT_REQUIRE(welltraveled->conditions.talkEventConditions.front().conditionName == "talkDefault", "talk-only ENpc talk condition should be talkDefault");
    BAHAMUT_REQUIRE(welltraveled->flagGraphic == bahamut::map::QuestFlagGraphic::None, "town ENpc graphic comes from the runtime setENpc flag, so registry is None");
    BAHAMUT_REQUIRE((rostnsthal->conditions.talkEventConditions.size() == 1 && rostnsthal->conditions.pushWithCircleEventConditions.size() == 1), "Rostnsthal should carry both talk and push conditions");
    BAHAMUT_REQUIRE((ascilia->conditions.talkEventConditions.size() == 1 && ascilia->conditions.pushWithCircleEventConditions.size() == 1), "Ascilia should carry both talk and push conditions");
    BAHAMUT_REQUIRE((limsaExit->conditions.talkEventConditions.empty() && limsaExit->conditions.pushWithCircleEventConditions.size() == 1), "Limsa exit trigger should be push-only");
    BAHAMUT_REQUIRE(uldahExit->conditions.pushWithCircleEventConditions.front().conditionName == "pushDefault", "Ul'dah opening exit push condition should be pushDefault");
    BAHAMUT_REQUIRE((uldahStopper->conditions.talkEventConditions.empty() && uldahStopper->conditions.pushWithCircleEventConditions.empty()), "Ul'dah opening stopper should carry no client event conditions");
    BAHAMUT_REQUIRE(hob->conditions.talkEventConditions.size() == 1, "Hob should be talk-enabled");
    BAHAMUT_REQUIRE((welltraveled->actorId == 0 && welltraveled->uniqueId == "Well_Traveled_Merchant"), "talk town ENpc should resolve by unique_id, not a baked actorId");
    BAHAMUT_REQUIRE((rostnsthal->uniqueId == "Rostnsthal" && limsaExit->uniqueId == "Exit_Door" && hob->uniqueId == "Hob"), "Limsa beat ENpcs should carry their spawn unique_ids");
    BAHAMUT_REQUIRE((limsaExit->actorId == 0 && uldahStopper->actorId == 0 && hob->actorId == 0), "town ENpcs should carry no baked static actorId");
    BAHAMUT_REQUIRE((ascilia->uniqueId == "Ascilia" && uldahStopper->uniqueId == "Opening_Stoper_Uldah"), "Ul'dah town ENpcs should carry their spawn unique_ids");
}

TEST_CASE("Uldah shared class entries carry all candidate unique ids", "[map][quest-enpc-registry]")
{
    bahamut::map::QuestEnpcRegistry registry = bahamut::map::MakeStarterQuestEnpcRegistry();

    const bahamut::map::QuestEnpcRegistryEntry* exitTrigger = registry.Lookup(1090372);
    const bahamut::map::QuestEnpcRegistryEntry* openingExit = registry.Lookup(1099046);
    BAHAMUT_REQUIRE((exitTrigger != nullptr && openingExit != nullptr), "shared-class opener entries should be registered");

    const auto carries = [](const bahamut::map::QuestEnpcRegistryEntry& entry,
                            std::string_view                            candidate)
    {
        if (entry.uniqueId == candidate)
        {
            return true;
        }
        for (const std::string& alt : entry.altUniqueIds)
        {
            if (alt == candidate)
            {
                return true;
            }
        }
        return false;
    };

    BAHAMUT_REQUIRE((carries(*exitTrigger, "Exit_Trigger") && carries(*exitTrigger, "Blocker1") && carries(*exitTrigger, "Blocker2")), "1090372 should carry exit_trigger plus both blocker candidates");
    BAHAMUT_REQUIRE((carries(*openingExit, "Gridania_Opening_Exit") && carries(*openingExit, "Uldah_Opening_Exit")), "1099046 should carry both the Gridania and Ul'dah opening-exit candidates");
}

TEST_CASE("Door entries carry push enabled by default", "[map][quest-enpc-registry]")
{
    bahamut::map::QuestEnpcRegistry registry = bahamut::map::MakeStarterQuestEnpcRegistry();

    const bahamut::map::QuestEnpcRegistryEntry* exitDoor    = registry.Lookup(1090160);
    const bahamut::map::QuestEnpcRegistryEntry* officeWDoor = registry.Lookup(1090161);
    const bahamut::map::QuestEnpcRegistryEntry* officeEDoor = registry.Lookup(1090162);
    const bahamut::map::QuestEnpcRegistryEntry* nonDoor     = registry.Lookup(1090372);
    BAHAMUT_REQUIRE((exitDoor != nullptr && officeWDoor != nullptr && officeEDoor != nullptr && nonDoor != nullptr), "door and non-door entries should be registered");

    BAHAMUT_REQUIRE(exitDoor->pushEnabledByDefault, "1090160 should carry pushEnabledByDefault");
    BAHAMUT_REQUIRE(officeWDoor->pushEnabledByDefault, "1090161 should carry pushEnabledByDefault");
    BAHAMUT_REQUIRE(officeEDoor->pushEnabledByDefault, "1090162 should carry pushEnabledByDefault");
    BAHAMUT_REQUIRE(!nonDoor->pushEnabledByDefault, "1090372 should not carry pushEnabledByDefault");
}

TEST_CASE("Starter registry has the man0l1 enpcs", "[map][quest-enpc-registry]")
{
    bahamut::map::QuestEnpcRegistry registry = bahamut::map::MakeStarterQuestEnpcRegistry();

    const auto carries = [](const bahamut::map::QuestEnpcRegistryEntry& entry,
                            std::string_view                            candidate)
    {
        if (entry.uniqueId == candidate)
        {
            return true;
        }
        for (const std::string& alt : entry.altUniqueIds)
        {
            if (alt == candidate)
            {
                return true;
            }
        }
        return false;
    };

    struct Man0l1EnpcExpectation
    {
        std::uint32_t    actorClassId;
        std::string_view uniqueId;
    };

    constexpr Man0l1EnpcExpectation kSeq000Enpcs[] = {
        { 1000001, "Yshtola" },
        { 1000075, "Crapulous_Adventurer" },
        { 1000076, "Duplicitous_Trader" },
        { 1000077, "Debonair_Pirate" },
        { 1000098, "Onyx_Haired_Adventurer" },
        { 1000099, "Skittish_Adventurer" },
        { 1000100, "Relaxing_Adventurer" },
        { 1000137, "Man0l1_Baderon" },
        { 1000167, "Mytesyn" },
        { 1001643, "Cocksure_Cockswain" },
        { 1001649, "Sententious_Sellsword" },
        { 1001650, "Solicitous_Sellsword" },
    };

    for (const Man0l1EnpcExpectation& expected : kSeq000Enpcs)
    {
        const bahamut::map::QuestEnpcRegistryEntry* entry = registry.Lookup(expected.actorClassId);
        BAHAMUT_REQUIRE(entry != nullptr, "Man0l1 SEQ_000 ENpc should be registered");
        BAHAMUT_REQUIRE((entry->actorId == 0 && carries(*entry, expected.uniqueId)), "Man0l1 SEQ_000 ENpc should resolve by its seed unique_id");
    }

    const bahamut::map::QuestEnpcRegistryEntry* baderon = registry.Lookup(1000137);
    BAHAMUT_REQUIRE((carries(*baderon, "Man0l1_Baderon") && carries(*baderon, "Baderon")), "Baderon should carry both the PA and public unique_id candidates");
    BAHAMUT_REQUIRE((baderon->conditions.talkEventConditions.size() == 1 && baderon->conditions.pushWithCircleEventConditions.empty()), "Baderon should be talk-only");

    constexpr std::uint32_t kMan0l1PushTriggers[] = {
        1090001, // Msk_Trigger
        1090003, // Echo_Exit_Trigger
        1090004, // Seafld0_Push_Limsa_Entrance
        1090006, // FSH_Trigger
        1090007, // Man0l1_Trigger_Armbsm
    };
    for (const std::uint32_t classId : kMan0l1PushTriggers)
    {
        const bahamut::map::QuestEnpcRegistryEntry* trigger = registry.Lookup(classId);
        BAHAMUT_REQUIRE(trigger != nullptr, "Man0l1 push trigger should be registered");
        BAHAMUT_REQUIRE((trigger->conditions.talkEventConditions.empty() && trigger->conditions.pushWithCircleEventConditions.size() == 1), "Man0l1 push trigger should be push-only");
    }

    const bahamut::map::QuestEnpcRegistryEntry* sisipuEmote = registry.Lookup(1000155);
    BAHAMUT_REQUIRE(sisipuEmote != nullptr, "Man0l1 Sisipu emote entry should be registered");
    BAHAMUT_REQUIRE(sisipuEmote->uniqueId == "Man0l1_Fsh_Sisipu", "Sisipu emote entry should carry its spawn unique_id");
    BAHAMUT_REQUIRE((sisipuEmote->conditions.talkEventConditions.size() == 1 && sisipuEmote->conditions.emoteEventConditions.size() == 6 && sisipuEmote->conditions.pushWithCircleEventConditions.empty()), "Sisipu emote entry should carry talkDefault plus six emote conditions");
    BAHAMUT_REQUIRE(sisipuEmote->conditions.emoteEventConditions.front().conditionName == "emoteDefault1", "Sisipu emote conditions should start at emoteDefault1");
}

TEST_CASE("Sisipu emote default 1 packet decodes at the correct offsets", "[map][quest-enpc-registry]")
{
    bahamut::map::QuestEnpcRegistry             registry = bahamut::map::MakeStarterQuestEnpcRegistry();
    const bahamut::map::QuestEnpcRegistryEntry* sisipu   = registry.Lookup(1000155);
    BAHAMUT_REQUIRE(sisipu != nullptr, "Sisipu entry should be registered for packet decode check");

    bahamut::map::ActorEventConditionPacketPlan plan =
        bahamut::map::BuildActorEventConditionPacketPlan(0x400, sisipu->conditions);
    BAHAMUT_REQUIRE(plan.Succeeded(), "Sisipu event condition plan should build");

    for (const bahamut::map::ActorEventConditionEntry& entry : plan.entries)
    {
        if (entry.kind != bahamut::map::ActorEventConditionEntryKind::SetEmoteEventConditionPacket ||
            entry.conditionName != "emoteDefault1")
        {
            continue;
        }

        BAHAMUT_REQUIRE(entry.HasPacket(), "emoteDefault1 entry should carry a built packet");

        std::optional<std::uint16_t> emoteId = ReadUInt16At(entry.packet->payload, 0x02);
        BAHAMUT_REQUIRE((emoteId.has_value() && *emoteId == 105), "emoteDefault1 packet should decode emoteId 105 at offset 0x02");
        BAHAMUT_REQUIRE(PayloadMatchesString(entry.packet->payload, 0x04, "emoteDefault1"), "emoteDefault1 packet should decode its condition name at offset 0x04");
        return;
    }

    BAHAMUT_REQUIRE(false, "emoteDefault1 entry should exist in the Sisipu condition plan");
}

TEST_CASE("Starter registry has the man0u1 enpcs", "[map][quest-enpc-registry]")
{
    bahamut::map::QuestEnpcRegistry registry = bahamut::map::MakeStarterQuestEnpcRegistry();

    const auto carries = [](const bahamut::map::QuestEnpcRegistryEntry& entry,
                            std::string_view                            candidate)
    {
        if (entry.uniqueId == candidate)
        {
            return true;
        }
        for (const std::string& alt : entry.altUniqueIds)
        {
            if (alt == candidate)
            {
                return true;
            }
        }
        return false;
    };

    struct Man0u1EnpcExpectation
    {
        std::uint32_t    actorClassId;
        std::string_view uniqueId;
    };

    constexpr Man0u1EnpcExpectation kMan0u1Enpcs[] = {
        { 1000841, "Momodi" },
        { 1000948, "Man0u1_Qs_Thancred" },
        { 1090286, "Man0u1_Stairs_Trig" },
        { 1090288, "Man0u1_Stage_Trig" },
        { 1001054, "Man0u1_Corguevais_Echo" },
        { 1000038, "Man0u1_Flhaminn_Echo" },
        { 1000817, "Man0u1_Helpless_Hyur" },
        { 1000969, "Man0u1_Qmhalawi" },
        { 1000995, "Man0u1_Poorly_Outfitted_Glad" },
        { 1600040, "Pamisolaux" },
    };

    for (const Man0u1EnpcExpectation& expected : kMan0u1Enpcs)
    {
        const bahamut::map::QuestEnpcRegistryEntry* entry = registry.Lookup(expected.actorClassId);
        BAHAMUT_REQUIRE(entry != nullptr, "Man0u1 ENpc should be registered");
        BAHAMUT_REQUIRE((entry->actorId == 0 && carries(*entry, expected.uniqueId)), "Man0u1 ENpc should resolve by its seed unique_id");
    }

    const bahamut::map::QuestEnpcRegistryEntry* otopa = registry.Lookup(1000864);
    BAHAMUT_REQUIRE((otopa != nullptr && carries(*otopa, "Otopa_Pottopa") && carries(*otopa, "Man0u1_Qs_Otopa_Pottopa")), "Otopa Pottopa should carry both the public and Quicksand-scene unique_ids");

    // 1000038's only world spawn is the camp echo; retail keeps the Concern
    // stage empty until SEQ_075 and renders her in the payment cutscene. The
    // gate-muster class 1099100 is a cutscene/duty-ally variant with no world
    // spawn, so it stays unregistered.
    const bahamut::map::QuestEnpcRegistryEntry* stage = registry.Lookup(1000038);
    BAHAMUT_REQUIRE((stage != nullptr && stage->uniqueId == "Man0u1_Flhaminn_Echo"), "the F'lhaminn entry should resolve the camp echo only");
    BAHAMUT_REQUIRE(registry.Lookup(1099100) == nullptr, "the gate-muster F'lhaminn should not be registered as a world ENpc");

    // The camp echo spawns in private area 170/4; the coliseum Yoyobina class
    // has no spawn row. Guild Exit door 1090287 belonged to PA 209/7, and the
    // stairs cutscene ejects straight to the public hall. The ward beat is in
    // zone 180 with no Faustigeant talk.
    for (const std::uint32_t retired : { 1000927U, 1001515U, 1000043U, 1090287U, 1000852U })
    {
        BAHAMUT_REQUIRE(registry.Lookup(retired) == nullptr, "retired Man0u1 public-spawn classes should not be registered");
    }
    // Thancred's class has no Man0u1 spawn and serves the Com0u5 dock talk.
    const bahamut::map::QuestEnpcRegistryEntry* thancred = registry.Lookup(1000185);
    BAHAMUT_REQUIRE((thancred != nullptr && thancred->uniqueId == "Com0u5_Thancred_Dock" && std::none_of(thancred->altUniqueIds.begin(), thancred->altUniqueIds.end(), [](const std::string& uid)
                                                                                                         {
                                                                                                             return uid.starts_with("Man0u1_");
                                                                                                         })),
                    "Thancred's class should resolve only to its Com0u5 entry");

    // The camp echo Ascilia is the opener's class, so its uid has to ride as an
    // alt on the starter entry or the opening push tutorial gets dropped.
    const bahamut::map::QuestEnpcRegistryEntry* ascilia = registry.Lookup(1000042);
    BAHAMUT_REQUIRE((ascilia != nullptr && carries(*ascilia, "Ascilia") && carries(*ascilia, "Man0u1_Ascilia_Echo") && ascilia->conditions.pushWithCircleEventConditions.size() == 1), "Ascilia should carry the camp echo uid and keep her push tutorial");

    const bahamut::map::QuestEnpcRegistryEntry* campEchoTrig = registry.Lookup(1090077);
    BAHAMUT_REQUIRE((campEchoTrig != nullptr && campEchoTrig->uniqueId == "Man0u1_Camp_Echo_Trig" && campEchoTrig->conditions.talkEventConditions.empty() && campEchoTrig->conditions.noticeEventConditions.size() == 1 && campEchoTrig->conditions.pushWithCircleEventConditions.size() == 1 && campEchoTrig->conditions.pushWithCircleEventConditions.front().radius == 10.0F && !campEchoTrig->conditions.pushWithCircleEventConditions.front().silent), "the camp echo trigger should arm notice plus a loud radius-10 push");

    const bahamut::map::QuestEnpcRegistryEntry* wardDoor  = registry.Lookup(1090119);
    const bahamut::map::QuestEnpcRegistryEntry* gateTrig  = registry.Lookup(1090285);
    const bahamut::map::QuestEnpcRegistryEntry* arenaTrig = registry.Lookup(1090283);
    BAHAMUT_REQUIRE((wardDoor != nullptr && gateTrig != nullptr && arenaTrig != nullptr), "Man0u1 triggers should be registered");
    BAHAMUT_REQUIRE((wardDoor->conditions.talkEventConditions.empty() && wardDoor->conditions.noticeEventConditions.size() == 1 && wardDoor->conditions.pushWithCircleEventConditions.size() == 1 && wardDoor->conditions.pushWithCircleEventConditions.front().radius == 6.0F), "the ward door should arm notice plus a radius-6 push");
    BAHAMUT_REQUIRE(wardDoor->uniqueId == "Ward_Door", "the ward door should carry its public unique_id, no PA alt");

    const bahamut::map::QuestEnpcRegistryEntry* seq100Trig = registry.Lookup(1090121);
    const bahamut::map::QuestEnpcRegistryEntry* seq105Trig = registry.Lookup(1090120);
    BAHAMUT_REQUIRE((seq100Trig != nullptr && seq105Trig != nullptr), "the ward rounds and exit triggers should be registered");
    BAHAMUT_REQUIRE((seq100Trig->uniqueId == "Man0u1_Seq100_Trig" && seq100Trig->conditions.talkEventConditions.empty() && seq100Trig->conditions.noticeEventConditions.size() == 1 && seq100Trig->conditions.pushWithCircleEventConditions.size() == 1 && seq100Trig->conditions.pushWithCircleEventConditions.front().radius == 2.0F), "the sickroom-rounds trigger should arm notice plus a radius-2 push");
    BAHAMUT_REQUIRE((seq105Trig->uniqueId == "Man0u1_Seq105_Trig" && seq105Trig->conditions.talkEventConditions.empty() && seq105Trig->conditions.noticeEventConditions.size() == 1 && seq105Trig->conditions.pushWithCircleEventConditions.size() == 1 && seq105Trig->conditions.pushWithCircleEventConditions.front().radius == 2.0F), "the ward exit trigger should arm notice plus a radius-2 push");

    BAHAMUT_REQUIRE((gateTrig->conditions.talkEventConditions.empty() && gateTrig->conditions.noticeEventConditions.empty() && gateTrig->conditions.pushWithCircleEventConditions.size() == 1 && gateTrig->conditions.pushWithCircleEventConditions.front().radius == 10.0F), "the Gate of Nald trigger should be push-only at radius 10");
    BAHAMUT_REQUIRE((arenaTrig->conditions.talkEventConditions.size() == 1 && arenaTrig->conditions.noticeEventConditions.size() == 1 && arenaTrig->conditions.pushWithCircleEventConditions.size() == 1 && arenaTrig->conditions.pushWithCircleEventConditions.front().radius == 12.0F), "the arena gate trigger should arm talk, notice, and a radius-12 push");
    BAHAMUT_REQUIRE((carries(*arenaTrig, "Man0u1_Arena_Gate_Trig") && carries(*arenaTrig, "Man0u1_Coliseum_Entry_Trig")), "1090283 should carry both the arena gate and coliseum entrance unique_ids");

    constexpr std::uint32_t kMan0u1EmoteEnpcs[] = { 1000842, 1001283, 1001284 };
    constexpr std::uint16_t kMan0u1EmoteIds[]   = { 103, 108, 121, 125, 140, 135 };
    for (const std::uint32_t classId : kMan0u1EmoteEnpcs)
    {
        const bahamut::map::QuestEnpcRegistryEntry* entry = registry.Lookup(classId);
        BAHAMUT_REQUIRE((entry != nullptr && entry->conditions.talkEventConditions.size() == 1 && entry->conditions.emoteEventConditions.size() == 6), "Man0u1 emote ENpc should carry talkDefault plus six emote conditions");
        for (std::size_t index = 0; index < 6; ++index)
        {
            BAHAMUT_REQUIRE(entry->conditions.emoteEventConditions[index].emoteId == kMan0u1EmoteIds[index], "Man0u1 emote ENpc should carry the calming emote set");
        }
    }

    // man0l1's Sisipu keeps the hand-signal set the fishing lesson teaches.
    const bahamut::map::QuestEnpcRegistryEntry* sisipu = registry.Lookup(1000155);
    BAHAMUT_REQUIRE((sisipu != nullptr && sisipu->conditions.emoteEventConditions.size() == 6), "Sisipu should still carry six emote conditions");
    BAHAMUT_REQUIRE(sisipu->conditions.emoteEventConditions.front().emoteId == 105, "Sisipu should keep the man0l1 hand-signal emote set");
}

TEST_CASE("Starter registry has the man0g1 enpcs", "[map][quest-enpc-registry]")
{
    bahamut::map::QuestEnpcRegistry registry = bahamut::map::MakeStarterQuestEnpcRegistry();

    const auto carries = [](const bahamut::map::QuestEnpcRegistryEntry& entry,
                            std::string_view                            candidate)
    {
        if (entry.uniqueId == candidate)
        {
            return true;
        }
        for (const std::string& alt : entry.altUniqueIds)
        {
            if (alt == candidate)
            {
                return true;
            }
        }
        return false;
    };

    const bahamut::map::QuestEnpcRegistryEntry* aunillie = registry.Lookup(1000410);
    BAHAMUT_REQUIRE(aunillie != nullptr, "Man0g1 Aunillie entry should be registered");
    BAHAMUT_REQUIRE((aunillie->conditions.talkEventConditions.size() == 1 && aunillie->conditions.noticeEventConditions.size() == 1 && aunillie->conditions.emoteEventConditions.size() == 1), "Man0g1 kid ENpc should carry talkDefault, noticeEvent, and exactly one emote");
    BAHAMUT_REQUIRE((aunillie->conditions.emoteEventConditions.front().emoteId == 108 && aunillie->conditions.emoteEventConditions.front().conditionName == "emoteDefault1"), "Man0g1 kid ENpc's single emote should carry its assigned emoteId under emoteDefault1");

    const bahamut::map::QuestEnpcRegistryEntry* stumpExit = registry.Lookup(1090204);
    BAHAMUT_REQUIRE(stumpExit != nullptr, "Man0g1 stump exit trigger should be registered");
    BAHAMUT_REQUIRE(stumpExit->conditions.pushWithCircleEventConditions.size() == 1, "Man0g1 stump exit trigger should carry exactly one push condition");
    const bahamut::map::PushCircleEventCondition& stumpExitPush =
        stumpExit->conditions.pushWithCircleEventConditions.front();
    BAHAMUT_REQUIRE((stumpExitPush.radius == 15.0F && stumpExitPush.outwards), "Man0g1 stump exit trigger should push outward at radius 15");

    const bahamut::map::QuestEnpcRegistryEntry* gateTrigger = registry.Lookup(1090202);
    BAHAMUT_REQUIRE(gateTrigger != nullptr, "Man0g1 gate trigger should be registered");
    const bahamut::map::PushCircleEventCondition& gatePush =
        gateTrigger->conditions.pushWithCircleEventConditions.front();
    BAHAMUT_REQUIRE((gatePush.radius == 25.0F && !gatePush.outwards), "Man0g1 gate trigger should push inward at radius 25");

    const bahamut::map::QuestEnpcRegistryEntry* farrimond = registry.Lookup(1000017);
    BAHAMUT_REQUIRE(farrimond != nullptr, "shared Farrimond entry should be registered");
    BAHAMUT_REQUIRE(farrimond->uniqueId == "Farrimond", "shared class id should keep the starter registration's primary unique_id");
    BAHAMUT_REQUIRE((carries(*farrimond, "Man0g1_Pa3_Farrimond") && carries(*farrimond, "Man0g1_Pa4_Farrimond")), "shared class id should carry the Man0g1 unique_ids as alts");
}

TEST_CASE("Yda entry shape matches evidence", "[map][quest-enpc-registry]")
{
    bahamut::map::QuestEnpcRegistry             registry = bahamut::map::MakeStarterQuestEnpcRegistry();
    const bahamut::map::QuestEnpcRegistryEntry* yda =
        registry.Lookup(bahamut::map::kQuestEnpcYdaActorClassId);
    BAHAMUT_REQUIRE(yda != nullptr, "Yda entry should exist for shape check");

    BAHAMUT_REQUIRE((yda->actorId == 0 && yda->uniqueId == "Yda"), "Yda entry should resolve its spawned actor by unique id");
    BAHAMUT_REQUIRE(yda->flagGraphic == bahamut::map::QuestFlagGraphic::Map, "Yda entry should carry the Map quest graphic (iconCode 0x2)");
    BAHAMUT_REQUIRE(yda->conditions.talkEventConditions.size() == 1, "Yda entry should carry exactly one talk condition");
    BAHAMUT_REQUIRE(yda->conditions.talkEventConditions.front().conditionName == "talkDefault", "Yda talk condition should be talkDefault");
    BAHAMUT_REQUIRE(yda->conditions.noticeEventConditions.size() == 1, "Yda entry should carry exactly one notice condition");
    BAHAMUT_REQUIRE(yda->conditions.noticeEventConditions.front().conditionName == "noticeEvent", "Yda notice condition should be noticeEvent");
    BAHAMUT_REQUIRE(yda->conditions.pushWithCircleEventConditions.size() == 1, "Yda entry should carry exactly one push-circle condition");
    BAHAMUT_REQUIRE(yda->conditions.pushWithCircleEventConditions.front().conditionName == "pushDefault", "Yda push condition should be pushDefault");
}

TEST_CASE("Papalymo entry shape matches evidence", "[map][quest-enpc-registry]")
{
    bahamut::map::QuestEnpcRegistry             registry = bahamut::map::MakeStarterQuestEnpcRegistry();
    const bahamut::map::QuestEnpcRegistryEntry* papalymo =
        registry.Lookup(bahamut::map::kQuestEnpcPapalymoActorClassId);
    BAHAMUT_REQUIRE(papalymo != nullptr, "Papalymo entry should exist for shape check");

    BAHAMUT_REQUIRE((papalymo->actorId == 0 && papalymo->uniqueId == "Papalymo"), "Papalymo entry should resolve its spawned actor by unique id");
    BAHAMUT_REQUIRE(papalymo->flagGraphic == bahamut::map::QuestFlagGraphic::None, "Papalymo entry should carry no quest graphic (iconCode 0x0)");
    BAHAMUT_REQUIRE(papalymo->conditions.talkEventConditions.size() == 1, "Papalymo entry should carry exactly one talk condition");
    BAHAMUT_REQUIRE(papalymo->conditions.noticeEventConditions.size() == 1, "Papalymo entry should carry exactly one notice condition");
    BAHAMUT_REQUIRE(papalymo->conditions.pushWithCircleEventConditions.empty(), "Papalymo entry should not carry any push condition");
}

// Exhaustive pin fixture for MakeStarterQuestEnpcRegistry(): one row per
// registry entry, diffed field-by-field against Lookup() results below. It
// pins the generated registry (src/map/actor/quest_enpc_registry_data.inc,
// from data/quest_enpc_conditions.yaml) to its wire-visible fields.
struct ExpectedEntry
{
    std::uint32_t                                       actorClassId;
    std::uint32_t                                       actorId;
    std::string                                         uniqueId;
    std::vector<std::string>                            altUniqueIds;
    bahamut::map::QuestFlagGraphic                      flagGraphic;
    std::vector<bahamut::map::TalkEventCondition>       talk;
    std::vector<bahamut::map::NoticeEventCondition>     notice;
    std::vector<bahamut::map::EmoteEventCondition>      emote;
    std::vector<bahamut::map::PushCircleEventCondition> push;
};

#include "quest_enpc_registry_expected_data.inc"

bool TalkEqual(const bahamut::map::TalkEventCondition& a, const bahamut::map::TalkEventCondition& b)
{
    return a.priority == b.priority && a.nonBlocking == b.nonBlocking && a.conditionName == b.conditionName;
}

bool NoticeEqual(const bahamut::map::NoticeEventCondition& a, const bahamut::map::NoticeEventCondition& b)
{
    return a.unknown1 == b.unknown1 && a.unknown2 == b.unknown2 && a.conditionName == b.conditionName;
}

bool EmoteEqual(const bahamut::map::EmoteEventCondition& a, const bahamut::map::EmoteEventCondition& b)
{
    return a.unknown1 == b.unknown1 && a.unknown2 == b.unknown2 && a.emoteId == b.emoteId && a.conditionName == b.conditionName;
}

bool PushEqual(const bahamut::map::PushCircleEventCondition& a, const bahamut::map::PushCircleEventCondition& b)
{
    return a.conditionName == b.conditionName && a.radius == b.radius && a.outwards == b.outwards && a.silent == b.silent && a.isEnabled == b.isEnabled;
}

template <typename T, typename Eq>
bool ListEqual(const std::vector<T>& a, const std::vector<T>& b, Eq eq)
{
    if (a.size() != b.size())
    {
        return false;
    }
    for (std::size_t index = 0; index < a.size(); ++index)
    {
        if (!eq(a[index], b[index]))
        {
            return false;
        }
    }
    return true;
}

// Only the three Sands door entries restore push on a quest clear. Every other
// entry's push is armed by a quest row alone.
TEST_CASE("Only door entries carry push enabled by default", "[map][quest-enpc-registry]")
{
    bahamut::map::QuestEnpcRegistry registry = bahamut::map::MakeStarterQuestEnpcRegistry();

    for (const ExpectedEntry& expected : kExpectedStarterRegistryEntries)
    {
        const bahamut::map::QuestEnpcRegistryEntry* entry  = registry.Lookup(expected.actorClassId);
        const bool                                  isDoor = expected.actorClassId >= 1090160 && expected.actorClassId <= 1090162;
        if (entry != nullptr)
        {
            BAHAMUT_REQUIRE(entry->pushEnabledByDefault == isDoor, "only the three Sands door entries carry pushEnabledByDefault");
        }
    }
}

TEST_CASE("Starter registry pins all entries exhaustively", "[map][quest-enpc-registry]")
{
    bahamut::map::QuestEnpcRegistry registry = bahamut::map::MakeStarterQuestEnpcRegistry();

    BAHAMUT_REQUIRE(registry.Size() == kExpectedStarterRegistryEntries.size(), "starter registry size should match the pinned entry count");

    for (const ExpectedEntry& expected : kExpectedStarterRegistryEntries)
    {
        const bahamut::map::QuestEnpcRegistryEntry* entry = registry.Lookup(expected.actorClassId);
        BAHAMUT_REQUIRE(entry != nullptr, "pinned actor class id should be registered");
        BAHAMUT_REQUIRE(entry->actorId == expected.actorId, "pinned entry actorId should match");
        BAHAMUT_REQUIRE(entry->uniqueId == expected.uniqueId, "pinned entry uniqueId should match");
        BAHAMUT_REQUIRE(entry->altUniqueIds == expected.altUniqueIds, "pinned entry altUniqueIds should match");
        BAHAMUT_REQUIRE(entry->flagGraphic == expected.flagGraphic, "pinned entry flagGraphic should match");
        BAHAMUT_REQUIRE(ListEqual(entry->conditions.talkEventConditions, expected.talk, TalkEqual), "pinned entry talkEventConditions should match");
        BAHAMUT_REQUIRE(ListEqual(entry->conditions.noticeEventConditions, expected.notice, NoticeEqual), "pinned entry noticeEventConditions should match");
        BAHAMUT_REQUIRE(ListEqual(entry->conditions.emoteEventConditions, expected.emote, EmoteEqual), "pinned entry emoteEventConditions should match");
        BAHAMUT_REQUIRE(ListEqual(entry->conditions.pushWithCircleEventConditions, expected.push, PushEqual), "pinned entry pushWithCircleEventConditions should match");
    }
}

TEST_CASE("Quest enpc registry register replaces an existing entry", "[map][quest-enpc-registry]")
{
    bahamut::map::QuestEnpcRegistry      registry;
    bahamut::map::QuestEnpcRegistryEntry first;
    first.actorClassId = 555;
    first.actorId      = 0x10000001U;
    first.flagGraphic  = bahamut::map::QuestFlagGraphic::None;
    registry.Register(first);

    bahamut::map::QuestEnpcRegistryEntry replacement;
    replacement.actorClassId = 555;
    replacement.actorId      = 0x10000002U;
    replacement.flagGraphic  = bahamut::map::QuestFlagGraphic::Plate;
    registry.Register(replacement);

    const bahamut::map::QuestEnpcRegistryEntry* found = registry.Lookup(555);

    BAHAMUT_REQUIRE(registry.Size() == 1, "duplicate Register should overwrite rather than grow the registry");
    BAHAMUT_REQUIRE(found != nullptr, "replaced entry should still be looked up");
    BAHAMUT_REQUIRE(found->actorId == 0x10000002U, "lookup should return the replacement entry");
    BAHAMUT_REQUIRE(found->flagGraphic == bahamut::map::QuestFlagGraphic::Plate, "lookup should return the replacement entry's flagGraphic");
}

} // namespace
