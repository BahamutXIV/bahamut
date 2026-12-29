#include "common/db/fake_database.h"
#include "fixtures/map_engine_test_access.h"
#include "harness/character_interface_database.h"
#include "harness/event_packet_harness.h"
#include "harness/scoped_ipc_fixture.h"
#include "harness/test_application.h"
#include "harness/test_game_messages.h"
#include "harness/test_player.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <sol/sol.hpp>

#include "actor/achievement_data.h"
#include "actor/character_state.h"
#include "actor/static_actors.h"
#include "actor/status_effect_catalog.h"
#include "db/database.h"
#include "hash/murmur2.h"
#include "inventory/item_package.h"
#include "ipc_structs.h"
#include "lua/lua_host.h"
#include "map/map_runtime_movement.h"
#include "map/map_runtime_social.h"
#include "map_runtime.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/game_message_variants.h"
#include "protocol/game/support/lua_params.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "quest_journal.h"
#include "session_lifecycle.h"
#include "zone/zone_in_dispatch.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using bahamut::tests::harness::BuildEventUpdatePacket;

// Party admission into the Grand Company familiar trials (Breaking the Seals,
// Career Opportunities, The Price of Integrity): the leader enters with up to
// two party members, who share the leader's instance. The unlock duties of the Warrior (Pride and
// Duty), Black Mage (Hearing Voices), Monk (Brother from Another Mother), Paladin (Paladin's Pledge),
// Bard (A Song of Bards and Bowmen) and Dragoon (Eye of the Dragon) admit three.

namespace
{

constexpr std::uint32_t kLowerLaNoscea     = 128;
constexpr std::uint32_t kEasternLaNoscea   = 130;
constexpr std::uint32_t kEastShroud        = 151;
constexpr std::uint32_t kSouthShroud       = 154;
constexpr std::uint32_t kCentralShroud     = 155;
constexpr std::uint32_t kCentralThanalan   = 170;
constexpr std::uint32_t kEasternThanalan   = 171;
constexpr std::uint32_t kWesternThanalan   = 172;
constexpr std::uint64_t kTrialPartyGroupId = 0x5EA150000ULL;
constexpr std::uint32_t kLeader            = 0x100;
constexpr std::uint32_t kSecond            = 0x200;
constexpr std::uint32_t kThird             = 0x300;
constexpr std::uint32_t kFourth            = 0x400;
constexpr std::uint32_t kFifth             = 0x500;
// 0x0130 StartServerOrderEventFunction carries a delegated event as a string parameter.
constexpr std::uint16_t kEventFunctionOpcode    = 0x0130;
constexpr std::uint16_t kSetMapOpcode           = 0x0005;
constexpr std::uint16_t kAddActorOpcode         = 0x00CA;
constexpr std::uint16_t kRemoveActorOpcode      = 0x00CB;
constexpr std::uint16_t kContentMemberLimitText = 25087;
constexpr std::uint16_t kJournalUpdatedText     = 25116;
constexpr std::uint16_t kObjectivesCompleteText = 25225;
constexpr std::uint16_t kUnboundFromDutyText    = 50012;
// An unused character the interface database seeds; the interface only injects a query failure.
constexpr std::uint32_t kInterfaceCharacter = 0x900;

// One trial's quest-side facts; the fixture and cases read everything else off the engine.
struct TrialProfile
{
    const char*   name;
    std::uint32_t questId;
    // The public zone the trial is entered from, and a neighbouring public zone.
    std::uint32_t zoneId;
    std::uint32_t otherZoneId;
    const char*   area;
    const char*   director;
    const char*   winSignal;
    const char*   progVar;
    // The spawn the entry event targets: the invisible push trigger at
    // Urianger's post, or the raid's speaker. Urianger appears in entryEvent.
    const char*  entryActor;
    const char*  entryEventName;
    std::uint8_t entryEventType;
    // Null when the join answer warps with no further scene.
    const char* entryEvent;
    const char* aftermathEvent;
    // The entry actor's post: the trial lands there and returns there.
    bahamut::map::CharacterPosition post;
    // The entrants' quest phase and progress var when the entry opens.
    std::uint32_t questPhase = 1;
    std::int32_t  progress   = 10;
};

const TrialProfile kSeals{
    "Seals",
    111601,
    kSouthShroud,
    kCentralShroud,
    "SimpleContentCom0g101",
    "Quest/SimpleQuestBattle/QuestDirectorCom0g101",
    "com0g1FamiliarDefeated",
    "Quest[111601]Prog",
    "Com0g1_Urianger_Trigger",
    "pushDefault",
    2,
    "processEventUrianger",
    "processEventUriangerMore",
    { 1195.693, 0.076, 1090.484, 1.428 },
};

const TrialProfile kCareer{
    "Career",
    111801,
    kWesternThanalan,
    kCentralThanalan,
    "SimpleContentCom0u101",
    "Quest/SimpleQuestBattle/QuestDirectorCom0u101",
    "com0u1FamiliarDefeated",
    "Quest[111801]Prog",
    "Com0u1_Urianger_Trigger",
    "pushDefault",
    2,
    "processEvent_020",
    "processEvent_030",
    { -1722.310, 56.414, 102.220, -0.732 },
};

const TrialProfile kIntegrity{
    "Integrity",
    111401,
    kEasternLaNoscea,
    kLowerLaNoscea,
    "SimpleContentCom0l101",
    "Quest/SimpleQuestBattle/QuestDirectorCom0l101",
    "com0l1FamiliarDefeated",
    "Quest[111401]Prog",
    "Com0l1_Urianger_Trigger",
    "pushDefault",
    2,
    "processEvent_020",
    "processEvent_030",
    { 1528.580, 60.753, -1258.280, 2.474 },
};

const TrialProfile kAntlings{
    "Antlings",
    111201,
    kWesternThanalan,
    kCentralThanalan,
    "SimpleContentWar0j101",
    "Quest/SimpleQuestBattle/QuestDirectorWar0j101",
    "war0j1AntlingsDefeated",
    "Quest[111201]Prog",
    "War0j1_Battle_Entry",
    "pushDefault",
    2,
    nullptr,
    nullptr,
    { -1089.020, 56.660, 41.010, 0.000 },
};

const TrialProfile kGnats{
    "Gnats",
    111261,
    kWesternThanalan,
    kCentralThanalan,
    "SimpleContentBlm0j101",
    "Quest/SimpleQuestBattle/QuestDirectorBlm0j101",
    "blm0j1GnatsDefeated",
    "Quest[111261]Prog",
    "Blm0j1_Battle_Entry",
    "pushDefault",
    2,
    nullptr,
    nullptr,
    { -828.540, 120.150, -59.150, -2.356 },
    0,
    0,
};

const TrialProfile kImps{
    "Imps",
    111221,
    kEasternThanalan,
    kCentralThanalan,
    "SimpleContentMnk0j101",
    "Quest/SimpleQuestBattle/QuestDirectorMnk0j101",
    "mnk0j1ImpsDefeated",
    "Quest[111221]Prog",
    "Mnk0j1_Battle_Entry",
    "pushDefault",
    2,
    nullptr,
    nullptr,
    { 1283.360, 256.630, -127.500, 3.142 },
    1,
    10,
};

const TrialProfile kWanderers{
    "Wanderers",
    111281,
    kWesternThanalan,
    kCentralThanalan,
    "SimpleContentPld0j101",
    "Quest/SimpleQuestBattle/QuestDirectorPld0j101",
    "pld0j1WanderersDefeated",
    "Quest[111281]Prog",
    "Pld0j1_Battle_Entry",
    "pushDefault",
    2,
    nullptr,
    nullptr,
    { -1800.800, 72.259, 0.820, 0.000 },
};

const TrialProfile kCrabs{
    "Crabs",
    111321,
    kEastShroud,
    kCentralShroud,
    "SimpleContentDrg0j101",
    "Quest/SimpleQuestBattle/QuestDirectorDrg0j101",
    "drg0j1EnemiesDefeated",
    "Quest[111321]Prog",
    "Drg0j1_Battle_Entry",
    "pushDefault",
    2,
    nullptr,
    nullptr,
    { 1483.930, 15.500, -895.230, -1.830 },
};

const TrialProfile kShirrers{
    "Shirrers",
    111301,
    kSouthShroud,
    kCentralShroud,
    "SimpleContentBrd0j101",
    "Quest/SimpleQuestBattle/QuestDirectorBrd0j101",
    "brd0j1ShirrersDefeated",
    "Quest[111301]Prog",
    "Brd0j1_Battle_Entry",
    "pushDefault",
    2,
    nullptr,
    nullptr,
    { 1540.310, 0.070, 1018.760, 2.140 },
    2,
    20,
};

struct Recruit
{
    std::uint32_t sessionId = 0;
    bool          withQuest = true;
    std::uint8_t  mainSkill = static_cast<std::uint8_t>(bahamut::ClassId::Gla);
    // 0 seeds the recruit in the profile's zone.
    std::uint32_t zoneId = 0;
    double        offset = 0.0;
    std::uint16_t level  = 22;
    // A second combat class the recruit owns, with its weapon in the bag; 0 omits both.
    std::uint8_t  spareClassId     = 0;
    std::uint16_t spareClassLevel  = 0;
    std::uint32_t spareWeaponId    = 0;
    std::uint32_t spareWeaponDurab = 0;
    // The recruit's Grand Company and Skirmish lockout end. 0 leaves either unset.
    std::uint8_t  grandCompany  = 0;
    std::uint32_t skirmishTimer = 0;
    // Fills every free slot of the recruit's bag.
    bool fullBag = false;
    // Quests the recruit has already completed.
    std::vector<std::uint32_t> completedQuests{};
};

// A lancer's weapon, one slot each, fills a full bag.
constexpr std::uint32_t kBagFillerItemId = 4080001;

[[nodiscard]] std::string RecruitName(const TrialProfile& profile, std::uint32_t sessionId)
{
    const std::string prefix = std::string(profile.name) + ' ';
    switch (sessionId)
    {
        case kLeader:
            return prefix + "Leader";
        case kSecond:
            return prefix + "Second";
        case kThird:
            return prefix + "Third";
        case kFourth:
            return prefix + "Fourth";
        default:
            return prefix + "Fifth";
    }
}

// A delegated client event rides 0x0130 as a string Lua parameter: tag 0x02,
// the name bytes, then NUL.
[[nodiscard]] bool HasDelegatedEvent(
    const std::vector<bahamut::test::ClientSendView>& sends,
    std::string_view                                  functionName)
{
    std::vector<std::uint8_t> needle{ bahamut::protocol::game::support::LUA_PARAM_STRING };
    needle.insert(needle.end(), functionName.begin(), functionName.end());
    needle.push_back(0x00);
    return std::any_of(
        sends.begin(),
        sends.end(),
        [&needle](const bahamut::test::ClientSendView& send)
        {
            return send.opcode == kEventFunctionOpcode &&
                   std::search(send.payload.begin(), send.payload.end(), needle.begin(), needle.end()) !=
                       send.payload.end();
        });
}

// Opcodes and the printable runs of each payload, for failure messages.
[[nodiscard]] std::string DescribeSends(const std::vector<bahamut::test::ClientSendView>& sends)
{
    std::string described;
    for (const bahamut::test::ClientSendView& send : sends)
    {
        described += std::to_string(send.opcode) + "->" + std::to_string(send.targetId);
        std::string run;
        for (const std::uint8_t byte : send.payload)
        {
            if (byte >= 0x20 && byte < 0x7f)
            {
                run.push_back(static_cast<char>(byte));
                continue;
            }
            if (run.size() >= 4)
            {
                described += ":" + run;
            }
            run.clear();
        }
        described += ' ';
    }
    return described;
}

// The game message text ids a client received, in send order.
[[nodiscard]] std::vector<std::uint16_t> GameMessageTextIds(const std::vector<bahamut::test::ClientSendView>& sends)
{
    std::vector<std::uint16_t> textIds;
    for (const bahamut::test::ClientSendView& send : sends)
    {
        if (const auto view = bahamut::test::ReadGameMessage(send))
        {
            textIds.push_back(view->textId);
        }
    }
    return textIds;
}

// The first Lua param of a game message as a whole number.
[[nodiscard]] std::optional<std::uint32_t> FirstNumberParam(const bahamut::test::ClientSendView& send, const bahamut::test::GameMessageView& view)
{
    namespace support                        = bahamut::protocol::game::support;
    const std::vector<std::uint8_t>& payload = send.payload;
    if (payload.size() <= view.paramsOffset)
    {
        return std::nullopt;
    }
    const std::uint8_t tag   = payload[view.paramsOffset];
    const std::size_t  value = view.paramsOffset + 1;
    std::size_t        width = 0;
    if (tag == support::LUA_PARAM_INT32)
    {
        width = 4;
    }
    else if (tag == support::LUA_PARAM_SHORT)
    {
        width = 2;
    }
    else if (tag == support::LUA_PARAM_BYTE)
    {
        width = 1;
    }
    if (width == 0 || payload.size() < value + width)
    {
        return std::nullopt;
    }
    // Lua params are big-endian.
    std::uint32_t number = 0;
    for (std::size_t i = 0; i < width; ++i)
    {
        number = (number << 8) | payload[value + i];
    }
    return number;
}

[[nodiscard]] bool HasGameMessage(
    const std::vector<bahamut::test::ClientSendView>& sends,
    std::uint16_t                                     textId,
    std::uint32_t                                     param)
{
    return std::any_of(
        sends.begin(),
        sends.end(),
        [textId, param](const bahamut::test::ClientSendView& send)
        {
            const auto view = bahamut::test::ReadGameMessage(send);
            return view.has_value() && view->textId == textId && FirstNumberParam(send, *view) == param;
        });
}

class TrialParty
{
public:
    explicit TrialParty(const std::vector<Recruit>& recruits, const TrialProfile& profile = kSeals, bool scoped = false)
    : profile_{ profile }
    , app_{ bahamut::test::ProductionMapStaticData() }
    {
        if (scoped)
        {
            ipc_ = std::make_unique<bahamut::tests::harness::RecruitmentContentFixture>(app_.Runtime(), std::vector{ profile_.zoneId, profile_.otherZoneId });
        }
        for (const Recruit& recruit : recruits)
        {
            bahamut::test::PlayerSpec spec;
            spec.sessionId = recruit.sessionId;
            spec.name      = RecruitName(profile_, recruit.sessionId);
            spec.zoneId    = recruit.zoneId != 0 ? recruit.zoneId : profile_.zoneId;
            spec.position  = profile_.post;
            spec.position.x += recruit.offset;
            spec.mainSkill      = recruit.mainSkill;
            spec.mainSkillLevel = recruit.level;
            spec.gmLevel        = 3;
            if (recruit.withQuest)
            {
                spec.quests.push_back({ profile_.questId, profile_.questPhase });
            }
            bahamut::map::CharacterCore character = bahamut::test::MakeTestCharacter(spec);

            const auto skirmishSlot               = static_cast<std::size_t>(bahamut::map::CharacterTimerSlot::Skirmish);
            character.gcCurrent                   = recruit.grandCompany;
            character.timers.values[skirmishSlot] = recruit.skirmishTimer;
            character.completedQuests             = recruit.completedQuests;
            if (recruit.spareWeaponId != 0)
            {
                REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassIdFromValue(recruit.spareClassId), recruit.spareClassLevel));
                bahamut::map::CharacterInventoryItem weapon;
                weapon.serverItemId          = 0x5000 + recruit.sessionId;
                weapon.itemId                = recruit.spareWeaponId;
                weapon.quantity              = 1;
                weapon.quality               = 1;
                weapon.modifiers             = bahamut::map::CharacterItemModifiers{};
                weapon.modifiers->durability = recruit.spareWeaponDurab;
                const auto normal            = std::find_if(
                    character.itemPackages.begin(),
                    character.itemPackages.end(),
                    [](const bahamut::map::CharacterItemPackage& package)
                    {
                        return package.packageId == bahamut::map::kCharacterItemPackageNormal;
                    });
                REQUIRE(normal != character.itemPackages.end());
                normal->items.push_back(weapon);
            }
            if (recruit.fullBag)
            {
                const auto normal = std::find_if(
                    character.itemPackages.begin(),
                    character.itemPackages.end(),
                    [](const bahamut::map::CharacterItemPackage& package)
                    {
                        return package.packageId == bahamut::map::kCharacterItemPackageNormal;
                    });
                REQUIRE(normal != character.itemPackages.end());
                const std::optional<std::uint16_t> capacity = bahamut::map::GetCharacterItemPackageCapacity(bahamut::map::kCharacterItemPackageNormal);
                REQUIRE(capacity.has_value());
                for (std::uint64_t index = 0; normal->items.size() < *capacity; ++index)
                {
                    bahamut::map::CharacterInventoryItem filler;
                    filler.serverItemId = (static_cast<std::uint64_t>(recruit.sessionId) << 16) + index;
                    filler.itemId       = kBagFillerItemId;
                    filler.quantity     = 1;
                    filler.quality      = 1;
                    filler.modifiers    = bahamut::map::CharacterItemModifiers{};
                    normal->items.push_back(filler);
                }
            }
            app_.RegisterCharacter(std::move(character));
        }
        for (const Recruit& recruit : recruits)
        {
            players_.push_back(std::make_unique<bahamut::test::TestPlayer>(app_, recruit.sessionId));
            if (ipc_)
            {
                static_cast<void>(ipc_->Begin(recruit.sessionId, recruit.zoneId != 0 ? recruit.zoneId : profile_.zoneId));
                REQUIRE(players_.back()->FinishLogin().succeeded);
            }
            else
            {
                REQUIRE(players_.back()->Login().succeeded);
            }
            REQUIRE(players_.back()->CompleteZoneIn().succeeded);
            if (recruit.withQuest)
            {
                players_.back()->SeedCharVar(profile_.progVar, profile_.progress);
            }
        }
        entryActor_ = bahamut::test::ProductionScriptActorId(profile_.zoneId, profile_.entryActor);
        REQUIRE(entryActor_ != 0);
    }

    [[nodiscard]] const TrialProfile& Profile() const
    {
        return profile_;
    }

    [[nodiscard]] bahamut::map::MapRuntime& Runtime()
    {
        return app_.Runtime();
    }

    [[nodiscard]] bahamut::test::TestApplication& App()
    {
        return app_;
    }

    [[nodiscard]] bahamut::tests::harness::RecruitmentContentFixture& Ipc()
    {
        REQUIRE(ipc_);
        return *ipc_;
    }

    [[nodiscard]] bahamut::test::TestPlayer& Player(std::uint32_t sessionId)
    {
        for (auto& player : players_)
        {
            if (player->SessionId() == sessionId)
            {
                return *player;
            }
        }
        FAIL("no recruit " << sessionId);
        return *players_.front();
    }

    [[nodiscard]] bahamut::map::MapSession& Session(std::uint32_t sessionId)
    {
        bahamut::map::MapSession* session = Runtime().Sessions().GetSession(sessionId);
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        return *session;
    }

    void SyncParty(const std::vector<std::uint32_t>& members, std::uint64_t groupId = kTrialPartyGroupId)
    {
        bahamut::ipc::PartySync sync;
        sync.sessionId      = members.front();
        sync.partyGroupId   = groupId;
        sync.ownerActorId   = members.front();
        sync.memberActorIds = members;
        const auto result   = Runtime().Social().ProcessPartySync(sync);
        INFO(bahamut::map::ToString(result.error));
        REQUIRE(result.Succeeded());
    }

    // Talks to the speaker or walks into the trigger; a ready party sees the join ask.
    // A push presumes the trigger was streamed to the entrant's client.
    [[nodiscard]] bahamut::test::EventCallResult Enter(std::uint32_t sessionId = kLeader)
    {
        if (profile_.entryEventType == 2)
        {
            Player(sessionId).SeedStreamedActor(entryActor_);
        }
        return Player(sessionId).StartEvent(entryActor_, profile_.entryEventName, profile_.entryEventType);
    }

    // Answers the join ask and plays Urianger's lines; the warp rides the last step.
    [[nodiscard]] bahamut::test::EventCallResult Accept()
    {
        const auto answer = Player(kLeader).UpdateEvent(0, std::nullopt, { 0x00, 0x00, 0x00, 0x00, 0x01 });
        INFO(answer.errorName);
        REQUIRE(answer.succeeded);
        if (profile_.entryEvent == nullptr)
        {
            return answer;
        }
        REQUIRE(HasDelegatedEvent(answer.clientSends, profile_.entryEvent));
        return Player(kLeader).UpdateEvent();
    }

    // Walks a session back to the public zone at Urianger's post.
    [[nodiscard]] bool GotoPost(std::uint32_t sessionId)
    {
        return Player(sessionId).GotoZone(profile_.zoneId, profile_.post.x, profile_.post.y, profile_.post.z);
    }

    // The leader's client zones in and starts the kicked notice, which parks the trial waiter.
    void ArriveLeader()
    {
        Record(kLeader, Player(kLeader).DrainPendingSessionSends());
        const auto arrival = Player(kLeader).CompleteZoneIn();
        REQUIRE(arrival.succeeded);
        Record(kLeader, arrival);
        const std::uint32_t director = Player(kLeader).FindDirector(profile_.director);
        REQUIRE(director != 0);
        const auto notice = Player(kLeader).StartEvent(director, "noticeEvent", 5);
        INFO(notice.errorName);
        REQUIRE(notice.succeeded);
        REQUIRE(HasDelegatedEvent(notice.clientSends, "questBaseRewardSeting"));
        REQUIRE(Player(kLeader).UpdateEvent(director, 5).succeeded);
        REQUIRE(Player(kLeader).CoroutineWaitSignal() == profile_.winSignal);
    }

    // A helper's warp output waits in its pending sends until its own drain.
    void ArriveHelper(std::uint32_t sessionId)
    {
        Record(sessionId, Player(sessionId).DrainPendingSessionSends());
        const auto arrival = Player(sessionId).CompleteZoneIn();
        REQUIRE(arrival.succeeded);
        Record(sessionId, arrival);
    }

    // Keeps what a client received since its entry, so a case can ask what it was shown.
    void Record(std::uint32_t sessionId, const bahamut::test::EventCallResult& result)
    {
        auto& seen = received_[sessionId];
        seen.insert(seen.end(), result.clientSends.begin(), result.clientSends.end());
        seen.insert(seen.end(), result.zoneInClientSends.begin(), result.zoneInClientSends.end());
    }

    [[nodiscard]] std::string ReceivedSources(std::uint32_t sessionId)
    {
        std::map<std::uint32_t, int> counts;
        for (const auto& send : received_[sessionId])
        {
            ++counts[send.sourceId];
        }
        std::string out;
        for (const auto& [source, count] : counts)
        {
            out += std::to_string(source) + "x" + std::to_string(count) + " ";
        }
        return out;
    }

    [[nodiscard]] bool ReceivedFrom(std::uint32_t sessionId, std::uint32_t sourceActorId)
    {
        Record(sessionId, Player(sessionId).DrainPendingSessionSends());
        const auto& seen = received_[sessionId];
        return std::any_of(
            seen.begin(),
            seen.end(),
            [sourceActorId](const bahamut::test::ClientSendView& send)
            {
                return send.sourceId == sourceActorId;
            });
    }

    [[nodiscard]] bool ReceivedOpcodeFrom(std::uint32_t sessionId, std::uint32_t sourceActorId, std::uint16_t opcode)
    {
        Record(sessionId, Player(sessionId).DrainPendingSessionSends());
        const auto& seen = received_[sessionId];
        return std::any_of(
            seen.begin(),
            seen.end(),
            [sourceActorId, opcode](const bahamut::test::ClientSendView& send)
            {
                return send.sourceId == sourceActorId && send.opcode == opcode;
            });
    }

    [[nodiscard]] std::uint32_t FamiliarActorId()
    {
        const bahamut::map::MapContentAreaState& area     = LeaderArea();
        const auto                               familiar = std::find_if(
            area.spawnedActors.begin(),
            area.spawnedActors.end(),
            [](const auto& actor)
            {
                return actor.isBattleNpc;
            });
        REQUIRE(familiar != area.spawnedActors.end());
        return familiar->actorId;
    }

    void EnterParty(const std::vector<std::uint32_t>& helpers)
    {
        const bahamut::map::MapSession& leader = Session(kLeader);
        for (const std::uint32_t helper : helpers)
        {
            const bahamut::map::ContentEntrantCheck check = bahamut::map::EvaluateContentEntrant(
                Session(helper),
                leader.currentParty.has_value() ? leader.currentParty->groupId : 0,
                profile_.zoneId,
                leader.character->position,
                bahamut::map::kContentEntrantRadiusYalms);
            INFO("helper " << helper << " entry check " << bahamut::map::ToString(check));
            REQUIRE(check == bahamut::map::ContentEntrantCheck::Ready);
        }
        const auto talk = Enter();
        INFO(talk.errorName);
        INFO(DescribeSends(talk.clientSends));
        REQUIRE(talk.succeeded);
        REQUIRE(HasDelegatedEvent(talk.clientSends, "contentsJoinAskInBasaClass"));
        const auto entered = Accept();
        INFO(entered.errorName);
        REQUIRE(entered.succeeded);
        Record(kLeader, entered);
        REQUIRE(Player(kLeader).CurrentPrivateAreaName() == profile_.area);
        ArriveLeader();
        for (const std::uint32_t helper : helpers)
        {
            REQUIRE(Player(helper).CurrentPrivateAreaName() == profile_.area);
            ArriveHelper(helper);
        }
    }

    [[nodiscard]] const bahamut::map::MapContentAreaState& LeaderArea()
    {
        const bahamut::map::MapSession& leader = Session(kLeader);
        REQUIRE(leader.contentAreas.size() == 1);
        return leader.contentAreas.front();
    }

    // The owner's run is intact: still inside, unfinished and parked on the win.
    void RequireOwnerRunIntact()
    {
        const bahamut::map::MapSession&          leader = Session(kLeader);
        const bahamut::map::MapContentAreaState& area   = LeaderArea();
        CHECK_FALSE(area.isFinished);
        CHECK(leader.character->currentContentInstanceId == bahamut::map::ContentInstanceIdOf(area));
        CHECK(leader.character->currentPrivateArea == std::optional<std::string>(profile_.area));
        CHECK(leader.currentContentGroupId != 0);
        CHECK(Player(kLeader).CoroutineWaitSignal() == profile_.winSignal);
        CHECK(Player(kLeader).GetCharVar(profile_.progVar) == profile_.progress);
    }

    [[nodiscard]] bool OwnerGroupLists(std::uint32_t actorId)
    {
        const bahamut::map::MapSession& leader = Session(kLeader);
        return std::any_of(
            leader.contentGroups.begin(),
            leader.contentGroups.end(),
            [actorId](const bahamut::map::MapContentGroupState& group)
            {
                return std::find(group.memberActorIds.begin(), group.memberActorIds.end(), actorId) !=
                       group.memberActorIds.end();
            });
    }

    // A helper that left holds no link, mirror, group or instance stamp.
    void RequireDetached(std::uint32_t sessionId)
    {
        const bahamut::map::MapSession& helper = Session(sessionId);
        CHECK_FALSE(helper.contentParticipation.has_value());
        CHECK(helper.currentContentGroupId == 0);
        CHECK(std::none_of(
            helper.directors.begin(),
            helper.directors.end(),
            [](const bahamut::map::MapDirectorState& director)
            {
                return director.isParticipantMirror;
            }));
        CHECK_FALSE(OwnerGroupLists(sessionId));
        const auto& participants = LeaderArea().participants;
        CHECK(std::none_of(
            participants.begin(),
            participants.end(),
            [sessionId](const bahamut::map::MapContentParticipant& participant)
            {
                return participant.sessionId == sessionId;
            }));
    }

    void RequirePublicAtPost(std::uint32_t sessionId)
    {
        const bahamut::map::MapSession& session = Session(sessionId);
        CHECK(session.character->currentZoneId == profile_.zoneId);
        CHECK_FALSE(session.character->currentPrivateArea.has_value());
        CHECK(session.character->currentContentInstanceId == 0);
        CHECK(session.currentContentGroupId == 0);
        // Positions persist as floats.
        CHECK(std::abs(session.character->position.x - profile_.post.x) < 0.01);
        CHECK(std::abs(session.character->position.z - profile_.post.z) < 0.01);
    }

    // Nothing was allocated or stamped; the leader stands in the open forest.
    void RequireRefused(
        const bahamut::test::EventCallResult& talk,
        std::uint32_t                         nextContentAreaId,
        std::string_view                      refusalText)
    {
        INFO(DescribeSends(talk.clientSends));
        CHECK(DescribeSends(talk.clientSends).find(refusalText) != std::string::npos);
        RequireNothingEntered(talk, nextContentAreaId);
    }

    // The same, refused with a client log text and its count parameter.
    void RequireRefusedByGameMessage(
        const bahamut::test::EventCallResult& talk,
        std::uint32_t                         nextContentAreaId,
        std::uint16_t                         textId,
        std::uint32_t                         param)
    {
        INFO(DescribeSends(talk.clientSends));
        CHECK(HasGameMessage(talk.clientSends, textId, param));
        RequireNothingEntered(talk, nextContentAreaId);
    }

    void RequireNothingEntered(const bahamut::test::EventCallResult& talk, std::uint32_t nextContentAreaId)
    {
        const bahamut::map::MapSession& leader = Session(kLeader);
        CHECK_FALSE(HasDelegatedEvent(talk.clientSends, "contentsJoinAskInBasaClass"));
        CHECK(leader.contentAreas.empty());
        CHECK(leader.nextContentAreaId == nextContentAreaId);
        CHECK_FALSE(leader.character->currentPrivateArea.has_value());
        CHECK(leader.character->currentContentInstanceId == 0);
        CHECK(leader.currentEventOwner == 0);
        CHECK(Player(kLeader).GetCharVar(profile_.progVar) == profile_.progress);
        for (const auto& player : players_)
        {
            const bahamut::map::MapSession& session = Session(player->SessionId());
            CHECK_FALSE(session.contentParticipation.has_value());
            CHECK_FALSE(session.character->currentPrivateArea.has_value());
        }
    }

    // The leader lands the kill and plays the aftermath, which finishes the run.
    void WinAsLeader()
    {
        const bahamut::map::MapContentAreaState& area     = LeaderArea();
        const auto                               familiar = std::find_if(
            area.spawnedActors.begin(),
            area.spawnedActors.end(),
            [](const auto& actor)
            {
                return actor.isBattleNpc;
            });
        REQUIRE(familiar != area.spawnedActors.end());
        const std::uint32_t familiarId = familiar->actorId;
        Runtime().TickContentUpdate(Now());
        REQUIRE(Runtime().DamageMob(familiarId, kLeader, 100000).Succeeded());
        AwaitWin();
        const std::uint32_t director = Player(kLeader).FindDirector(profile_.director);
        REQUIRE(director != 0);
        REQUIRE(Player(kLeader).StartEvent(director, "noticeEvent", 5).succeeded);
        REQUIRE(Player(kLeader).UpdateEvent(director, 5).succeeded);
    }

    // Ticks the content until the win signal releases the leader's parked wait.
    void AwaitWin()
    {
        for (int tick = 0; tick < 8 && Player(kLeader).CoroutineWaitSignal() == profile_.winSignal; ++tick)
        {
            Runtime().TickContentUpdate(Now());
        }
        REQUIRE(Player(kLeader).CoroutineWaitSignal() != profile_.winSignal);
    }

    [[nodiscard]] std::uint64_t Now()
    {
        nowMillis_ += 1000;
        return nowMillis_;
    }

private:
    const TrialProfile&                                                 profile_;
    bahamut::test::TestApplication                                      app_;
    std::unique_ptr<bahamut::tests::harness::RecruitmentContentFixture> ipc_;
    std::vector<std::unique_ptr<bahamut::test::TestPlayer>>             players_;
    std::map<std::uint32_t, std::vector<bahamut::test::ClientSendView>> received_;
    std::uint32_t                                                       entryActor_ = 0;
    // The runtime's mob and content clocks read wall time.
    std::uint64_t nowMillis_ = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
};

[[nodiscard]] std::vector<Recruit> PartyOfThree()
{
    return { { kLeader }, { kSecond }, { kThird, false } };
}

// The leader and two helpers enter one instance; the familiar's updates reach every entrant.
void RequirePartyOfThreeAdmitted(TrialParty& party)
{
    party.SyncParty({ kLeader, kSecond, kThird });
    party.EnterParty({ kSecond, kThird });

    const bahamut::map::MapContentAreaState& area     = party.LeaderArea();
    const std::uint64_t                      instance = bahamut::map::ContentInstanceIdOf(area);
    const bahamut::map::MapSession&          leader   = party.Session(kLeader);
    REQUIRE(area.participants.size() == 2);
    CHECK(area.maxPartySize == 3);
    for (const std::uint32_t helperId : { kSecond, kThird })
    {
        const bahamut::map::MapSession& helper = party.Session(helperId);
        INFO("helper " << helperId);
        CHECK(helper.character->currentContentInstanceId == instance);
        CHECK(helper.character->currentPrivateArea == leader.character->currentPrivateArea);
        CHECK(helper.character->currentPrivateAreaType == leader.character->currentPrivateAreaType);
        CHECK(helper.currentContentGroupId == leader.currentContentGroupId);
        CHECK(helper.contentAreas.empty());
        REQUIRE(helper.contentParticipation.has_value());
        CHECK(helper.contentParticipation->ownerSessionId == kLeader);
        CHECK(helper.directors.size() == 1);
        CHECK(helper.directors.front().isParticipantMirror);
        CHECK(helper.directors.front().actorId == area.directorActorId);
        CHECK(party.OwnerGroupLists(helperId));
        // The leader and the other helper are peers the helper's client spawned.
        CHECK(std::find(helper.knownPlayerActorIds.begin(), helper.knownPlayerActorIds.end(), kLeader) !=
              helper.knownPlayerActorIds.end());
    }

    // Updates from the trial's one familiar reach every entrant's client, not a copy
    // per entrant: past the engage delay it turns on the leader under the area's scope.
    for (int tick = 0; tick < 5; ++tick)
    {
        const std::uint64_t now = party.Now();
        party.Runtime().TickContentUpdate(now);
        party.App().AdvanceMobTick(now);
    }
    const std::uint32_t familiarId = party.FamiliarActorId();
    for (const std::uint32_t sessionId : { kLeader, kSecond, kThird })
    {
        INFO("session " << sessionId);
        const bool received = party.ReceivedFrom(sessionId, familiarId);
        INFO(party.ReceivedSources(sessionId));
        CHECK(received);
    }
    party.RequireOwnerRunIntact();
}

// Each entrant's client gets its own AddActor for the catalog-spawned familiar and records it as streamed.
void RequireFamiliarSpawnedForPair(TrialParty& party)
{
    party.SyncParty({ kLeader, kSecond });
    party.EnterParty({ kSecond });

    const std::uint32_t familiarId = party.FamiliarActorId();
    party.Runtime().TickContentUpdate(party.Now());
    for (const std::uint32_t sessionId : { kLeader, kSecond })
    {
        INFO("session " << sessionId);
        const bool spawned = party.ReceivedOpcodeFrom(sessionId, familiarId, kAddActorOpcode);
        INFO(party.ReceivedSources(sessionId));
        CHECK(spawned);
        const bahamut::map::MapSession& session = party.Session(sessionId);
        CHECK(std::find(session.streamedActorIds.begin(), session.streamedActorIds.end(), familiarId) !=
              session.streamedActorIds.end());
    }
    party.RequireOwnerRunIntact();
}

void RequireSoloEntryUnchanged(TrialParty& party)
{
    party.EnterParty({});
    const bahamut::map::MapContentAreaState& area = party.LeaderArea();
    CHECK(area.participants.empty());
    CHECK(area.maxPartySize == 1);
    party.RequireOwnerRunIntact();
}

void RequirePartyOfFourRefused(TrialParty& party)
{
    party.SyncParty({ kLeader, kSecond, kThird, kFourth });
    const std::uint32_t nextContentAreaId = party.Session(kLeader).nextContentAreaId;
    const auto          talk              = party.Enter();
    INFO(talk.errorName);
    REQUIRE(talk.succeeded);
    party.RequireRefused(talk, nextContentAreaId, "too large");
}

// A helper lands the kill; only the leader's quest advances and every helper is returned.
void RequirePartyWinCreditsLeader(TrialParty& party)
{
    const TrialProfile& profile = party.Profile();
    party.SyncParty({ kLeader, kSecond, kThird });
    party.EnterParty({ kSecond, kThird });
    static_cast<void>(party.Player(kSecond).DrainPendingSessionSends());
    static_cast<void>(party.Player(kThird).DrainPendingSessionSends());

    const std::uint32_t familiarId = party.FamiliarActorId();
    const std::uint32_t helperExp  = party.Session(kSecond).character->classExperience.gla;

    // The trial sees its familiar alive first; then the helper lands the kill and
    // the trial raises the win once the roster stays empty past its settle delay.
    party.Runtime().TickContentUpdate(party.Now());
    const auto damage = party.Runtime().DamageMob(familiarId, kSecond, 100000);
    REQUIRE(damage.Succeeded());
    CHECK(party.Session(kSecond).character->classExperience.gla > helperExp);
    party.AwaitWin();

    const std::uint32_t director = party.Player(kLeader).FindDirector(profile.director);
    REQUIRE(director != 0);
    const auto aftermath = party.Player(kLeader).StartEvent(director, "noticeEvent", 5);
    INFO(aftermath.errorName);
    REQUIRE(aftermath.succeeded);
    REQUIRE(HasDelegatedEvent(aftermath.clientSends, profile.aftermathEvent));
    const auto finished = party.Player(kLeader).UpdateEvent(director, 5);
    INFO(finished.errorName);
    REQUIRE(finished.succeeded);

    CHECK(party.Player(kLeader).GetCharVar(profile.progVar) == 20);
    CHECK(party.Player(kLeader).QuestPhase(profile.questId) == 2);
    party.RequirePublicAtPost(kLeader);
    CHECK(party.Player(kSecond).GetCharVar(profile.progVar) == 10);
    CHECK(party.Player(kSecond).QuestPhase(profile.questId) == 1);
    for (const std::uint32_t helperId : { kSecond, kThird })
    {
        INFO("helper " << helperId);
        party.RequirePublicAtPost(helperId);
        CHECK_FALSE(party.Session(helperId).contentParticipation.has_value());
        // The owner's quest scenes never reach a helper's client.
        const auto drained = party.Player(helperId).DrainPendingSessionSends();
        CHECK_FALSE(HasDelegatedEvent(drained.clientSends, profile.aftermathEvent));
        CHECK(std::none_of(
            aftermath.clientSends.begin(),
            aftermath.clientSends.end(),
            [helperId](const bahamut::test::ClientSendView& send)
            {
                return send.targetId == helperId && send.opcode == kEventFunctionOpcode;
            }));
    }
}

} // namespace

TEST_CASE("Breaking the Seals admits a ready party of three into one instance", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party(PartyOfThree());
    RequirePartyOfThreeAdmitted(party);
}

TEST_CASE("A trial helper's /_init reads the leader's content group", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond } });
    party.SyncParty({ kLeader, kSecond });
    party.EnterParty({ kSecond });

    const std::uint64_t           groupId = party.Session(kSecond).currentContentGroupId;
    bahamut::protocol::ByteWriter payload(sizeof(std::uint64_t) + 7U);
    REQUIRE(payload.WriteUInt64(groupId));
    for (const char letter : std::string_view("/_init"))
    {
        REQUIRE(payload.WriteUInt8(static_cast<std::uint8_t>(letter)));
    }
    REQUIRE(payload.WriteUInt8(0));
    const auto request = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::GroupWorkUpdate), kSecond, payload.Bytes());
    REQUIRE(request.has_value());
    const auto bytes = bahamut::protocol::SerializeSubPacket(*request);
    REQUIRE(bytes.has_value());

    const bahamut::map::MapRuntimeResult reply = party.Runtime().ProcessClientPacketStream(*bytes);
    REQUIRE(reply.Succeeded());
    REQUIRE(reply.clientSends.size() == 1U);
    const bahamut::protocol::SubPacket& init = reply.clientSends.front();
    CHECK(init.GameOpcode() == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SynchGroupWorkValues));
    std::uint64_t echoed = 0;
    for (std::size_t index = 0; index < sizeof(echoed); ++index)
    {
        echoed |= static_cast<std::uint64_t>(init.payload.at(index)) << (index * 8U);
    }
    CHECK(echoed == groupId);
    const std::uint32_t directorProperty = bahamut::hash::MurmurHash2("contentGroupWork._globalTemp.director");
    std::uint32_t       written          = 0;
    for (std::size_t index = 0; index < sizeof(written); ++index)
    {
        written |= static_cast<std::uint32_t>(init.payload.at(0x0A + index)) << (index * 8U);
    }
    CHECK(written == directorProperty);
}

// The trial has no curated spawn data, so the familiar spawns from its catalog row.
TEST_CASE("Breaking the Seals spawns the familiar for the leader and a helper", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond } });
    RequireFamiliarSpawnedForPair(party);
}

namespace
{

// The client's own movement report, so nothing but the live session changes.
void WalkTo(TrialParty& party, std::uint32_t sessionId, float x, float z)
{
    const bahamut::map::CharacterPosition start = party.Session(sessionId).character->position;
    bahamut::protocol::ByteWriter         payload(0x1A);
    REQUIRE((payload.WriteUInt64(1) && payload.WriteFloat32(x) && payload.WriteFloat32(static_cast<float>(start.y)) &&
             payload.WriteFloat32(z) && payload.WriteFloat32(static_cast<float>(start.rotation)) && payload.WriteUInt16(2)));
    const auto request = bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::PositionUpdate), sessionId, payload.Bytes());
    REQUIRE(request.has_value());
    const auto bytes = bahamut::protocol::SerializeSubPacket(*request);
    REQUIRE(bytes.has_value());
    REQUIRE(party.Runtime().ProcessClientPacketStream(*bytes).Succeeded());
    REQUIRE(party.Session(sessionId).character->position.x == x);
}

} // namespace

// Movement and damage do not rebuild the player snapshot, so a helper's handle
// must read the live session.
TEST_CASE("A content script reads a helper's live position and HP", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond } });
    auto*      host = bahamut::map::MapEngineTestAccess::LuaHost(party.App().EngineForTest());
    REQUIRE(host != nullptr);
    sol::state_view lua(host->RawState());
    REQUIRE(lua.safe_script(R"(
        local realNew = Instance.new
        Instance.new = function(self, fields)
            probedContent = realNew(self, fields)
            return probedContent
        end
    )",
                            sol::script_pass_on_error)
                .valid());

    party.SyncParty({ kLeader, kSecond });
    party.EnterParty({ kSecond });
    REQUIRE(lua.safe_script(R"(
        local update = probedContent.onUpdate
        probedContent.onUpdate = function(starter, area)
            for member in area:getPlayers() do
                if member.actorId == 0x200 then
                    helperX, helperHp = member.positionX, member:getHP()
                    helperPosX = member:getPos()[0]
                end
            end

            return update(starter, area)
        end
    )",
                            sol::script_pass_on_error)
                .valid());

    const float moved = static_cast<float>(party.Session(kSecond).character->position.x) + 4.0F;
    WalkTo(party, kSecond, moved, static_cast<float>(party.Session(kSecond).character->position.z));
    party.Session(kSecond).character->parameters.hp = 7;

    party.Runtime().TickContentUpdate(party.Now());

    CHECK(lua.get_or("helperX", 0.0) == static_cast<double>(moved));
    CHECK(lua.get_or("helperPosX", 0.0) == static_cast<double>(moved));
    CHECK(lua.get_or("helperHp", 0.0) == 7.0);
}

// A knocked-out helper stays in the area when the run ends, so the finish must
// remove the familiar from its client and from its tracking set.
TEST_CASE("A Breaking the Seals knocked-out helper loses the familiar at the finish", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond }, { kThird } });
    party.SyncParty({ kLeader, kSecond });
    party.EnterParty({ kSecond });

    const std::uint32_t familiarId = party.FamiliarActorId();
    party.Runtime().TickContentUpdate(party.Now());
    REQUIRE(party.ReceivedOpcodeFrom(kSecond, familiarId, kAddActorOpcode));
    const auto streamed = [&party, familiarId]()
    {
        const bahamut::map::MapSession& helper = party.Session(kSecond);
        return std::find(helper.streamedActorIds.begin(), helper.streamedActorIds.end(), familiarId) !=
               helper.streamedActorIds.end();
    };
    REQUIRE(streamed());
    // A public actor can share the familiar's numeric id; a client outside the
    // instance that tracks that id keeps it.
    party.Session(kThird).streamedActorIds.push_back(familiarId);

    REQUIRE(party.Player(kSecond).KnockOut().succeeded);
    REQUIRE(party.Player(kLeader).KnockOut().succeeded);
    for (int tick = 0; tick < 8 && !party.LeaderArea().isFinished; ++tick)
    {
        party.Runtime().TickContentUpdate(party.Now());
    }
    REQUIRE(party.LeaderArea().isFinished);

    // Detached where it fell, with no warp to clear its client.
    CHECK_FALSE(party.Session(kSecond).contentParticipation.has_value());
    CHECK(party.Session(kSecond).character->currentPrivateArea == std::optional<std::string>(kSeals.area));
    const bool removed = party.ReceivedOpcodeFrom(kSecond, familiarId, kRemoveActorOpcode);
    INFO(party.ReceivedSources(kSecond));
    CHECK(removed);
    CHECK_FALSE(streamed());

    CHECK_FALSE(party.Session(kThird).character->currentPrivateArea.has_value());
    CHECK_FALSE(party.ReceivedOpcodeFrom(kThird, familiarId, kRemoveActorOpcode));
    const bahamut::map::MapSession& outsider = party.Session(kThird);
    CHECK(std::find(outsider.streamedActorIds.begin(), outsider.streamedActorIds.end(), familiarId) !=
          outsider.streamedActorIds.end());
}

TEST_CASE("Breaking the Seals solo entry is unchanged by party admission", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader } });
    RequireSoloEntryUnchanged(party);
}

TEST_CASE("Breaking the Seals refuses a party of four before the join ask", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond }, { kThird }, { kFourth } });
    RequirePartyOfFourRefused(party);
}

TEST_CASE("Breaking the Seals refuses the party when one member is not ready", "[map][content][lua][database][party][map-runtime-content-party]")
{
    std::vector<Recruit> recruits = PartyOfThree();
    std::string          reason;
    SECTION("another zone")
    {
        recruits[2].zoneId = kSeals.otherZoneId;
        reason             = "zone";
    }
    SECTION("out of range")
    {
        recruits[2].offset = 200.0;
        reason             = "range";
    }
    SECTION("Disciple of the Hand")
    {
        recruits[2].mainSkill = static_cast<std::uint8_t>(bahamut::ClassId::Crp);
        reason                = "class";
    }
    SECTION("open event")
    {
        reason = "event";
    }
    SECTION("knocked out")
    {
        reason = "dead";
    }
    SECTION("mounted")
    {
        reason = "mounted";
    }
    SECTION("inside content")
    {
        reason = "content";
    }
    INFO(reason);

    TrialParty party(recruits);
    party.SyncParty({ kLeader, kSecond, kThird });
    if (reason == "event")
    {
        party.Player(kThird).SeedCurrentEvent(kThird, "talkDefault", 1);
    }
    else if (reason == "dead")
    {
        REQUIRE(party.Player(kThird).KnockOut().succeeded);
    }
    else if (reason == "mounted")
    {
        party.Session(kThird).character->chocobo.mountState = bahamut::map::kCharacterMountStateChocobo;
    }
    else if (reason == "content")
    {
        party.Player(kThird).SetContentGroupId(0x77);
    }

    const std::uint32_t nextContentAreaId = party.Session(kLeader).nextContentAreaId;
    const auto          talk              = party.Enter();
    INFO(talk.errorName);
    REQUIRE(talk.succeeded);
    party.RequireRefused(talk, nextContentAreaId, "not ready");
}

TEST_CASE("Breaking the Seals refuses a party that changed during the join ask", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party(PartyOfThree());
    party.SyncParty({ kLeader, kSecond, kThird });
    const std::uint32_t nextContentAreaId = party.Session(kLeader).nextContentAreaId;
    const auto          talk              = party.Enter();
    REQUIRE(talk.succeeded);
    REQUIRE(HasDelegatedEvent(talk.clientSends, "contentsJoinAskInBasaClass"));

    std::string change;
    SECTION("a member left")
    {
        change = "left";
        party.SyncParty({ kLeader, kSecond });
    }
    SECTION("a member became busy")
    {
        change = "busy";
        party.Player(kThird).SeedCurrentEvent(kThird, "talkDefault", 1);
    }
    INFO(change);

    static_cast<void>(party.Player(kLeader).UpdateEvent(0, std::nullopt, { 0x00, 0x00, 0x00, 0x00, 0x01 }));
    static_cast<void>(party.Player(kLeader).UpdateEvent());
    const bahamut::map::MapSession& leader = party.Session(kLeader);
    CHECK(leader.contentAreas.empty());
    CHECK(leader.nextContentAreaId == nextContentAreaId);
    CHECK_FALSE(leader.character->currentPrivateArea.has_value());
    CHECK(leader.currentEventOwner == 0);
    for (const std::uint32_t helperId : { kSecond, kThird })
    {
        CHECK_FALSE(party.Session(helperId).contentParticipation.has_value());
        CHECK_FALSE(party.Session(helperId).character->currentPrivateArea.has_value());
    }
}

TEST_CASE("Breaking the Seals refuses a solo entry whose speaker came to lead a party during the join ask", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty          party({ { kLeader }, { kSecond }, { kThird }, { kFourth } });
    const std::uint32_t nextContentAreaId = party.Session(kLeader).nextContentAreaId;
    const auto          talk              = party.Enter();
    REQUIRE(talk.succeeded);
    REQUIRE(HasDelegatedEvent(talk.clientSends, "contentsJoinAskInBasaClass"));

    // The members were never asked, so neither a ready pair nor a party over the cap enters.
    std::vector<std::uint32_t> formed;
    SECTION("a party of four")
    {
        formed = { kLeader, kSecond, kThird, kFourth };
    }
    SECTION("a ready party of two")
    {
        formed = { kLeader, kSecond };
    }
    INFO("party of " << formed.size());
    party.SyncParty(formed);

    static_cast<void>(party.Player(kLeader).UpdateEvent(0, std::nullopt, { 0x00, 0x00, 0x00, 0x00, 0x01 }));
    static_cast<void>(party.Player(kLeader).UpdateEvent());
    const bahamut::map::MapSession& leader = party.Session(kLeader);
    CHECK(leader.contentAreas.empty());
    CHECK(leader.nextContentAreaId == nextContentAreaId);
    CHECK_FALSE(leader.character->currentPrivateArea.has_value());
    CHECK(leader.currentEventOwner == 0);
    for (const std::uint32_t memberId : formed)
    {
        CHECK_FALSE(party.Session(memberId).contentParticipation.has_value());
    }
}

TEST_CASE("A Breaking the Seals helper leaving keeps the leader's run", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party(PartyOfThree());
    party.SyncParty({ kLeader, kSecond, kThird });
    party.EnterParty({ kSecond, kThird });
    REQUIRE(party.LeaderArea().participants.size() == 2);

    SECTION("the helper's session ends")
    {
        bahamut::ipc::SessionEnd end;
        end.sessionId                   = kThird;
        end.worldRegistrationGeneration = party.Session(kThird).worldRegistrationGeneration;
        REQUIRE(party.Runtime().ProcessSessionEnd(end).Succeeded());
        CHECK(party.Runtime().Sessions().GetSession(kThird) == nullptr);
        CHECK_FALSE(party.OwnerGroupLists(kThird));
        CHECK(party.LeaderArea().participants.size() == 1);
    }
    SECTION("the helper zones out")
    {
        REQUIRE(party.GotoPost(kThird));
        party.RequireDetached(kThird);
        CHECK_FALSE(party.Session(kThird).character->currentPrivateArea.has_value());
    }
    SECTION("the helper is knocked out")
    {
        REQUIRE(party.Player(kThird).KnockOut().succeeded);
        party.Runtime().TickContentUpdate(party.Now());
        party.Runtime().TickContentUpdate(party.Now());
        // A knocked-out helper stays inside and in the roster; only the owner's knockout fails the trial.
        CHECK(party.LeaderArea().participants.size() == 2);
        CHECK(party.Session(kThird).character->currentPrivateArea == std::optional<std::string>(kSeals.area));
    }
    SECTION("the party changes mid-fight")
    {
        party.SyncParty({ kLeader, kSecond });
        party.SyncParty({ kThird }, kTrialPartyGroupId + 1);
        CHECK(party.LeaderArea().participants.size() == 2);
        CHECK(party.Session(kThird).contentParticipation.has_value());
    }

    party.RequireOwnerRunIntact();
    CHECK(party.Session(kSecond).contentParticipation.has_value());
    CHECK(party.Session(kSecond).character->currentPrivateArea == std::optional<std::string>(kSeals.area));
}

TEST_CASE("A Breaking the Seals leader disconnect returns the helpers", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party(PartyOfThree());
    party.SyncParty({ kLeader, kSecond, kThird });
    party.EnterParty({ kSecond, kThird });

    bahamut::ipc::SessionEnd end;
    end.sessionId                   = kLeader;
    end.worldRegistrationGeneration = party.Session(kLeader).worldRegistrationGeneration;
    REQUIRE(party.Runtime().ProcessSessionEnd(end).Succeeded());
    REQUIRE(party.Runtime().Sessions().GetSession(kLeader) == nullptr);
    for (const std::uint32_t helperId : { kSecond, kThird })
    {
        INFO("helper " << helperId);
        CHECK_FALSE(party.Session(helperId).contentParticipation.has_value());
        party.RequirePublicAtPost(helperId);
        CHECK(party.Session(helperId).directors.empty());
    }
}

namespace
{

// Values only: the captured run's session is replaced or erased while the case reads them.
struct TrialRunSnapshot
{
    std::uint64_t              sessionRegistration = 0;
    std::uint64_t              worldRegistration   = 0;
    std::uint32_t              contentAreaId       = 0;
    std::uint32_t              instanceSlot        = 0;
    std::uint64_t              instanceId          = 0;
    std::vector<std::uint32_t> mobIds;
};

[[nodiscard]] TrialRunSnapshot CaptureTrialRun(TrialParty& party)
{
    const bahamut::map::MapSession&          leader = party.Session(kLeader);
    const bahamut::map::MapContentAreaState& area   = party.LeaderArea();
    REQUIRE_FALSE(area.isFinished);
    REQUIRE(area.warpComplete);
    REQUIRE(party.Player(kLeader).FindDirector(party.Profile().director) != 0);

    TrialRunSnapshot snapshot;
    snapshot.sessionRegistration = leader.registrationGeneration;
    snapshot.worldRegistration   = leader.worldRegistrationGeneration;
    snapshot.contentAreaId       = area.contentAreaId;
    snapshot.instanceSlot        = area.instanceSlot;
    snapshot.instanceId          = bahamut::map::ContentInstanceIdOf(area);
    REQUIRE(snapshot.sessionRegistration != 0);
    REQUIRE(snapshot.instanceId != 0);
    for (const bahamut::map::MapContentActorState& actor : area.spawnedActors)
    {
        if (!actor.isBattleNpc)
        {
            continue;
        }
        const bahamut::map::MobState* mob = party.Runtime().Mobs().Get(actor.actorId);
        REQUIRE(mob != nullptr);
        REQUIRE(mob->owningSessionId == kLeader);
        REQUIRE(mob->owningContentAreaId == area.contentAreaId);
        snapshot.mobIds.push_back(actor.actorId);
    }
    REQUIRE_FALSE(snapshot.mobIds.empty());
    return snapshot;
}

[[nodiscard]] std::optional<std::int32_t> FindCharacterVar(
    const bahamut::map::CharacterCore& character,
    std::string_view                   name)
{
    for (const bahamut::map::CharacterVar& var : character.vars)
    {
        if (var.name == name)
        {
            return var.value;
        }
    }
    return std::nullopt;
}

} // namespace

TEST_CASE("Normal content owner closure releases its instance slot", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty          party({ { kLeader } });
    const TrialProfile& profile = party.Profile();

    // Entry does not persist the starting progress, so a fresh login would lose
    // eligibility without this saved value.
    REQUIRE(bahamut::map::SetCharacterVar(kLeader, profile.progVar, profile.progress, 0).Succeeded());
    {
        const auto seeded = bahamut::map::LoadCharacterCore(kLeader);
        REQUIRE(seeded.Succeeded());
        REQUIRE(FindCharacterVar(*seeded.character, profile.progVar) == std::optional<std::int32_t>(profile.progress));
    }

    party.EnterParty({});
    const TrialRunSnapshot first = CaptureTrialRun(party);
    REQUIRE(first.instanceSlot == 0);
    REQUIRE(party.Session(kLeader).character->contentReturn.has_value());

    SECTION("accepted session end")
    {
        bahamut::ipc::SessionEnd end;
        end.sessionId                   = kLeader;
        end.worldRegistrationGeneration = first.worldRegistration;
        REQUIRE(party.Runtime().ProcessSessionEnd(end).Succeeded());
        REQUIRE(party.Runtime().Sessions().GetSession(kLeader) == nullptr);
        REQUIRE(party.Player(kLeader).Login().succeeded);
    }
    SECTION("direct session replacement")
    {
        REQUIRE(party.Player(kLeader).Login().succeeded);
    }
    REQUIRE(party.Player(kLeader).CompleteZoneIn().succeeded);

    {
        const bahamut::map::MapSession& relogged = party.Session(kLeader);
        CHECK(relogged.registrationGeneration != first.sessionRegistration);
        CHECK(relogged.contentAreas.empty());
        CHECK(relogged.contentGroups.empty());
        CHECK_FALSE(relogged.contentParticipation.has_value());
        CHECK(relogged.character->currentPrivateAreaType == 0);
        CHECK(relogged.character->currentContentInstanceId == 0);
        CHECK_FALSE(relogged.character->contentReturn.has_value());
    }
    CHECK(party.Player(kLeader).FindDirector(profile.director) == 0);
    CHECK(party.Player(kLeader).CoroutineWaitSignal() != profile.winSignal);
    CHECK(party.Player(kLeader).GetCharVar(profile.progVar) == profile.progress);
    party.RequirePublicAtPost(kLeader);

    REQUIRE(party.Runtime().Movement().FlushDirtyPositions().Succeeded());
    {
        const auto saved = bahamut::map::LoadCharacterCore(kLeader);
        REQUIRE(saved.Succeeded());
        CHECK(saved.character->currentZoneId == profile.zoneId);
        CHECK_FALSE(saved.character->currentPrivateArea.has_value());
        CHECK_FALSE(saved.character->contentReturn.has_value());
        CHECK(std::abs(saved.character->position.x - profile.post.x) < 0.01);
        CHECK(std::abs(saved.character->position.z - profile.post.z) < 0.01);
        CHECK(FindCharacterVar(*saved.character, profile.progVar) == std::optional<std::int32_t>(profile.progress));
    }

    // Before the second create: an overwrite by the same actor ids would hide a leaked row.
    for (const std::uint32_t mobId : first.mobIds)
    {
        INFO("old roster actor " << mobId);
        const bahamut::map::MobState* mob = party.Runtime().Mobs().Get(mobId);
        CHECK((mob == nullptr || mob->owningSessionId != kLeader || mob->owningContentAreaId != first.contentAreaId));
    }

    party.EnterParty({});
    const TrialRunSnapshot second = CaptureTrialRun(party);
    CHECK(second.sessionRegistration != first.sessionRegistration);
    CHECK(second.instanceSlot == first.instanceSlot);
    party.RequireOwnerRunIntact();
}

TEST_CASE("A Breaking the Seals party win credits only the leader and returns the helpers", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party(PartyOfThree());
    RequirePartyWinCreditsLeader(party);
}

TEST_CASE("A Breaking the Seals win or failure keeps every helper's parked wait", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party(PartyOfThree());
    party.SyncParty({ kLeader, kSecond, kThird });
    party.EnterParty({ kSecond, kThird });
    REQUIRE(party.GotoPost(kSecond));
    party.RequireDetached(kSecond);

    // Only the owner's run parks are stale when its area ends. The helper outside parks a real
    // coroutine on its own join ask; the area holds no NPC to talk to, so the helper inside gets
    // a seeded park.
    const auto ask = party.Enter(kSecond);
    INFO(ask.errorName);
    REQUIRE(ask.succeeded);
    REQUIRE(HasDelegatedEvent(ask.clientSends, "contentsJoinAskInBasaClass"));
    REQUIRE(party.Session(kSecond).eventCoroutineWait.has_value());
    const std::uint64_t outsidePark = party.Session(kSecond).eventCoroutineWait->coroutineId;
    REQUIRE(outsidePark != 0);

    constexpr std::uint64_t             kInsideParkId    = 0xD102;
    constexpr std::uint32_t             kParkedTalkOwner = 0x4A0001F4;
    bahamut::map::MapEventCoroutineWait inside;
    inside.coroutineId                       = kInsideParkId;
    inside.actorId                           = kThird;
    inside.eventOwner                        = kParkedTalkOwner;
    inside.eventType                         = 1;
    inside.eventName                         = "talkDefault";
    inside.waitKind                          = bahamut::map::MapCoroutineWaitKind::Event;
    party.Session(kThird).eventCoroutineWait = std::move(inside);

    SECTION("the leader wins")
    {
        party.WinAsLeader();
        CHECK(party.Player(kLeader).GetCharVar(kSeals.progVar) == 20);
    }
    SECTION("the leader is knocked out")
    {
        REQUIRE(party.Player(kLeader).KnockOut().succeeded);
        for (int tick = 0; tick < 8 && party.Session(kThird).contentParticipation.has_value(); ++tick)
        {
            party.Runtime().TickContentUpdate(party.Now());
        }
        CHECK(party.Player(kLeader).GetCharVar(kSeals.progVar) == 10);
    }

    party.RequirePublicAtPost(kThird);
    CHECK_FALSE(party.Session(kThird).contentParticipation.has_value());
    const auto& kept = party.Session(kThird).eventCoroutineWait;
    CHECK((kept.has_value() && kept->coroutineId == kInsideParkId));
    const auto& outside = party.Session(kSecond).eventCoroutineWait;
    REQUIRE((outside.has_value() && outside->coroutineId == outsidePark));

    // The outside helper's own join ask resumes where it parked and plays on.
    const auto answer = party.Player(kSecond).UpdateEvent(0, std::nullopt, { 0x00, 0x00, 0x00, 0x00, 0x01 });
    INFO(answer.errorName);
    REQUIRE(answer.succeeded);
    CHECK(HasDelegatedEvent(answer.clientSends, kSeals.entryEvent));
}

TEST_CASE("A Breaking the Seals helper whose return fails is returned on a later tick", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond } });
    party.SyncParty({ kLeader, kSecond });
    party.EnterParty({ kSecond });
    static_cast<void>(party.Player(kSecond).DrainPendingSessionSends());

    // The leader's knockout ends the run with no warp of its own, so the
    // helper's return is the only zone change the finish makes.
    const auto endByLeaderKnockout = [&party]()
    {
        REQUIRE(party.Player(kLeader).KnockOut().succeeded);
        for (int tick = 0; tick < 8 && !party.LeaderArea().isFinished; ++tick)
        {
            party.Runtime().TickContentUpdate(party.Now());
        }
        REQUIRE(party.LeaderArea().isFinished);
    };
    const auto receivedZoneIn = [&party]()
    {
        const auto drained = party.Player(kSecond).DrainPendingSessionSends();
        return std::any_of(
            drained.clientSends.begin(),
            drained.clientSends.end(),
            [](const bahamut::test::ClientSendView& send)
            {
                return send.opcode == kSetMapOpcode;
            });
    };

    SECTION("a pending medicine save refuses the zone change")
    {
        party.Session(kSecond).cleanseMedicinePending = true;
        endByLeaderKnockout();
        CHECK(party.Session(kSecond).contentParticipation.has_value());
        CHECK(party.Session(kSecond).character->currentPrivateArea == std::optional<std::string>(kSeals.area));
        party.Runtime().TickContentUpdate(party.Now());
        CHECK(party.Session(kSecond).contentParticipation.has_value());
        party.Session(kSecond).cleanseMedicinePending = false;
    }
    SECTION("the zone-in load fails after the zone change detached the helper")
    {
        bahamut::test::PlayerSpec interfaceSpec;
        interfaceSpec.sessionId = kInterfaceCharacter;
        interfaceSpec.name      = "Seals Interface";
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(bahamut::test::MakeTestCharacter(interfaceSpec));
        dbInterface.db.onFailureOnce(std::string(bahamut::map::kGetLatestAchievementsSql), 0);
        party.Runtime().EnableAchievementLookup();
        endByLeaderKnockout();
        CHECK_FALSE(party.Session(kSecond).contentParticipation.has_value());
        CHECK_FALSE(receivedZoneIn());
    }

    party.Runtime().TickContentUpdate(party.Now());
    CHECK_FALSE(party.Session(kSecond).contentParticipation.has_value());
    party.RequirePublicAtPost(kSecond);
    CHECK(receivedZoneIn());
    CHECK(party.Player(kSecond).CompleteZoneIn().succeeded);
}

// Career Opportunities shares the trial shape under its own quest, zone and scenes.
TEST_CASE("Career Opportunities admits a ready party of three into one instance", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party(PartyOfThree(), kCareer);
    RequirePartyOfThreeAdmitted(party);
}

TEST_CASE("Career Opportunities spawns the familiar for the leader and a helper", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond } }, kCareer);
    RequireFamiliarSpawnedForPair(party);
}

TEST_CASE("Career Opportunities refuses a party of four before the join ask", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond }, { kThird }, { kFourth } }, kCareer);
    RequirePartyOfFourRefused(party);
}

TEST_CASE("Career Opportunities refuses the party when one member is not ready", "[map][content][lua][database][party][map-runtime-content-party]")
{
    std::vector<Recruit> recruits = PartyOfThree();
    std::string          reason;
    SECTION("another zone")
    {
        recruits[2].zoneId = kCareer.otherZoneId;
        reason             = "zone";
    }
    SECTION("knocked out")
    {
        reason = "dead";
    }
    INFO(reason);

    TrialParty party(recruits, kCareer);
    party.SyncParty({ kLeader, kSecond, kThird });
    if (reason == "dead")
    {
        REQUIRE(party.Player(kThird).KnockOut().succeeded);
    }

    const std::uint32_t nextContentAreaId = party.Session(kLeader).nextContentAreaId;
    const auto          talk              = party.Enter();
    INFO(talk.errorName);
    REQUIRE(talk.succeeded);
    party.RequireRefused(talk, nextContentAreaId, "not ready");
}

TEST_CASE("Career Opportunities solo entry is unchanged by party admission", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader } }, kCareer);
    RequireSoloEntryUnchanged(party);
}

TEST_CASE("A Career Opportunities party win credits only the leader and returns the helpers", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party(PartyOfThree(), kCareer);
    RequirePartyWinCreditsLeader(party);
}

// The Price of Integrity shares the trial shape under its own quest, zone and scenes.
TEST_CASE("The Price of Integrity admits a ready party of three into one instance", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party(PartyOfThree(), kIntegrity);
    RequirePartyOfThreeAdmitted(party);
}

TEST_CASE("The Price of Integrity spawns the familiar for the leader and a helper", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond } }, kIntegrity);
    RequireFamiliarSpawnedForPair(party);
}

TEST_CASE("The Price of Integrity refuses a party of four with the member limit text", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond }, { kThird }, { kFourth } }, kIntegrity);
    party.SyncParty({ kLeader, kSecond, kThird, kFourth });
    const std::uint32_t nextContentAreaId = party.Session(kLeader).nextContentAreaId;
    const auto          talk              = party.Enter();
    INFO(talk.errorName);
    REQUIRE(talk.succeeded);
    party.RequireRefusedByGameMessage(talk, nextContentAreaId, kContentMemberLimitText, 3);
}

TEST_CASE("The Price of Integrity refuses the party when one member is not ready", "[map][content][lua][database][party][map-runtime-content-party]")
{
    std::vector<Recruit> recruits = PartyOfThree();
    std::string          reason;
    SECTION("another zone")
    {
        recruits[2].zoneId = kIntegrity.otherZoneId;
        reason             = "zone";
    }
    SECTION("knocked out")
    {
        reason = "dead";
    }
    INFO(reason);

    TrialParty party(recruits, kIntegrity);
    party.SyncParty({ kLeader, kSecond, kThird });
    if (reason == "dead")
    {
        REQUIRE(party.Player(kThird).KnockOut().succeeded);
    }

    const std::uint32_t nextContentAreaId = party.Session(kLeader).nextContentAreaId;
    const auto          talk              = party.Enter();
    INFO(talk.errorName);
    REQUIRE(talk.succeeded);
    party.RequireRefused(talk, nextContentAreaId, "not ready");
}

TEST_CASE("The Price of Integrity solo entry is unchanged by party admission", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader } }, kIntegrity);
    RequireSoloEntryUnchanged(party);
}

// The leader walks in from inside the trigger's circle, off the post.
TEST_CASE("The Price of Integrity party win credits only the leader and returns the helpers", "[map][content][lua][database][party][map-runtime-content-party]")
{
    std::vector<Recruit> recruits = PartyOfThree();
    recruits[0].offset            = 3.0;
    TrialParty party(recruits, kIntegrity);
    RequirePartyWinCreditsLeader(party);
}

// The aftermath log reads unbound, then objectives complete, then the journal line,
// and the win's own warp carries the leader from the arena back to the post.
TEST_CASE("The Price of Integrity win logs unbind then objectives complete then the journal", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader, true, static_cast<std::uint8_t>(bahamut::ClassId::Gla), 0, 3.0 } }, kIntegrity);
    party.EnterParty({});
    party.Session(kLeader).character->position.x += 10.0;

    const std::uint32_t familiarId = party.FamiliarActorId();
    party.Runtime().TickContentUpdate(party.Now());
    REQUIRE(party.Runtime().DamageMob(familiarId, kLeader, 100000).Succeeded());
    party.AwaitWin();
    const std::uint32_t director = party.Player(kLeader).FindDirector(kIntegrity.director);
    REQUIRE(director != 0);
    const auto aftermath = party.Player(kLeader).StartEvent(director, "noticeEvent", 5);
    INFO(aftermath.errorName);
    REQUIRE(aftermath.succeeded);
    REQUIRE(HasDelegatedEvent(aftermath.clientSends, kIntegrity.aftermathEvent));
    auto finished = party.Player(kLeader).UpdateEvent(director, 5);
    INFO(finished.errorName);
    REQUIRE(finished.succeeded);
    const auto drained = party.Player(kLeader).DrainPendingSessionSends();
    finished.clientSends.insert(finished.clientSends.end(), drained.clientSends.begin(), drained.clientSends.end());

    const std::vector<std::uint16_t> textIds = GameMessageTextIds(finished.clientSends);
    std::string                      logged;
    for (const std::uint16_t textId : textIds)
    {
        logged += std::to_string(textId) + ' ';
    }
    INFO("logged " << logged);
    const auto unbound = std::find(textIds.begin(), textIds.end(), kUnboundFromDutyText);
    REQUIRE(unbound != textIds.end());
    const auto complete = std::find(unbound, textIds.end(), kObjectivesCompleteText);
    REQUIRE(complete != textIds.end());
    CHECK(std::find(complete, textIds.end(), kJournalUpdatedText) != textIds.end());
    CHECK(std::find(textIds.begin(), unbound, kObjectivesCompleteText) == unbound);
    CHECK(std::find(textIds.begin(), complete, kJournalUpdatedText) == complete);

    CHECK(party.Player(kLeader).GetCharVar(kIntegrity.progVar) == 20);
    CHECK(party.Player(kLeader).QuestPhase(kIntegrity.questId) == 2);
    party.RequirePublicAtPost(kLeader);
}

namespace
{

constexpr std::uint64_t kBonusPartyGroupId = 0xB0A50000ULL;
constexpr std::uint32_t kBonusFirst        = 0x500;
constexpr std::uint32_t kComradery         = 223193;
constexpr std::uint32_t kStrengthInNumbers = 223194;
constexpr std::uint32_t kGainText          = 30330;
constexpr std::uint32_t kLossText          = 30331;
constexpr std::uint32_t kGainType          = 0x20000000U;
constexpr std::uint32_t kLossType          = 0x28000000U;
// A roster id whose session another map process hosts.
constexpr std::uint32_t kRemoteMember = 0x5FF;

using StatusRow  = std::pair<std::uint32_t, std::uint32_t>;
using StatusRows = std::vector<StatusRow>;

// Local level 20 sessions that log in and zone in, ready for a World roster.
class BonusParty
{
public:
    explicit BonusParty(
        const std::size_t                                       count,
        const std::vector<bahamut::map::CharacterStatusEffect>& firstStatuses  = {},
        const std::size_t                                       loginCount     = SIZE_MAX,
        const bool                                              completeZoneIn = true)
    : completeZoneIn_{ completeZoneIn }
    , app_{ bahamut::test::ProductionMapStaticData() }
    {
        for (std::size_t index = 0; index < count; ++index)
        {
            bahamut::test::PlayerSpec spec;
            spec.sessionId                        = Id(index);
            spec.name                             = "Bonus " + std::to_string(index);
            spec.mainSkillLevel                   = 20;
            bahamut::map::CharacterCore character = bahamut::test::MakeTestCharacter(spec);
            if (index == 0)
            {
                character.statusEffects = firstStatuses;
            }
            app_.RegisterCharacter(std::move(character));
        }
        bahamut::map::StatusEffectCatalog catalog;
        catalog.Add(kComradery, { false, static_cast<std::uint16_t>(kLossText) });
        catalog.Add(kStrengthInNumbers, { false, static_cast<std::uint16_t>(kLossText) });
        app_.Runtime().SetStatusEffectCatalog(std::move(catalog));
        for (std::size_t index = 0; index < std::min(count, loginCount); ++index)
        {
            LoginNext();
        }
    }

    void LoginNext()
    {
        const std::size_t index = players_.size();
        players_.push_back(std::make_unique<bahamut::test::TestPlayer>(app_, Id(index)));
        REQUIRE(players_.back()->Login().succeeded);
        if (completeZoneIn_)
        {
            REQUIRE(players_.back()->CompleteZoneIn().succeeded);
        }
        static_cast<void>(players_.back()->DrainPendingSessionSends());
    }

    // Replaces each of the first count rosters with a local content roster.
    void EnterContent(const std::size_t count)
    {
        for (std::size_t index = 0; index < count; ++index)
        {
            bahamut::map::MapPartyState content;
            content.groupId                = 0x777;
            content.ownerActorId           = Id(0);
            content.isLocalContentBoundary = true;
            content.memberActorIds         = { Id(index) };
            Session(index).currentParty    = content;
        }
    }

    [[nodiscard]] static std::uint32_t Id(const std::size_t index)
    {
        return kBonusFirst + static_cast<std::uint32_t>(index);
    }

    [[nodiscard]] bahamut::map::MapSession& Session(const std::size_t index)
    {
        bahamut::map::MapSession* session = app_.Runtime().Sessions().GetSession(Id(index));
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        return *session;
    }

    // Roster of the first count sessions, plus ids another map process hosts.
    void Sync(const std::size_t count, const std::vector<std::uint32_t>& remote = {})
    {
        bahamut::ipc::PartySync sync;
        sync.partyGroupId = kBonusPartyGroupId;
        sync.ownerActorId = Id(0);
        sync.sessionId    = Id(0);
        for (std::size_t index = 0; index < count; ++index)
        {
            sync.memberActorIds.push_back(Id(index));
        }
        sync.memberActorIds.insert(sync.memberActorIds.end(), remote.begin(), remote.end());
        const auto result = app_.Runtime().Social().ProcessPartySync(sync);
        INFO(bahamut::map::ToString(result.error));
        REQUIRE(result.Succeeded());
    }

    // The entry point every class-level change calls.
    void SetLevel(const std::size_t index, const std::uint16_t level)
    {
        bahamut::map::CharacterCore& character = *Session(index).character;
        // Stat recalculation rereads the stored class level.
        REQUIRE(character.classLevels.SetLevelForClassId(character.parameters.mainSkill, level));
        character.parameters.mainSkillLevel = level;
        app_.Runtime().ReconcilePartyBonus(Session(index), true);
    }

    [[nodiscard]] bool Holds(const std::size_t index, const std::uint32_t statusId)
    {
        const auto& rows = Session(index).character->statusEffects;
        return std::any_of(
            rows.begin(),
            rows.end(),
            [statusId](const auto& row)
            {
                return row.statusId == statusId;
            });
    }

    // Own command-result rows received since the last call, as (text id, status id).
    [[nodiscard]] StatusRows Rows(const std::size_t index)
    {
        const auto downstream = players_[index]->DrainPendingSessionSends();
        StatusRows rows;
        for (const auto& send : downstream.clientSends)
        {
            if (send.opcode != static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::CommandResultX01) ||
                send.payload.size() < 0x34)
            {
                continue;
            }
            const auto&         bytes  = send.payload;
            const std::uint32_t text   = bytes[0x2E] | (bytes[0x2F] << 8);
            const std::uint32_t status = bytes[0x30] | (bytes[0x31] << 8) | (bytes[0x32] << 16) |
                                         (static_cast<std::uint32_t>(bytes[0x33]) << 24);
            rows.emplace_back(text, status);
        }
        return rows;
    }

    [[nodiscard]] bahamut::map::MapRuntime& Runtime()
    {
        return app_.Runtime();
    }

private:
    bool                                                    completeZoneIn_;
    bahamut::test::TestApplication                          app_;
    std::vector<std::unique_ptr<bahamut::test::TestPlayer>> players_;
};

} // namespace

TEST_CASE("Party members gain Comradery then Strength in Numbers as the party grows", "[map][status][database][party][map-runtime-content-party]")
{
    BonusParty party(8);

    party.Sync(4);
    for (std::size_t index = 0; index < 4; ++index)
    {
        INFO("member " << index);
        CHECK(party.Holds(index, kComradery));
        CHECK_FALSE(party.Holds(index, kStrengthInNumbers));
        const StatusRows rows = party.Rows(index);
        CHECK(std::count(rows.begin(), rows.end(), StatusRow{ kGainText, kGainType | kComradery }) == 1);
    }
    CHECK_FALSE(party.Holds(4, kComradery));

    party.Sync(8);
    for (std::size_t index = 0; index < 8; ++index)
    {
        INFO("member " << index);
        CHECK_FALSE(party.Holds(index, kComradery));
        CHECK(party.Holds(index, kStrengthInNumbers));
        const StatusRows rows = party.Rows(index);
        const auto       loss = std::find(rows.begin(), rows.end(), StatusRow{ kLossText, kLossType | kComradery });
        const auto       gain = std::find(rows.begin(), rows.end(), StatusRow{ kGainText, kGainType | kStrengthInNumbers });
        REQUIRE(gain != rows.end());
        CHECK(std::count(rows.begin(), rows.end(), StatusRow{ kGainText, kGainType | kStrengthInNumbers }) == 1);
        if (index < 4)
        {
            REQUIRE(loss != rows.end());
            CHECK(loss < gain);
        }
    }

    party.SetLevel(7, 40);
    for (std::size_t index = 0; index < 7; ++index)
    {
        INFO("member " << index);
        CHECK(party.Holds(index, kComradery));
        CHECK_FALSE(party.Holds(index, kStrengthInNumbers));
    }
    CHECK_FALSE(party.Holds(7, kComradery));
    CHECK_FALSE(party.Holds(7, kStrengthInNumbers));

    party.SetLevel(7, 20);
    for (std::size_t index = 0; index < 8; ++index)
    {
        INFO("member " << index);
        CHECK(party.Holds(index, kStrengthInNumbers));
    }
}

TEST_CASE("Party bonus counts only members this map process hosts", "[map][status][database][party][map-runtime-content-party]")
{
    BonusParty party(3);
    party.Sync(3, { kRemoteMember });
    for (std::size_t index = 0; index < 3; ++index)
    {
        CHECK_FALSE(party.Holds(index, kComradery));
    }
}

TEST_CASE("Party bonus ends when a member leaves or a session ends", "[map][status][database][party][map-runtime-content-party]")
{
    BonusParty party(5);
    party.Sync(4);
    for (std::size_t index = 0; index < 4; ++index)
    {
        REQUIRE(party.Holds(index, kComradery));
    }
    party.Sync(3);
    for (std::size_t index = 0; index < 4; ++index)
    {
        INFO("member " << index);
        CHECK_FALSE(party.Holds(index, kComradery));
    }

    party.Sync(5);
    for (std::size_t index = 0; index < 5; ++index)
    {
        REQUIRE(party.Holds(index, kComradery));
    }
    bahamut::ipc::SessionEnd end;
    end.sessionId                   = BonusParty::Id(4);
    end.worldRegistrationGeneration = party.Session(4).worldRegistrationGeneration;
    const auto ended                = party.Runtime().ProcessSessionEnd(end);
    INFO(bahamut::map::ToString(ended.error));
    REQUIRE(ended.Succeeded());
    for (std::size_t index = 0; index < 4; ++index)
    {
        CHECK(party.Holds(index, kComradery));
    }
    end.sessionId                   = BonusParty::Id(3);
    end.worldRegistrationGeneration = party.Session(3).worldRegistrationGeneration;
    REQUIRE(party.Runtime().ProcessSessionEnd(end).Succeeded());
    for (std::size_t index = 0; index < 3; ++index)
    {
        INFO("member " << index);
        CHECK_FALSE(party.Holds(index, kComradery));
    }
}

TEST_CASE("Login removes a stale persisted party bonus from a solo player", "[map][status][database][party][map-runtime-content-party]")
{
    bahamut::map::CharacterStatusEffect stale;
    stale.statusId = kComradery;
    stale.duration = UINT32_MAX;
    stale.tier     = 1;
    BonusParty party(1, { stale });
    CHECK_FALSE(party.Holds(0, kComradery));
}

TEST_CASE("A member admitted from another map process joins the bonus", "[map][status][database][party][map-runtime-content-party]")
{
    BonusParty party(4, {}, 3);
    party.Sync(4);
    for (std::size_t index = 0; index < 3; ++index)
    {
        REQUIRE_FALSE(party.Holds(index, kComradery));
    }
    party.LoginNext();
    // World replays the party to the admitting map once the session begins.
    party.Sync(4);
    for (std::size_t index = 0; index < 4; ++index)
    {
        INFO("member " << index);
        CHECK(party.Holds(index, kComradery));
    }
}

TEST_CASE("A whole party arriving on a fresh map process gets the bonus", "[map][status][database][party][map-runtime-content-party]")
{
    BonusParty party(4, {}, 0);
    for (std::size_t index = 0; index < 4; ++index)
    {
        party.LoginNext();
        party.Sync(4);
        for (std::size_t member = 0; member <= index; ++member)
        {
            INFO("arrival " << index << " member " << member);
            CHECK(party.Holds(member, kComradery) == (index == 3));
        }
    }
}

TEST_CASE("A reserved status slot defers the party bonus until it frees", "[map][status][database][party][map-runtime-content-party]")
{
    BonusParty party(4);
    auto&      session = party.Session(0);
    for (std::uint32_t index = 0; index < 19; ++index)
    {
        REQUIRE(party.Runtime().AddActorStatusEffect(session.sessionId, session.ActorId(), 223100 + index, 1, 0, UINT32_MAX, 0).Succeeded());
    }
    session.tonicMedicineRaisePending = true;
    party.Sync(4);
    CHECK_FALSE(party.Holds(0, kComradery));
    CHECK(party.Holds(1, kComradery));
    session.tonicMedicineRaisePending = false;
    party.Runtime().TickStatusEffects(1);
    CHECK(party.Holds(0, kComradery));
}

TEST_CASE("A knocked-out member keeps the party bonus through an in-place Raise", "[map][status][database][party][map-runtime-content-party]")
{
    BonusParty party(4);
    party.Runtime().SetStatusEffectCatalog(bahamut::map::LoadStatusEffectCatalog().catalog);
    party.Sync(4);
    REQUIRE(party.Holds(0, kComradery));
    const auto boostedHpMax = party.Session(0).character->parameters.hpMax;
    const auto boostedMpMax = party.Session(0).character->parameters.mpMax;

    REQUIRE(party.Runtime().DamagePlayer(BonusParty::Id(0), 0x300U, 65535U, 1000U).Succeeded());
    REQUIRE(party.Session(0).IsKO());
    CHECK(party.Holds(0, kComradery));

    REQUIRE(party.Runtime().OfferRaise(BonusParty::Id(0), party.Session(1).ActorId(), true));
    REQUIRE(party.Session(0).pendingRaiseOffer.has_value());
    const auto raised = party.Runtime().ResolveConfirmationOffer(
        BonusParty::Id(0), false, party.Session(0).pendingRaiseOffer->variation, 1U);
    REQUIRE(raised.error == bahamut::map::MapRuntimeError::None);
    REQUIRE_FALSE(party.Session(0).IsKO());
    CHECK(party.Holds(0, kComradery));
    CHECK(party.Session(0).character->parameters.hpMax == boostedHpMax);
    CHECK(party.Session(0).character->parameters.mpMax == boostedMpMax);
}

TEST_CASE("World leave and disband end the bonus while members are in content", "[map][status][database][party][map-runtime-content-party]")
{
    BonusParty party(4);
    party.Sync(4);
    party.EnterContent(4);
    party.Sync(3);
    for (std::size_t index = 0; index < 4; ++index)
    {
        INFO("leave member " << index);
        CHECK_FALSE(party.Holds(index, kComradery));
    }
    party.Sync(4);
    for (std::size_t index = 0; index < 4; ++index)
    {
        INFO("rejoin member " << index);
        CHECK(party.Holds(index, kComradery));
    }
    party.Sync(1);
    for (std::size_t index = 0; index < 4; ++index)
    {
        INFO("disband member " << index);
        CHECK_FALSE(party.Holds(index, kComradery));
    }
}

TEST_CASE("Party bonuses are not stored at logout and a stored one is dropped at login", "[map][status][database][party][map-runtime-content-party]")
{
    {
        BonusParty party(4);
        party.Sync(4);
        REQUIRE(party.Holds(0, kComradery));
        bahamut::ipc::SessionEnd end;
        end.sessionId                   = BonusParty::Id(0);
        end.worldRegistrationGeneration = party.Session(0).worldRegistrationGeneration;
        const std::uint32_t characterId = party.Session(0).character->id;
        REQUIRE(party.Runtime().ProcessSessionEnd(end).Succeeded());
        auto rows = bahamut::db::PreparedStmt(
            "SELECT status_id FROM chara_status_effects WHERE character_id=? AND status_id IN (?,?)",
            characterId,
            kComradery,
            kStrengthInNumbers);
        REQUIRE(rows);
        CHECK(rows->RowsCount() == 0);
    }
    bahamut::map::CharacterStatusEffect stale;
    stale.statusId = kStrengthInNumbers;
    stale.duration = UINT32_MAX;
    stale.tier     = 1;
    BonusParty party(1, { stale }, SIZE_MAX, false);
    CHECK_FALSE(party.Holds(0, kStrengthInNumbers));
    CHECK_FALSE(party.Session(0).statusEffects.Has(bahamut::map::ToEffectId(kStrengthInNumbers - 200000)));
}

TEST_CASE("A party bonus waits for a free status slot", "[map][status][database][party][map-runtime-content-party]")
{
    BonusParty party(4);
    for (std::uint32_t index = 0; index < 20; ++index)
    {
        auto& session = party.Session(0);
        REQUIRE(party.Runtime().AddActorStatusEffect(session.sessionId, session.ActorId(), 223100 + index, 1, 0, UINT32_MAX, 0).Succeeded());
    }
    party.Sync(4);
    CHECK_FALSE(party.Holds(0, kComradery));
    CHECK(party.Holds(1, kComradery));
    auto& session = party.Session(0);
    REQUIRE(party.Runtime().RemoveActorStatusEffect(session.sessionId, session.ActorId(), 223100).Succeeded());
    CHECK_FALSE(party.Holds(0, kComradery));
    party.Runtime().TickStatusEffects(1);
    CHECK(party.Holds(0, kComradery));
}

// Lesser Ifrit: Louisoix in Gridania (206) hands the party to the Bowl of
// Embers (240). The party stands in the source zone through admission and
// warp, while the area, Director and group live in the destination.
namespace
{

constexpr std::uint32_t kGridania     = 206;
constexpr std::uint32_t kBowlOfEmbers = 240;
constexpr std::uint32_t kObserver     = 0x600;
constexpr std::uint16_t kLesserLevel  = 25;

// Louisoix's progress-5 raid request, the shared quest's raid step.
const TrialProfile kLesser{
    "Lesser",
    111616,
    kGridania,
    kSouthShroud,
    "",
    "InstanceRaid/InstanceRaidLesserIfrit",
    "",
    "Quest[111616]Prog",
    "Louisoix",
    "talkDefault",
    1,
    "askEnterInstanceRaid",
    "",
    { 16.620, 22.240, -1560.960, -2.530 },
    5,
    5,
};

// The speaker holds the quest at level 25; helpers need neither.
[[nodiscard]] std::vector<Recruit> LesserRecruits(const std::vector<std::uint32_t>& helperIds)
{
    std::vector<Recruit> recruits{ { kLeader, true, static_cast<std::uint8_t>(bahamut::ClassId::Gla), 0, 0.0, kLesserLevel } };
    for (const std::uint32_t helperId : helperIds)
    {
        recruits.push_back({ helperId, false });
    }
    return recruits;
}

// The ask is the client function askEnterInstanceRaid(contentId): the 0x0130 call
// names it at 0x29 and carries its arguments from 0x49. Content 4 is the Bowl of Embers.
void RequireRaidAsk(const std::vector<bahamut::test::ClientSendView>& sends, double contentId = 4.0)
{
    constexpr std::string_view name = "askEnterInstanceRaid";
    const auto                 call = std::find_if(
        sends.begin(),
        sends.end(),
        [name](const bahamut::test::ClientSendView& send)
        {
            return send.opcode == kEventFunctionOpcode && send.payload.size() >= 0x49 &&
                   std::equal(name.begin(), name.end(), send.payload.begin() + 0x29) &&
                   send.payload[0x29 + name.size()] == 0;
        });
    INFO(DescribeSends(sends));
    REQUIRE(call != sends.end());
    const auto decoded = bahamut::map::DecodeLuaParams(std::span<const std::uint8_t>(call->payload).subspan(0x49));
    REQUIRE(decoded.Succeeded());
    CHECK(std::any_of(
        decoded.arguments.begin(),
        decoded.arguments.end(),
        [contentId](const bahamut::map::MapLuaRuntimeActionArgument& argument)
        {
            return argument.type == bahamut::map::MapLuaRuntimeActionArgumentType::Number && argument.numberValue == contentId;
        }));
}

[[nodiscard]] bahamut::test::EventCallResult AskLouisoix(TrialParty& party)
{
    const auto ask = party.Enter();
    INFO(ask.errorName);
    INFO(DescribeSends(ask.clientSends));
    REQUIRE(ask.succeeded);
    RequireRaidAsk(ask.clientSends);
    return ask;
}

// The yes answer resumes Louisoix, whose create rides this batch.
[[nodiscard]] bahamut::test::EventCallResult AnswerRaid(TrialParty& party)
{
    return party.Player(kLeader).UpdateEvent(0, std::nullopt, { 0x00, 0x00, 0x00, 0x00, 0x01 });
}

// What an entry that did not happen must leave as it was.
struct LesserBaseline
{
    std::uint32_t nextContentAreaId = 0;
    std::size_t   directors         = 0;
    std::size_t   contentGroups     = 0;
    std::size_t   aliases           = 0;
};

[[nodiscard]] LesserBaseline TakeBaseline(TrialParty& party)
{
    const bahamut::map::MapSession& leader = party.Session(kLeader);
    return { leader.nextContentAreaId, leader.directors.size(), leader.contentGroups.size(), leader.directorActorIdAliases.size() };
}

void RequireLesserRefused(TrialParty& party, const std::vector<std::uint32_t>& everyone, const LesserBaseline& before)
{
    const bahamut::map::MapSession& leader = party.Session(kLeader);
    CHECK(leader.contentAreas.empty());
    CHECK(leader.nextContentAreaId == before.nextContentAreaId);
    CHECK(leader.directors.size() == before.directors);
    CHECK(leader.contentGroups.size() == before.contentGroups);
    CHECK(leader.directorActorIdAliases.size() == before.aliases);
    CHECK(leader.currentContentGroupId == 0);
    CHECK(leader.currentEventOwner == 0);
    for (const std::uint32_t sessionId : everyone)
    {
        const bahamut::map::MapSession& session = party.Session(sessionId);
        INFO("session " << sessionId);
        CHECK_FALSE(session.contentParticipation.has_value());
        CHECK_FALSE(session.character->currentPrivateArea.has_value());
        CHECK(session.character->currentContentInstanceId == 0);
        CHECK(session.currentContentGroupId == 0);
    }
}

} // namespace

TEST_CASE("Lesser Ifrit entry moves a Gridania party of four into one Bowl of Embers instance", "[map][content][lua][database][party][map-runtime-content-party]")
{
    const std::vector<std::uint32_t> helperIds{ kSecond, kThird, kFourth };
    std::vector<Recruit>             recruits = LesserRecruits(helperIds);
    recruits.push_back({ kObserver, false });
    TrialParty party(recruits, kLesser);
    party.SyncParty({ kLeader, kSecond, kThird, kFourth });

    const std::uint32_t announced = party.Session(kLeader).nextContentAreaId;
    static_cast<void>(AskLouisoix(party));
    const auto answer = AnswerRaid(party);
    INFO(answer.errorName);
    INFO(DescribeSends(answer.clientSends));
    REQUIRE(answer.succeeded);
    party.Record(kLeader, answer);

    const bahamut::map::MapSession& leader = party.Session(kLeader);
    REQUIRE(leader.contentAreas.size() == 1);
    const bahamut::map::MapContentAreaState& area = leader.contentAreas.front();
    CHECK(leader.nextContentAreaId == announced + 1);
    CHECK(area.parentZoneId == kBowlOfEmbers);
    CHECK(area.maxPartySize == 4);
    REQUIRE(area.participants.size() == 3);
    const std::uint64_t instance = bahamut::map::ContentInstanceIdOf(area);
    CHECK(leader.character->currentZoneId == kBowlOfEmbers);
    CHECK(leader.character->currentContentInstanceId == instance);
    CHECK(leader.contentGroups.size() == 1);
    CHECK(std::count_if(
              leader.directors.begin(),
              leader.directors.end(),
              [](const bahamut::map::MapDirectorState& director)
              {
                  return director.scriptPath == kLesser.director;
              }) == 1);

    // Each helper joined the owner's one area from where it stood, and kept that point.
    for (const std::uint32_t helperId : helperIds)
    {
        INFO("helper " << helperId);
        const bahamut::map::MapSession& helper = party.Session(helperId);
        CHECK(helper.character->currentZoneId == kBowlOfEmbers);
        CHECK(helper.character->currentPrivateArea == leader.character->currentPrivateArea);
        CHECK(helper.character->currentContentInstanceId == instance);
        CHECK(helper.currentContentGroupId == leader.currentContentGroupId);
        CHECK(helper.loginDirectorActorId == area.directorActorId);
        CHECK(helper.contentAreas.empty());
        REQUIRE(helper.contentParticipation.has_value());
        CHECK(helper.contentParticipation->ownerSessionId == kLeader);
        CHECK(helper.contentParticipation->contentAreaId == area.contentAreaId);
        REQUIRE(helper.directors.size() == 1);
        CHECK(helper.directors.front().isParticipantMirror);
        CHECK(helper.directors.front().actorId == area.directorActorId);
        CHECK(party.OwnerGroupLists(helperId));

        const auto row = std::find_if(
            area.participants.begin(),
            area.participants.end(),
            [helperId](const bahamut::map::MapContentParticipant& participant)
            {
                return participant.sessionId == helperId;
            });
        REQUIRE(row != area.participants.end());
        CHECK(row->returnZoneId == kGridania);
        CHECK(std::abs(row->returnPosition.x - kLesser.post.x) < 0.01);
        CHECK(std::abs(row->returnPosition.z - kLesser.post.z) < 0.01);
        CHECK(row->registrationGeneration == helper.registrationGeneration);
        CHECK(row->worldRegistrationGeneration == helper.worldRegistrationGeneration);
        REQUIRE(helper.character->contentReturn.has_value());
        CHECK(helper.character->contentReturn->zoneId == kGridania);
    }

    // Every entrant's client gets the destination Director, and the bystander nothing private.
    for (const std::uint32_t sessionId : { kLeader, kSecond, kThird, kFourth })
    {
        INFO("session " << sessionId);
        party.ArriveHelper(sessionId);
        const bool shown = party.ReceivedFrom(sessionId, area.directorActorId);
        INFO(party.ReceivedSources(sessionId));
        CHECK(shown);
    }
    CHECK_FALSE(party.ReceivedFrom(kObserver, area.directorActorId));
    for (const auto& actor : area.spawnedActors)
    {
        CHECK_FALSE(party.ReceivedFrom(kObserver, actor.actorId));
    }
    const bahamut::map::MapSession& observer = party.Session(kObserver);
    CHECK(observer.character->currentZoneId == kGridania);
    CHECK_FALSE(observer.contentParticipation.has_value());
    CHECK(observer.directors.empty());
}

// A solo speaker and a member who does not lead take the plain create, with no admission.
TEST_CASE("Lesser Ifrit entry lets a solo speaker and a non-leading member enter alone", "[map][content][lua][database][party][map-runtime-content-party]")
{
    std::vector<std::uint32_t> helperIds;
    SECTION("solo")
    {
    }
    SECTION("a party member who does not lead")
    {
        helperIds = { kSecond };
    }
    INFO("helpers " << helperIds.size());
    TrialParty party(LesserRecruits(helperIds), kLesser);
    if (!helperIds.empty())
    {
        bahamut::ipc::PartySync sync;
        sync.partyGroupId   = kTrialPartyGroupId;
        sync.ownerActorId   = kSecond;
        sync.memberActorIds = { kSecond, kLeader };
        for (const std::uint32_t sessionId : { kSecond, kLeader })
        {
            sync.sessionId    = sessionId;
            const auto synced = party.Runtime().Social().ProcessPartySync(sync);
            INFO(bahamut::map::ToString(synced.error));
            REQUIRE(synced.Succeeded());
        }
    }

    static_cast<void>(AskLouisoix(party));
    const auto answer = AnswerRaid(party);
    INFO(answer.errorName);
    REQUIRE(answer.succeeded);

    const bahamut::map::MapSession& leader = party.Session(kLeader);
    REQUIRE(leader.contentAreas.size() == 1);
    CHECK(leader.contentAreas.front().parentZoneId == kBowlOfEmbers);
    CHECK(leader.contentAreas.front().participants.empty());
    CHECK(leader.character->currentZoneId == kBowlOfEmbers);
    for (const std::uint32_t helperId : helperIds)
    {
        CHECK(party.Session(helperId).character->currentZoneId == kGridania);
        CHECK_FALSE(party.Session(helperId).contentParticipation.has_value());
    }
}

// The prompt parks the speaker, so admission rereads each fact the move to 240 depends on.
TEST_CASE("Lesser Ifrit entry refuses a party that changed during the prompt", "[map][content][lua][database][party][map-runtime-content-party]")
{
    const std::vector<std::uint32_t> everyone{ kLeader, kSecond, kThird };
    TrialParty                       party(LesserRecruits({ kSecond, kThird }), kLesser);
    party.SyncParty(everyone);
    static_cast<void>(AskLouisoix(party));
    const LesserBaseline before = TakeBaseline(party);

    std::string change;
    SECTION("the owner mounted")
    {
        change                                               = "owner mounted";
        party.Session(kLeader).character->chocobo.mountState = bahamut::map::kCharacterMountStateChocobo;
    }
    SECTION("a helper walked out of range")
    {
        change = "helper range";
        party.Session(kThird).character->position.x += 200.0;
    }
    SECTION("a helper stands in the destination zone")
    {
        change                                         = "helper in 240";
        party.Session(kThird).zoneId                   = kBowlOfEmbers;
        party.Session(kThird).character->currentZoneId = kBowlOfEmbers;
    }
    SECTION("a helper registered again")
    {
        change = "helper re-registered";
        bahamut::ipc::SessionEnd end;
        end.sessionId                   = kThird;
        end.worldRegistrationGeneration = party.Session(kThird).worldRegistrationGeneration;
        REQUIRE(party.Runtime().ProcessSessionEnd(end).Succeeded());
        REQUIRE(party.Player(kThird).Login().succeeded);
        REQUIRE(party.Player(kThird).CompleteZoneIn().succeeded);
    }
    SECTION("World disbanded the party")
    {
        change = "disband";
        party.SyncParty({ kLeader });
    }
    INFO(change);

    static_cast<void>(AnswerRaid(party));
    RequireLesserRefused(party, everyone, before);
    CHECK(party.Session(kSecond).character->currentZoneId == kGridania);
    CHECK(party.Session(kThird).character->currentZoneId == (change == "helper in 240" ? kBowlOfEmbers : kGridania));
}

namespace
{

constexpr std::uint32_t kCoerthasCentralHighlands = 143;
constexpr std::uint32_t kHowlingEye               = 239;
constexpr std::uint16_t kGarudaLeaderLevel        = 45;
constexpr std::uint16_t kGarudaMinimumLevel       = 40;

// In for Garuda Wakening (Twin Adder) at its raid step: the Ixali guide asks
// for content 12, whose entrants need level 40.
const TrialProfile kGaruda{
    "Garuda",
    111630,
    kCoerthasCentralHighlands,
    kCentralShroud,
    "",
    "InstanceRaid/InstanceRaidLesserGaruda",
    "",
    "Quest[111630]Prog",
    "Ixali_Beastman_Aetheryte",
    "talkDefault",
    1,
    "",
    "",
    { 1010.000, 299.740, -70.000, 2.400 },
    10,
    10,
};

// The Lancer weapon (Dated Harpoon) a Garuda helper carries, and its catalog durability.
constexpr std::uint32_t kLancerWeaponId         = 4080001;
constexpr std::uint32_t kLancerWeaponDurability = 131760;

// The helper's own Equip command event: wields the Lancer weapon in the main
// hand, which switches the helper to Lancer once the event completes.
void EquipLancerWeapon(TrialParty& party, std::uint32_t sessionId)
{
    namespace support = bahamut::protocol::game::support;
    std::vector<std::uint8_t> tail;
    support::AppendLuaItemRef(tail, sessionId, 0, 0, bahamut::map::kCharacterItemPackageNormal);
    for (int index = 0; index < 7; ++index)
    {
        support::AppendLuaNil(tail);
    }
    support::AppendLuaInt32(tail, 1);
    support::AppendLuaNil(tail);
    support::AppendLuaEnd(tail);

    const auto equipped = party.Player(sessionId).StartEvent(sessionId, "commandContent", 0, bahamut::map::kStaticActorIdBase | 12009U, tail);
    INFO(equipped.errorName);
    REQUIRE(equipped.succeeded);
    const bahamut::map::CharacterCore& character = *party.Session(sessionId).character;
    REQUIRE(character.parameters.mainSkill == bahamut::ClassId::Lnc);
}

// A leader and a Gladiator helper at the Garuda minimum; spareLevel gives the
// helper a Lancer class of that level, 0 leaves the helper as is.
[[nodiscard]] std::vector<Recruit> GarudaRecruits(std::uint16_t spareLevel)
{
    Recruit helper{ kSecond, false, static_cast<std::uint8_t>(bahamut::ClassId::Gla), 0, 0.0, kGarudaMinimumLevel };
    if (spareLevel != 0)
    {
        helper.spareClassId     = static_cast<std::uint8_t>(bahamut::ClassId::Lnc);
        helper.spareClassLevel  = spareLevel;
        helper.spareWeaponId    = kLancerWeaponId;
        helper.spareWeaponDurab = kLancerWeaponDurability;
    }
    return { { kLeader, true, static_cast<std::uint8_t>(bahamut::ClassId::Gla), 0, 0.0, kGarudaLeaderLevel }, helper };
}

} // namespace

// The prompt parks the speaker, so a helper's own equipment event can finish in
// between and leave a class below the raid's minimum level.
TEST_CASE("Garuda raid entry refuses a helper whose class changed to a lower level during the prompt", "[map][content][lua][database][party][map-runtime-content-party]")
{
    const std::vector<std::uint32_t> everyone{ kLeader, kSecond };
    std::uint16_t                    spareLevel = kGarudaMinimumLevel - 10;
    bool                             entered    = false;
    SECTION("the helper equips a lower-level combat class")
    {
    }
    SECTION("the helper equips a combat class that still qualifies")
    {
        spareLevel = kGarudaMinimumLevel;
        entered    = true;
    }
    SECTION("the helper keeps the qualifying class")
    {
        spareLevel = 0;
        entered    = true;
    }

    TrialParty party(GarudaRecruits(spareLevel), kGaruda);
    party.SyncParty(everyone);

    const auto ask = party.Enter();
    INFO(ask.errorName);
    REQUIRE(ask.succeeded);
    RequireRaidAsk(ask.clientSends, 12.0);
    const LesserBaseline before = TakeBaseline(party);

    if (spareLevel != 0)
    {
        EquipLancerWeapon(party, kSecond);
        CHECK(party.Session(kSecond).character->parameters.mainSkillLevel == spareLevel);
    }

    const auto answer = AnswerRaid(party);
    INFO(answer.errorName);
    INFO(DescribeSends(answer.clientSends));
    REQUIRE(answer.succeeded);

    const bahamut::map::MapSession& leader = party.Session(kLeader);
    if (entered)
    {
        REQUIRE(leader.contentAreas.size() == 1);
        CHECK(leader.contentAreas.front().parentZoneId == kHowlingEye);
        CHECK(leader.contentAreas.front().participants.size() == 1);
        CHECK(party.Session(kSecond).contentParticipation.has_value());
        return;
    }

    RequireLesserRefused(party, everyone, before);
    CHECK(party.Session(kSecond).character->currentZoneId == kCoerthasCentralHighlands);
    CHECK(leader.character->currentZoneId == kCoerthasCentralHighlands);
}

// The GM command documents that it skips the level and class checks.
TEST_CASE("The GM raid command enters with a helper below the raid's level", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party(GarudaRecruits(kGarudaMinimumLevel - 10), kGaruda);
    party.SyncParty({ kLeader, kSecond });
    EquipLancerWeapon(party, kSecond);

    const auto command = party.Player(kLeader).SendChat("!raid garuda_hard");
    INFO(command.errorName);
    REQUIRE(command.succeeded);

    const bahamut::map::MapSession& leader = party.Session(kLeader);
    REQUIRE(leader.contentAreas.size() == 1);
    CHECK(leader.contentAreas.front().parentZoneId == kHowlingEye);
    CHECK(leader.contentAreas.front().participants.size() == 1);
    CHECK(party.Session(kSecond).contentParticipation.has_value());
}

TEST_CASE("Recruitment barriers defer a real whole-party content entry", "[map][ipc][recruitment][content][party][lua][database][map-runtime-content-party]")
{
    using namespace bahamut;
    using namespace bahamut::map;
    const bool       changed = GENERATE(false, true);
    const auto       holder  = GENERATE(kLeader, kThird);
    test::PlayerSpec spare;
    spare.sessionId = kInterfaceCharacter;
    tests::harness::ScopedCharacterInterfaceDatabase dbInterface(test::MakeTestCharacter(spare));
    TrialParty                                       party(PartyOfThree(), kSeals, true);
    auto&                                            ipc = party.Ipc();
    party.SyncParty({ kLeader, kSecond, kThird });
    REQUIRE(party.Enter().succeeded);
    const auto answer = party.Player(kLeader).UpdateEvent(0, std::nullopt, { 0x00, 0, 0, 0, 1, 0x0f });
    REQUIRE(answer.succeeded);
    REQUIRE(HasDelegatedEvent(answer.clientSends, kSeals.entryEvent));
    const auto nextArea = party.Session(kLeader).nextContentAreaId;
    const auto progress = party.Player(kLeader).GetCharVar(kSeals.progVar);
    const auto phase    = party.Player(kLeader).QuestPhase(kSeals.questId);
    REQUIRE_FALSE(IsRecruitmentContentRestricted(party.Runtime().Sessions(), holder));
    static_cast<void>(ipc.TakeMap());
    const auto command = ipc.Acquire(holder, holder == kLeader ? kThird : kLeader);
    const auto calls   = dbInterface.db.calls().size();
    const auto packet  = BuildEventUpdatePacket(kLeader, 0, 0, 0, 0, party.Session(kLeader).currentEventType, { 0x0f });
    REQUIRE(packet);
    ipc.Relay(kLeader, *packet);
    if (changed)
    {
        ipc.Queue(ipc.registry.CaptureIpcScope(kLeader), ipc::PartySync{ kLeader, kTrialPartyGroupId, kLeader, { kLeader, kSecond } });
    }
    auto&      engine = party.App().EngineForTest();
    const auto now    = party.Now();
    bahamut::map::MapEngineTestAccess::InitializeRuntimeCadence(engine, now);
    CHECK(bahamut::map::MapEngineTestAccess::Poll(engine, MapGameplayPollKind::Runtime, now + 1000, ipc.endpoint.client).resultCode == MapGameplayPollResultCode::Deferred);
    CHECK(dbInterface.db.calls().size() == calls);
    CHECK(party.Session(kLeader).contentAreas.empty());
    CHECK(party.Session(kLeader).nextContentAreaId == nextArea);
    CHECK(party.Player(kLeader).GetCharVar(kSeals.progVar) == progress);
    CHECK(party.Player(kLeader).QuestPhase(kSeals.questId) == phase);
    for (const auto actor : { kLeader, kSecond, kThird })
    {
        CHECK_FALSE(party.Session(actor).contentParticipation);
        CHECK_FALSE(party.Session(actor).character->currentPrivateArea);
        CHECK_FALSE(party.Session(actor).character->contentReturn);
        CHECK(party.Session(actor).character->currentContentInstanceId == 0);
    }
    CHECK(ipc.TakeMap().empty());
    ipc.Release(command, engine, now + 1000);
    if (changed)
    {
        CHECK(party.Session(kLeader).contentAreas.empty());
        CHECK(party.Session(kLeader).nextContentAreaId == nextArea);
        for (const auto actor : { kLeader, kSecond, kThird })
        {
            CHECK_FALSE(party.Session(actor).contentParticipation);
            CHECK_FALSE(party.Session(actor).character->currentPrivateArea);
        }
    }
    else
    {
        REQUIRE(party.Session(kLeader).contentAreas.size() == 1);
        CHECK(party.LeaderArea().participants.size() == 2);
        const auto instance = ContentInstanceIdOf(party.LeaderArea());
        for (const auto actor : { kLeader, kSecond, kThird })
        {
            CHECK(party.Session(actor).character->currentContentInstanceId == instance);
            CHECK(party.Session(actor).character->currentPrivateArea == std::optional<std::string>(kSeals.area));
        }
        static_cast<void>(bahamut::map::MapEngineTestAccess::Poll(engine, MapGameplayPollKind::Runtime, now + 1001, ipc.endpoint.client));
        CHECK(party.Session(kLeader).contentAreas.size() == 1);
        CHECK(party.LeaderArea().participants.size() == 2);
    }
}

TEST_CASE("Recruitment barriers preserve permissive content until release", "[map][ipc][recruitment][content][party][lua][database][map-runtime-content-party]")
{
    using namespace bahamut;
    using namespace bahamut::map;
    test::PlayerSpec spare;
    spare.sessionId = kInterfaceCharacter;
    tests::harness::ScopedCharacterInterfaceDatabase dbInterface(test::MakeTestCharacter(spare));
    TrialParty                                       party(PartyOfThree(), kSeals, true);
    auto&                                            ipc = party.Ipc();
    party.SyncParty({ kLeader, kSecond, kThird });
    party.EnterParty({ kSecond, kThird });
    enum class Exit
    {
        Finish,
        HelperEnd,
        OwnerEnd,
        Knockout,
        ReturnRetry
    };
    const auto                         exit     = GENERATE(Exit::Finish, Exit::HelperEnd, Exit::OwnerEnd, Exit::Knockout, Exit::ReturnRetry);
    const auto                         instance = ContentInstanceIdOf(party.LeaderArea());
    std::optional<protocol::SubPacket> finish;
    if (exit == Exit::Finish)
    {
        party.Runtime().TickContentUpdate(party.Now());
        REQUIRE(party.Runtime().DamageMob(party.FamiliarActorId(), kLeader, 100000).Succeeded());
        party.AwaitWin();
        const auto director = party.Player(kLeader).FindDirector(kSeals.director);
        REQUIRE(party.Player(kLeader).StartEvent(director, "noticeEvent", 5).succeeded);
        finish = BuildEventUpdatePacket(kLeader, director, 0, 0, 0, 5, { 0x0f });
        REQUIRE(finish);
    }
    if (exit == Exit::Knockout || exit == Exit::ReturnRetry)
    {
        REQUIRE(party.Player(kLeader).KnockOut().succeeded);
    }
    if (exit == Exit::ReturnRetry)
    {
        party.Session(kSecond).cleanseMedicinePending = true;
    }
    for (const auto actor : { kLeader, kSecond, kThird })
    {
        REQUIRE_FALSE(IsRecruitmentContentRestricted(party.Runtime().Sessions(), actor));
    }
    static_cast<void>(ipc.TakeMap());
    const auto command = ipc.Acquire(kSecond, kThird);
    const auto calls   = dbInterface.db.calls().size();
    if (finish)
    {
        ipc.Relay(kLeader, *finish);
    }
    if (exit == Exit::HelperEnd || exit == Exit::OwnerEnd)
    {
        const auto actor     = exit == Exit::OwnerEnd ? kLeader : kThird;
        const auto departure = ipc.registry.ApplyClientDisconnect(actor);
        REQUIRE(departure.backendSend);
        REQUIRE(std::holds_alternative<ipc::SessionEnd>(departure.backendSend->message));
        static_cast<void>(ipc.endpoint.server.DispatchScopedBackendSends(ipc.context, std::vector<world::BackendSend>{ *departure.backendSend }));
        ipc.endpoint.FlushWorld();
        ipc.endpoint.client.PumpIncoming(ipc.endpoint.now);
    }
    auto&      engine = party.App().EngineForTest();
    const auto now    = party.Now();
    bahamut::map::MapEngineTestAccess::InitializeRuntimeCadence(engine, now);
    CHECK(bahamut::map::MapEngineTestAccess::Poll(engine, MapGameplayPollKind::Runtime, now + 1000, ipc.endpoint.client).resultCode == MapGameplayPollResultCode::Deferred);
    CHECK(dbInterface.db.calls().size() == calls);
    CHECK(party.LeaderArea().participants.size() == 2);
    CHECK_FALSE(party.LeaderArea().isFinished);
    for (const auto actor : { kLeader, kSecond, kThird })
    {
        CHECK(party.Session(actor).character->currentContentInstanceId == instance);
        CHECK_FALSE(IsRecruitmentContentRestricted(party.Runtime().Sessions(), actor));
    }
    CHECK(ipc.TakeMap().empty());
    ipc.Release(command, engine, now + 1000);
    if (exit == Exit::Knockout || exit == Exit::ReturnRetry)
    {
        static_cast<void>(bahamut::map::MapEngineTestAccess::Poll(engine, MapGameplayPollKind::Runtime, now + 2000, ipc.endpoint.client));
    }
    if (exit == Exit::ReturnRetry)
    {
        REQUIRE(party.Session(kSecond).contentParticipation);
        CHECK(party.Session(kSecond).character->currentContentInstanceId == instance);
        party.Session(kSecond).cleanseMedicinePending = false;
        static_cast<void>(bahamut::map::MapEngineTestAccess::Poll(engine, MapGameplayPollKind::Runtime, now + 3000, ipc.endpoint.client));
    }
    if (exit == Exit::HelperEnd)
    {
        CHECK_FALSE(party.Runtime().Sessions().Contains(kThird));
        CHECK(party.LeaderArea().participants.size() == 1);
        party.RequireOwnerRunIntact();
    }
    else
    {
        CHECK_FALSE(party.Session(kSecond).contentParticipation);
        party.RequirePublicAtPost(kSecond);
        if (exit == Exit::OwnerEnd)
        {
            CHECK_FALSE(party.Runtime().Sessions().Contains(kLeader));
        }
        if (exit == Exit::Finish)
        {
            party.RequirePublicAtPost(kLeader);
            CHECK(party.Player(kLeader).QuestPhase(kSeals.questId) == 2);
        }
    }
}

namespace
{

// The chat text a command's dispatch sent, for a substring check.
[[nodiscard]] bool SentText(const bahamut::test::EventCallResult& result, std::string_view text)
{
    return DescribeSends(result.clientSends).find(text) != std::string::npos;
}

[[nodiscard]] bool AllAreasFinished(const bahamut::map::MapSession& session)
{
    return std::all_of(
        session.contentAreas.begin(),
        session.contentAreas.end(),
        [](const bahamut::map::MapContentAreaState& area)
        {
            return area.isFinished;
        });
}

} // namespace

// The notice event parks the owner on the win signal; the GM's own dispatch
// resumes that park through sendSignal.
TEST_CASE("GM director signal win resumes the owner's parked content wait", "[map][content][lua][database][party][gm][map-runtime-content-party]")
{
    TrialParty party({ { kLeader } });
    party.EnterParty({});
    party.Session(kLeader).character->gmLevel = 4U;
    const TrialProfile& profile               = party.Profile();
    REQUIRE(party.Player(kLeader).CoroutineWaitSignal() == profile.winSignal);

    const auto result = party.Player(kLeader).SendChat("!director signal win");
    INFO(result.errorName);
    REQUIRE(result.succeeded);
    CHECK(SentText(result, "Requested signal 'win' for SimpleContentCom0g101."));
    CHECK(party.Player(kLeader).CoroutineWaitSignal() != profile.winSignal);
}

// The abort runs onAbort, which restores the retry phase and returns the owner;
// the win's quest progress never lands.
TEST_CASE("GM instance reset aborts the owner's trial without the completion hooks", "[map][content][lua][database][party][gm][map-runtime-content-party]")
{
    TrialParty party({ { kLeader } });
    party.EnterParty({});
    party.Session(kLeader).character->gmLevel = 4U;
    const TrialProfile& profile               = party.Profile();

    const auto result = party.Player(kLeader).SendChat("!instance reset");
    INFO(result.errorName);
    REQUIRE(result.succeeded);
    CHECK(SentText(result, "Requested an abort of SimpleContentCom0g101."));
    CHECK(AllAreasFinished(party.Session(kLeader)));
    party.RequirePublicAtPost(kLeader);
    CHECK(party.Player(kLeader).GetCharVar(profile.progVar) == profile.progress);
    CHECK(party.Player(kLeader).QuestPhase(profile.questId) == profile.questPhase);
}

// A participant's session holds no area, so contentFailed would pick area 0 and
// fail the dispatch; every GM verb that depends on the owner refuses first.
TEST_CASE("GM content verbs refuse a participant and leave the owner's run intact", "[map][content][lua][database][party][gm][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond } });
    party.SyncParty({ kLeader, kSecond });
    party.EnterParty({ kSecond });
    party.Session(kSecond).character->gmLevel = 4U;

    const auto reset = party.Player(kSecond).SendChat("!instance reset");
    INFO(reset.errorName);
    REQUIRE(reset.succeeded);
    CHECK(SentText(reset, "Only the run's owner can reset it."));

    const auto signal = party.Player(kSecond).SendChat("!director signal win");
    INFO(signal.errorName);
    REQUIRE(signal.succeeded);
    CHECK(SentText(signal, "Only the run's owner can signal it."));

    CHECK(party.Session(kSecond).contentParticipation.has_value());
    party.RequireOwnerRunIntact();
}

TEST_CASE("GM raid reset aborts the owner's raid and refuses a participant", "[map][content][lua][database][party][gm][map-runtime-content-party]")
{
    TrialParty party(GarudaRecruits(0), kGaruda);
    party.SyncParty({ kLeader, kSecond });
    party.Session(kLeader).character->gmLevel = 4U;
    party.Session(kSecond).character->gmLevel = 4U;
    REQUIRE(party.Player(kLeader).SendChat("!raid garuda_hard").succeeded);
    REQUIRE(party.Session(kLeader).contentAreas.size() == 1);
    REQUIRE(party.Session(kSecond).contentParticipation.has_value());

    const auto refused = party.Player(kSecond).SendChat("!raid reset");
    INFO(refused.errorName);
    REQUIRE(refused.succeeded);
    CHECK(SentText(refused, "Only the run's owner can reset it."));
    CHECK_FALSE(party.Session(kLeader).contentAreas.front().isFinished);
    CHECK(party.Session(kSecond).contentParticipation.has_value());

    const auto reset = party.Player(kLeader).SendChat("!raid reset");
    INFO(reset.errorName);
    REQUIRE(reset.succeeded);
    CHECK(SentText(reset, "Requested an abort of instanceRaidNormalGaruda."));
    CHECK(AllAreasFinished(party.Session(kLeader)));
    CHECK_FALSE(party.Session(kSecond).contentParticipation.has_value());
}

// An owner's older unfinished area comes first in its session, and
// contentFailed ends the first one, not the run the owner stands in.
TEST_CASE("GM content verbs refuse an owner whose first unfinished area is not the run it stands in", "[map][content][lua][database][party][gm][map-runtime-content-party]")
{
    TrialParty party({ { kLeader } });
    party.EnterParty({});
    bahamut::map::MapSession& leader = party.Session(kLeader);
    leader.character->gmLevel        = 4U;
    REQUIRE(leader.contentAreas.size() == 1);
    const std::uint32_t               runningAreaId = leader.contentAreas.front().contentAreaId;
    bahamut::map::MapContentAreaState older         = leader.contentAreas.front();
    older.contentAreaId += 100U;
    older.participants.clear();
    leader.contentAreas.insert(leader.contentAreas.begin(), std::move(older));

    const auto reset = party.Player(kLeader).SendChat("!instance reset");
    INFO(reset.errorName);
    REQUIRE(reset.succeeded);
    CHECK(SentText(reset, "Only the run's owner can reset it."));

    const auto signal = party.Player(kLeader).SendChat("!director signal win");
    INFO(signal.errorName);
    REQUIRE(signal.succeeded);
    CHECK(SentText(signal, "Only the run's owner can signal it."));

    REQUIRE(leader.contentAreas.size() == 2);
    CHECK_FALSE(leader.contentAreas.front().isFinished);
    CHECK_FALSE(leader.contentAreas.back().isFinished);
    CHECK(leader.contentAreas.back().contentAreaId == runningAreaId);
    CHECK(leader.character->currentContentInstanceId == bahamut::map::ContentInstanceIdOf(leader.contentAreas.back()));
    CHECK(party.Player(kLeader).CoroutineWaitSignal() == party.Profile().winSignal);
}

// Skirmish entry from Storm Captain Loetahlsyn in Limsa Lominsa (230): a party
// of four to eight, all level 45 Disciples of War or Magic enlisted in a Grand
// Company and clear of the lockout, takes a private copy of the chosen isle.
namespace
{

constexpr std::uint32_t kLimsaLominsa       = 230;
constexpr std::uint32_t kLockesLie          = 236;
constexpr std::uint32_t kTurtlebackIsland   = 237;
constexpr std::uint32_t kLimsaUpperDecks    = 133;
constexpr std::uint16_t kSkirmishLevel      = 45;
constexpr std::uint32_t kSkirmishWinLock    = 900;
constexpr std::uint32_t kSkirmishLossLock   = 300;
constexpr std::uint32_t kLockesExitGuide    = 1002088;
constexpr std::uint16_t kSetActorProperty   = 0x0137;
constexpr std::uint16_t kSetControlState    = 0x0193;
constexpr std::uint8_t  kSkirmishTimerSubOp = 0x16;
constexpr std::uint16_t kInventoryFullText  = 60022;
constexpr std::uint8_t  kLockesLieChoice    = 2;
constexpr std::uint8_t  kTurtlebackChoice   = 3;
// The Giantsgall weapons a win grants (scripts/data/skirmishes.lua).
constexpr std::array<std::uint32_t, 7> kGiantsgall{ 4020411, 4030608, 4040511, 4070411, 4080511, 5020411, 5030411 };

const TrialProfile kSkirmish{
    "Skirmish",
    0,
    kLimsaLominsa,
    kLimsaUpperDecks,
    "SkirmishLockesLie",
    "Quest/QuestDirectorNMRush01",
    "",
    "",
    "Storm_Captain_Loetahlsyn",
    "talkDefault",
    1,
    "processWarpAsk",
    "",
    { -640.400, 1.023, 406.023, 1.604 },
};

[[nodiscard]] Recruit SkirmishRecruit(std::uint32_t sessionId, double offset)
{
    Recruit recruit{ sessionId, false, static_cast<std::uint8_t>(bahamut::ClassId::Gla), 0, offset, kSkirmishLevel };
    recruit.grandCompany = 1;
    return recruit;
}

[[nodiscard]] std::vector<Recruit> SkirmishParty()
{
    return { SkirmishRecruit(kLeader, 0.0), SkirmishRecruit(kSecond, 0.5), SkirmishRecruit(kThird, 1.0), SkirmishRecruit(kFourth, 1.5) };
}

// The lockout endpoints are wall-clock seconds, as getServerTime reads them.
[[nodiscard]] std::uint32_t WallSeconds()
{
    return static_cast<std::uint32_t>(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}

// Talks to the captain and picks an isle. The gate runs on the answer.
[[nodiscard]] bahamut::test::EventCallResult ChooseIsle(TrialParty& party, std::uint8_t choice)
{
    const auto ask = party.Enter();
    INFO(ask.errorName);
    INFO(DescribeSends(ask.clientSends));
    REQUIRE(ask.succeeded);
    REQUIRE(DescribeSends(ask.clientSends).find("processWarpAsk") != std::string::npos);
    return party.Player(kLeader).UpdateEvent(0, std::nullopt, { 0x00, 0x00, 0x00, 0x00, choice });
}

[[nodiscard]] std::uint32_t SavedSkirmishTimer(std::uint32_t characterId)
{
    const auto row = bahamut::db::PreparedStmt("SELECT skirmish FROM chara_timers WHERE character_id=?", characterId);
    REQUIRE(row);
    return row->Next() ? row->Get<std::uint32_t>("skirmish") : 0U;
}

[[nodiscard]] std::uint32_t SkirmishTimer(TrialParty& party, std::uint32_t sessionId)
{
    return party.Session(sessionId).character->timers.GetValue(bahamut::map::CharacterTimerSlot::Skirmish);
}

[[nodiscard]] std::size_t GiantsgallCount(TrialParty& party, std::uint32_t sessionId)
{
    std::size_t count = 0;
    for (const bahamut::map::CharacterItemPackage& package : party.Session(sessionId).character->itemPackages)
    {
        for (const bahamut::map::CharacterInventoryItem& item : package.items)
        {
            if (std::find(kGiantsgall.begin(), kGiantsgall.end(), item.itemId) != kGiantsgall.end())
            {
                ++count;
            }
        }
    }
    return count;
}

[[nodiscard]] std::optional<std::uint32_t> ExitGuideId(TrialParty& party)
{
    const bahamut::map::MapContentAreaState& area  = party.LeaderArea();
    const auto                               guide = std::find_if(
        area.spawnedActors.begin(),
        area.spawnedActors.end(),
        [](const bahamut::map::MapContentActorState& actor)
        {
            return actor.actorClassId == kLockesExitGuide;
        });
    if (guide == area.spawnedActors.end())
    {
        return std::nullopt;
    }
    return guide->actorId;
}

// The owner's warp out erases a finished isle, so a closed one may be gone.
[[nodiscard]] bool IsleClosed(TrialParty& party)
{
    const std::vector<bahamut::map::MapContentAreaState>& areas = party.Session(kLeader).contentAreas;
    return areas.empty() || areas.front().isFinished;
}

// The client's Skirmish retry timer: 0x0193 subop 0x16 with time left.
[[nodiscard]] bool HasSkirmishRetryTimer(const std::vector<bahamut::test::ClientSendView>& sends)
{
    return std::any_of(
        sends.begin(),
        sends.end(),
        [](const bahamut::test::ClientSendView& send)
        {
            return send.opcode == kSetControlState && send.payload.size() >= 8 && send.payload[0] == kSkirmishTimerSubOp &&
                   (send.payload[4] | send.payload[5] | send.payload[6] | send.payload[7]) != 0;
        });
}

[[nodiscard]] bool HasTextId(const std::vector<bahamut::test::ClientSendView>& sends, std::uint16_t textId)
{
    const std::vector<std::uint16_t> textIds = GameMessageTextIds(sends);
    return std::find(textIds.begin(), textIds.end(), textId) != textIds.end();
}

// Enters the isle with the whole party and lands every client there.
void EnterSkirmish(TrialParty& party, std::uint8_t choice)
{
    party.SyncParty({ kLeader, kSecond, kThird, kFourth });
    const auto entered = ChooseIsle(party, choice);
    INFO(entered.errorName);
    INFO(DescribeSends(entered.clientSends));
    REQUIRE(entered.succeeded);
    party.Record(kLeader, entered);
    for (const std::uint32_t sessionId : { kLeader, kSecond, kThird, kFourth })
    {
        party.ArriveHelper(sessionId);
    }
}

// Lands the kill on every standing enemy, ticking until the isle is won.
void ClearIsle(TrialParty& party)
{
    for (int round = 0; round < 12 && !ExitGuideId(party).has_value(); ++round)
    {
        std::vector<std::uint32_t> standing;
        for (const bahamut::map::MapContentActorState& actor : party.LeaderArea().spawnedActors)
        {
            if (actor.isBattleNpc && !actor.isDefeated)
            {
                standing.push_back(actor.actorId);
            }
        }
        for (const std::uint32_t mobId : standing)
        {
            static_cast<void>(party.Runtime().DamageMob(mobId, kSecond, 100000));
        }
        party.Runtime().TickContentUpdate(party.Now());
    }
}

void RequireSkirmishRefused(TrialParty& party, const bahamut::test::EventCallResult& answer, const LesserBaseline& before, bool lockout)
{
    INFO(answer.errorName);
    INFO(DescribeSends(answer.clientSends));
    REQUIRE(answer.succeeded);
    if (lockout)
    {
        CHECK(DescribeSends(answer.clientSends).find("retry timer") != std::string::npos);
    }
    else
    {
        // The client's requirement lines close the talk once they are read.
        CHECK(DescribeSends(answer.clientSends).find("processNotWarp") != std::string::npos);
        REQUIRE(party.Player(kLeader).UpdateEvent().succeeded);
    }
    RequireLesserRefused(party, { kLeader, kSecond, kThird, kFourth }, before);
    for (const std::uint32_t sessionId : { kLeader, kSecond, kThird, kFourth })
    {
        CHECK(party.Session(sessionId).character->currentZoneId == kLimsaLominsa);
    }
}

} // namespace

TEST_CASE("Skirmish entry refuses a party that does not meet the captain's terms", "[map][content][lua][database][party][skirmish][map-runtime-content-party]")
{
    std::vector<Recruit>       recruits = SkirmishParty();
    std::vector<std::uint32_t> members{ kLeader, kSecond, kThird, kFourth };
    std::uint32_t              owner   = kLeader;
    bool                       lockout = false;
    SECTION("the speaker does not lead")
    {
        owner = kSecond;
    }
    SECTION("a party of three")
    {
        members = { kLeader, kSecond, kThird };
    }
    SECTION("a member below level 45")
    {
        recruits[2].level = kSkirmishLevel - 1;
    }
    SECTION("a member of a Disciple of the Hand")
    {
        recruits[1].mainSkill = static_cast<std::uint8_t>(bahamut::ClassId::Crp);
    }
    SECTION("a member with no Grand Company")
    {
        recruits[3].grandCompany = 0;
    }
    SECTION("a member under the Skirmish lockout")
    {
        recruits[1].skirmishTimer = WallSeconds() + 600;
        lockout                   = true;
    }
    TrialParty              party(recruits, kSkirmish);
    bahamut::ipc::PartySync sync;
    sync.partyGroupId   = kTrialPartyGroupId;
    sync.ownerActorId   = owner;
    sync.memberActorIds = members;
    for (const std::uint32_t sessionId : members)
    {
        sync.sessionId    = sessionId;
        const auto synced = party.Runtime().Social().ProcessPartySync(sync);
        INFO(bahamut::map::ToString(synced.error));
        REQUIRE(synced.Succeeded());
    }

    const LesserBaseline before = TakeBaseline(party);
    RequireSkirmishRefused(party, ChooseIsle(party, kLockesLieChoice), before, lockout);
}

TEST_CASE("Skirmish entry moves a ready party of four onto the chosen isle", "[map][content][lua][database][party][skirmish][map-runtime-content-party]")
{
    std::uint8_t  choice       = kLockesLieChoice;
    std::uint32_t zoneId       = kLockesLie;
    std::size_t   openingCount = 14;
    std::string   director     = "Quest/QuestDirectorNMRush01";
    SECTION("Locke's Lie")
    {
    }
    SECTION("Turtleback Island")
    {
        choice       = kTurtlebackChoice;
        zoneId       = kTurtlebackIsland;
        openingCount = 1;
        director     = "Quest/QuestDirectorNMRush02";
    }
    TrialParty party(SkirmishParty(), kSkirmish);
    EnterSkirmish(party, choice);

    const bahamut::map::MapSession&          leader = party.Session(kLeader);
    const bahamut::map::MapContentAreaState& area   = party.LeaderArea();
    CHECK(area.parentZoneId == zoneId);
    CHECK(area.directorPath == director);
    CHECK(area.maxPartySize == 8);
    CHECK(area.participants.size() == 3);
    CHECK(leader.character->currentZoneId == zoneId);
    const auto enemies = std::count_if(
        area.spawnedActors.begin(),
        area.spawnedActors.end(),
        [](const bahamut::map::MapContentActorState& actor)
        {
            return actor.isBattleNpc;
        });
    CHECK(static_cast<std::size_t>(enemies) == openingCount);

    // Every entrant's client gets the director's timer work on the first ticks.
    party.Runtime().TickContentUpdate(party.Now());
    for (const std::uint32_t sessionId : { kLeader, kSecond, kThird, kFourth })
    {
        INFO("session " << sessionId);
        CHECK(party.Session(sessionId).character->currentContentInstanceId == bahamut::map::ContentInstanceIdOf(area));
        const bool timed = party.ReceivedOpcodeFrom(sessionId, area.directorActorId, kSetActorProperty);
        INFO(party.ReceivedSources(sessionId));
        CHECK(timed);
    }
}

TEST_CASE("A Skirmish win grants one Giantsgall weapon, the win lockout and the exit", "[map][content][lua][database][party][skirmish][map-runtime-content-party]")
{
    TrialParty party(SkirmishParty(), kSkirmish);
    EnterSkirmish(party, kLockesLieChoice);
    party.Runtime().TickContentUpdate(party.Now());
    const std::uint32_t start = WallSeconds();
    ClearIsle(party);

    const std::optional<std::uint32_t> guideId = ExitGuideId(party);
    REQUIRE(guideId.has_value());
    CHECK_FALSE(party.LeaderArea().isFinished);
    std::size_t weapons = 0;
    for (const std::uint32_t sessionId : { kLeader, kSecond, kThird, kFourth })
    {
        INFO("session " << sessionId);
        weapons += GiantsgallCount(party, sessionId);
        const std::uint32_t endpoint = SkirmishTimer(party, sessionId);
        CHECK(endpoint >= start + kSkirmishWinLock);
        CHECK(endpoint <= WallSeconds() + kSkirmishWinLock);
        CHECK(SavedSkirmishTimer(party.Session(sessionId).character->id) == endpoint);
    }
    CHECK(weapons == 1);

    // The exit guide's Yes returns the leader, and the isle's close returns the party.
    const auto talk = party.Player(kLeader).StartEvent(*guideId, "talkDefault", 1);
    INFO(talk.errorName);
    INFO(DescribeSends(talk.clientSends));
    REQUIRE(talk.succeeded);
    REQUIRE(DescribeSends(talk.clientSends).find("processReturnAsk") != std::string::npos);
    const auto yes = party.Player(kLeader).UpdateEvent(0, std::nullopt, { 0x00, 0x00, 0x00, 0x00, 0x01 });
    INFO(yes.errorName);
    REQUIRE(yes.succeeded);
    CHECK(IsleClosed(party));
    for (const std::uint32_t sessionId : { kLeader, kSecond, kThird, kFourth })
    {
        INFO("session " << sessionId);
        CHECK(party.Session(sessionId).character->currentZoneId == kLimsaLominsa);
        CHECK_FALSE(party.Session(sessionId).contentParticipation.has_value());
    }

    // The lockout survives a relog, and the client's retry timer shows it again.
    const std::uint32_t endpoint = SkirmishTimer(party, kThird);
    static_cast<void>(party.Player(kThird).DrainPendingSessionSends());
    bahamut::ipc::SessionEnd end;
    end.sessionId                   = kThird;
    end.worldRegistrationGeneration = party.Session(kThird).worldRegistrationGeneration;
    REQUIRE(party.Runtime().ProcessSessionEnd(end).Succeeded());
    REQUIRE(party.Player(kThird).Login().succeeded);
    const auto relogged = party.Player(kThird).CompleteZoneIn();
    REQUIRE(relogged.succeeded);
    CHECK(SkirmishTimer(party, kThird) == endpoint);
    const auto pending = party.Player(kThird).DrainPendingSessionSends();
    CHECK((HasSkirmishRetryTimer(relogged.clientSends) || HasSkirmishRetryTimer(pending.clientSends)));
}

TEST_CASE("A Skirmish timeout or wipe fails with the loss lockout and returns the party", "[map][content][lua][database][party][skirmish][map-runtime-content-party]")
{
    bool timeout = true;
    SECTION("the time limit runs out")
    {
    }
    SECTION("every entrant is knocked out")
    {
        timeout = false;
    }
    TrialParty party(SkirmishParty(), kSkirmish);
    EnterSkirmish(party, kTurtlebackChoice);
    party.Runtime().TickContentUpdate(party.Now());
    const std::uint32_t start = WallSeconds();

    if (timeout)
    {
        // The run's clock reads the tick time against its start.
        bahamut::map::MapContentAreaState& area = party.Session(kLeader).contentAreas.front();
        REQUIRE(area.runStartedAtMillis.has_value());
        *area.runStartedAtMillis -= 1800U * 1000U;
    }
    else
    {
        for (const std::uint32_t sessionId : { kLeader, kSecond, kThird, kFourth })
        {
            REQUIRE(party.Player(sessionId).KnockOut().succeeded);
        }
    }
    for (int tick = 0; tick < 30 && !IsleClosed(party); ++tick)
    {
        party.Runtime().TickContentUpdate(party.Now());
    }
    REQUIRE(IsleClosed(party));

    for (const std::uint32_t sessionId : { kLeader, kSecond, kThird, kFourth })
    {
        INFO("session " << sessionId);
        const std::uint32_t endpoint = SkirmishTimer(party, sessionId);
        CHECK(endpoint >= start + kSkirmishLossLock);
        CHECK(endpoint <= WallSeconds() + kSkirmishLossLock);
        CHECK(SavedSkirmishTimer(party.Session(sessionId).character->id) == endpoint);
        CHECK(GiantsgallCount(party, sessionId) == 0);
        CHECK_FALSE(party.Session(sessionId).contentParticipation.has_value());
        // A knocked-out entrant is detached where it fell, with no warp.
        if (timeout)
        {
            CHECK(party.Session(sessionId).character->currentZoneId == kLimsaLominsa);
        }
    }
}

TEST_CASE("A Skirmish loss never shortens a longer lockout", "[map][content][lua][database][party][skirmish][map-runtime-content-party]")
{
    TrialParty party(SkirmishParty(), kSkirmish);
    EnterSkirmish(party, kTurtlebackChoice);
    party.Runtime().TickContentUpdate(party.Now());
    const std::uint32_t start = WallSeconds();

    // A win lockout from a second run, as an early leaver of this one could hold.
    const std::uint32_t longer   = start + kSkirmishWinLock + 600U;
    const std::uint32_t holderId = party.Session(kFourth).character->id;
    REQUIRE(bahamut::db::PreparedStmt("INSERT INTO chara_timers (character_id, skirmish) VALUES (?, ?) ON DUPLICATE KEY UPDATE skirmish = VALUES(skirmish)", holderId, longer));
    party.Session(kFourth).character->timers.values[static_cast<std::size_t>(bahamut::map::CharacterTimerSlot::Skirmish)] = longer;

    bahamut::map::MapContentAreaState& area = party.Session(kLeader).contentAreas.front();
    REQUIRE(area.runStartedAtMillis.has_value());
    *area.runStartedAtMillis -= 1800U * 1000U;
    for (int tick = 0; tick < 30 && !IsleClosed(party); ++tick)
    {
        party.Runtime().TickContentUpdate(party.Now());
    }
    REQUIRE(IsleClosed(party));

    CHECK(SavedSkirmishTimer(holderId) == longer);
    CHECK(SkirmishTimer(party, kFourth) == longer);
    const std::uint32_t loss = SkirmishTimer(party, kSecond);
    CHECK(loss >= start + kSkirmishLossLock);
    CHECK(loss <= WallSeconds() + kSkirmishLossLock);
}

TEST_CASE("A Skirmish leader who leaves fails the run for every entrant", "[map][content][lua][database][party][skirmish][map-runtime-content-party]")
{
    bool logout = true;
    SECTION("the leader logs out")
    {
    }
    SECTION("the leader warps back to Limsa Lominsa")
    {
        logout = false;
    }
    TrialParty party(SkirmishParty(), kSkirmish);
    EnterSkirmish(party, kLockesLieChoice);
    party.Runtime().TickContentUpdate(party.Now());
    const std::uint32_t                    start = WallSeconds();
    std::map<std::uint32_t, std::uint32_t> characterIds;
    for (const std::uint32_t sessionId : { kLeader, kSecond, kThird, kFourth })
    {
        characterIds[sessionId] = party.Session(sessionId).character->id;
    }

    if (logout)
    {
        // The teardown settles through the isle's onDestroy while the party is still bound.
        bahamut::ipc::SessionEnd end;
        end.sessionId                   = kLeader;
        end.worldRegistrationGeneration = party.Session(kLeader).worldRegistrationGeneration;
        REQUIRE(party.Runtime().ProcessSessionEnd(end).Succeeded());
    }
    else
    {
        // The leader's warp detaches the party before the next tick settles the loss.
        REQUIRE(party.Player(kLeader).GotoZone(kLimsaLominsa, kSkirmish.post.x, kSkirmish.post.y, kSkirmish.post.z));
        CHECK_FALSE(party.Session(kSecond).contentParticipation.has_value());
        party.Runtime().TickContentUpdate(party.Now());
        CHECK(IsleClosed(party));
    }

    for (const std::uint32_t sessionId : { kLeader, kSecond, kThird, kFourth })
    {
        INFO("session " << sessionId);
        const std::uint32_t saved = SavedSkirmishTimer(characterIds[sessionId]);
        CHECK(saved >= start + kSkirmishLossLock);
        CHECK(saved <= WallSeconds() + kSkirmishLossLock);
        if (!logout || sessionId != kLeader)
        {
            CHECK(SkirmishTimer(party, sessionId) == saved);
        }
    }
}

TEST_CASE("A Skirmish leader who logs out before the isle's first tick fails the run for every entrant", "[map][content][lua][database][party][skirmish][map-runtime-content-party]")
{
    TrialParty party(SkirmishParty(), kSkirmish);
    party.SyncParty({ kLeader, kSecond, kThird, kFourth });
    const std::uint32_t start   = WallSeconds();
    const auto          entered = ChooseIsle(party, kTurtlebackChoice);
    INFO(entered.errorName);
    REQUIRE(entered.succeeded);
    {
        const bahamut::map::MapContentAreaState& area = party.LeaderArea();
        CHECK(area.admitted);
        CHECK(area.participants.size() == 3);
        // No content tick has run, so the isle's script has not seen the run yet.
        CHECK_FALSE(area.runStartedAtMillis.has_value());
    }
    std::map<std::uint32_t, std::uint32_t> characterIds;
    for (const std::uint32_t sessionId : { kLeader, kSecond, kThird, kFourth })
    {
        characterIds[sessionId] = party.Session(sessionId).character->id;
    }

    bahamut::ipc::SessionEnd end;
    end.sessionId                   = kLeader;
    end.worldRegistrationGeneration = party.Session(kLeader).worldRegistrationGeneration;
    REQUIRE(party.Runtime().ProcessSessionEnd(end).Succeeded());

    for (const std::uint32_t sessionId : { kLeader, kSecond, kThird, kFourth })
    {
        INFO("session " << sessionId);
        const std::uint32_t saved = SavedSkirmishTimer(characterIds[sessionId]);
        CHECK(saved >= start + kSkirmishLossLock);
        CHECK(saved <= WallSeconds() + kSkirmishLossLock);
        if (sessionId != kLeader)
        {
            CHECK(SkirmishTimer(party, sessionId) == saved);
        }
    }
}

TEST_CASE("A Skirmish win locks out an entrant who left before it", "[map][content][lua][database][party][skirmish][map-runtime-content-party]")
{
    bool logout = true;
    SECTION("the entrant logs out")
    {
    }
    SECTION("the entrant warps back to Limsa Lominsa")
    {
        logout = false;
    }
    TrialParty party(SkirmishParty(), kSkirmish);
    EnterSkirmish(party, kLockesLieChoice);
    party.Runtime().TickContentUpdate(party.Now());
    const std::uint32_t start    = WallSeconds();
    const std::uint32_t leaverId = party.Session(kFourth).character->id;
    if (logout)
    {
        bahamut::ipc::SessionEnd end;
        end.sessionId                   = kFourth;
        end.worldRegistrationGeneration = party.Session(kFourth).worldRegistrationGeneration;
        REQUIRE(party.Runtime().ProcessSessionEnd(end).Succeeded());
    }
    else
    {
        REQUIRE(party.Player(kFourth).GotoZone(kLimsaLominsa, kSkirmish.post.x, kSkirmish.post.y, kSkirmish.post.z));
        CHECK_FALSE(party.Session(kFourth).contentParticipation.has_value());
    }
    ClearIsle(party);
    REQUIRE(ExitGuideId(party).has_value());

    const std::uint32_t saved = SavedSkirmishTimer(leaverId);
    CHECK(saved >= start + kSkirmishWinLock);
    CHECK(saved <= WallSeconds() + kSkirmishWinLock);
    CHECK(saved == SkirmishTimer(party, kSecond));
    if (!logout)
    {
        CHECK(SkirmishTimer(party, kFourth) == saved);
        CHECK(GiantsgallCount(party, kFourth) == 0);
    }
    // The weapon stays with the entrants still on the isle.
    CHECK(GiantsgallCount(party, kLeader) + GiantsgallCount(party, kSecond) + GiantsgallCount(party, kThird) == 1);
}

TEST_CASE("A Skirmish enemy attacks an entrant in its sight", "[map][content][lua][database][party][skirmish][map-runtime-content-party]")
{
    TrialParty party(SkirmishParty(), kSkirmish);
    EnterSkirmish(party, kTurtlebackChoice);
    party.Runtime().TickContentUpdate(party.Now());
    const std::uint32_t           mobId = party.FamiliarActorId();
    const bahamut::map::MobState* mob   = party.Runtime().Mobs().Get(mobId);
    REQUIRE(mob != nullptr);
    REQUIRE(mob->enmity.Size() == 0U);

    // The leader steps two yalms in front of the enemy, well inside its 30-yalm sight.
    bahamut::map::CharacterPosition& position = party.Session(kLeader).character->position;
    position.x                                = mob->position.x + 2.0 * std::sin(mob->position.rotation);
    position.y                                = mob->position.y;
    position.z                                = mob->position.z + 2.0 * std::cos(mob->position.rotation);
    REQUIRE(party.Runtime().TickMobAt(mobId, party.Now()).Succeeded());

    mob = party.Runtime().Mobs().Get(mobId);
    REQUIRE(mob != nullptr);
    CHECK(mob->enmity.Size() > 0U);
    CHECK((mob->currentAIState == bahamut::map::MobAIState::Aggro || mob->currentAIState == bahamut::map::MobAIState::Engaged));
}

TEST_CASE("A Skirmish weapon goes only to an entrant with room for it", "[map][content][lua][database][party][skirmish][map-runtime-content-party]")
{
    std::vector<Recruit> recruits = SkirmishParty();
    bool                 room     = true;
    SECTION("only the third entrant has room")
    {
        recruits[0].fullBag = true;
        recruits[1].fullBag = true;
        recruits[3].fullBag = true;
    }
    SECTION("no entrant has room")
    {
        for (Recruit& recruit : recruits)
        {
            recruit.fullBag = true;
        }
        room = false;
    }
    TrialParty party(recruits, kSkirmish);
    EnterSkirmish(party, kLockesLieChoice);
    party.Runtime().TickContentUpdate(party.Now());
    ClearIsle(party);
    REQUIRE(ExitGuideId(party).has_value());

    for (const std::uint32_t sessionId : { kLeader, kSecond, kThird, kFourth })
    {
        INFO("session " << sessionId);
        CHECK(GiantsgallCount(party, sessionId) == (room && sessionId == kThird ? 1U : 0U));
        CHECK(SkirmishTimer(party, sessionId) != 0U);
        // A lost weapon tells each entrant why.
        const auto pending = party.Player(sessionId).DrainPendingSessionSends();
        CHECK(HasTextId(pending.clientSends, kInventoryFullText) == !room);
    }
}

namespace
{

constexpr std::uint32_t kSouthernThanalan        = 174;
constexpr std::uint16_t kIfritHardLevel          = 45;
constexpr std::uint16_t kMemberQuestText         = 52048;
constexpr std::uint32_t kItKillsWithFireLimsa    = 111416;
constexpr std::uint32_t kItKillsWithFireGridania = 111616;
constexpr std::uint32_t kRaidLossLock            = 300;

// The Amalj'aa guide asks for content 3, the Bowl of Embers (Hard).
const TrialProfile kIfritHard{
    "Hard",
    111616,
    kSouthernThanalan,
    kCentralThanalan,
    "",
    "InstanceRaid/InstanceRaidNormalIfrit",
    "",
    "Quest[111616]Prog",
    "Amaljaa_Beastman_Aetheryte",
    "talkDefault",
    1,
    "",
    "",
    { 1513.000, 282.000, 1303.000, 0.000 },
};

[[nodiscard]] std::vector<Recruit> IfritHardRecruits(std::vector<std::uint32_t> helperQuests)
{
    Recruit leader{ kLeader, false, static_cast<std::uint8_t>(bahamut::ClassId::Gla), 0, 0.0, kIfritHardLevel };
    leader.completedQuests = { kItKillsWithFireGridania };
    Recruit helper{ kSecond, false, static_cast<std::uint8_t>(bahamut::ClassId::Gla), 0, 0.5, kIfritHardLevel };
    helper.completedQuests = std::move(helperQuests);
    return { leader, helper };
}

[[nodiscard]] std::uint32_t HardIfritTimer(TrialParty& party, std::uint32_t sessionId)
{
    return party.Session(sessionId).character->timers.GetValue(bahamut::map::CharacterTimerSlot::BowlOfEmbersHard);
}

// The client's content retry timer: 0x0193 sub-op = the timer slot.
[[nodiscard]] bool HasHardIfritRetryTimer(const std::vector<bahamut::test::ClientSendView>& sends)
{
    return std::any_of(
        sends.begin(),
        sends.end(),
        [](const bahamut::test::ClientSendView& send)
        {
            return send.opcode == kSetControlState && send.payload.size() >= 8 &&
                   send.payload[0] == static_cast<std::uint8_t>(bahamut::map::CharacterTimerSlot::BowlOfEmbersHard) &&
                   (send.payload[4] | send.payload[5] | send.payload[6] | send.payload[7]) != 0;
        });
}

} // namespace

TEST_CASE("Ifrit Hard entry needs every entrant's It Kills with Fire from any company", "[map][content][lua][database][party][map-runtime-content-party]")
{
    bool completed = true;
    SECTION("the helper finished another company's version")
    {
    }
    SECTION("the helper finished none")
    {
        completed = false;
    }
    TrialParty party(IfritHardRecruits(completed ? std::vector<std::uint32_t>{ kItKillsWithFireLimsa } : std::vector<std::uint32_t>{}), kIfritHard);
    party.SyncParty({ kLeader, kSecond });

    const auto talk = party.Enter();
    INFO(talk.errorName);
    INFO(DescribeSends(talk.clientSends));
    REQUIRE(talk.succeeded);
    if (!completed)
    {
        const std::vector<std::uint16_t> textIds = GameMessageTextIds(talk.clientSends);
        CHECK(std::find(textIds.begin(), textIds.end(), kMemberQuestText) != textIds.end());
        CHECK(party.Session(kLeader).contentAreas.empty());
        CHECK(party.Session(kLeader).currentEventOwner == 0);
        return;
    }

    RequireRaidAsk(talk.clientSends, 3.0);
    const auto answer = AnswerRaid(party);
    INFO(answer.errorName);
    REQUIRE(answer.succeeded);
    CHECK(party.LeaderArea().parentZoneId == kBowlOfEmbers);
    CHECK(party.Session(kSecond).contentParticipation.has_value());
}

TEST_CASE("A failed primal raid locks out an offline entrant through relog", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party(IfritHardRecruits({ kItKillsWithFireLimsa }), kIfritHard);
    party.SyncParty({ kLeader, kSecond });
    const auto talk = party.Enter();
    REQUIRE(talk.succeeded);
    RequireRaidAsk(talk.clientSends, 3.0);
    REQUIRE(AnswerRaid(party).succeeded);
    party.ArriveHelper(kLeader);
    party.ArriveHelper(kSecond);
    const std::uint32_t helperId = party.Session(kSecond).character->id;

    bahamut::ipc::SessionEnd end;
    end.sessionId                   = kSecond;
    end.worldRegistrationGeneration = party.Session(kSecond).worldRegistrationGeneration;
    REQUIRE(party.Runtime().ProcessSessionEnd(end).Succeeded());

    const std::uint32_t start = WallSeconds();
    // The raid's clock counts content ticks up to its 30 minute limit.
    for (int tick = 0; tick < 1900 && HardIfritTimer(party, kLeader) == 0; ++tick)
    {
        party.Runtime().TickContentUpdate(party.Now());
    }
    const std::uint32_t endpoint = HardIfritTimer(party, kLeader);
    CHECK(endpoint >= start + kRaidLossLock);
    CHECK(endpoint <= WallSeconds() + kRaidLossLock);
    // Past the raid event's fallback the area closes.
    for (int tick = 0; tick < 30; ++tick)
    {
        party.Runtime().TickContentUpdate(party.Now());
    }

    REQUIRE(party.Player(kSecond).Login().succeeded);
    const auto arrival = party.Player(kSecond).CompleteZoneIn();
    REQUIRE(arrival.succeeded);
    CHECK(party.Session(kSecond).character->id == helperId);
    CHECK(HardIfritTimer(party, kSecond) == endpoint);
    CHECK((HasHardIfritRetryTimer(arrival.clientSends) || HasHardIfritRetryTimer(arrival.zoneInClientSends) ||
           HasHardIfritRetryTimer(party.Player(kSecond).DrainPendingSessionSends().clientSends)));

    for (const std::uint32_t sessionId : { kLeader, kSecond })
    {
        REQUIRE(party.GotoPost(sessionId));
        REQUIRE(party.Player(sessionId).CompleteZoneIn().succeeded);
    }
    party.SyncParty({ kLeader, kSecond });
    const auto again = party.Enter();
    INFO(again.errorName);
    INFO(DescribeSends(again.clientSends));
    REQUIRE(again.succeeded);
    CHECK(DescribeSends(again.clientSends).find("retry timer") != std::string::npos);
    CHECK(party.Session(kLeader).currentEventOwner == 0);
    CHECK(party.Session(kSecond).currentContentGroupId == 0);
}

TEST_CASE("A primal raid abandoned before an outcome locks out its entrants", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party(IfritHardRecruits({ kItKillsWithFireLimsa }), kIfritHard);
    party.SyncParty({ kLeader, kSecond });
    const auto talk = party.Enter();
    REQUIRE(talk.succeeded);
    RequireRaidAsk(talk.clientSends, 3.0);
    REQUIRE(AnswerRaid(party).succeeded);
    party.ArriveHelper(kLeader);
    party.ArriveHelper(kSecond);
    REQUIRE(HardIfritTimer(party, kSecond) == 0);

    const std::uint32_t start = WallSeconds();
    SECTION("the leader disconnects")
    {
        bahamut::ipc::SessionEnd end;
        end.sessionId                   = kLeader;
        end.worldRegistrationGeneration = party.Session(kLeader).worldRegistrationGeneration;
        REQUIRE(party.Runtime().ProcessSessionEnd(end).Succeeded());
    }
    SECTION("the leader logs in again over the live session")
    {
        REQUIRE(party.Player(kLeader).Login().succeeded);
        CHECK(HardIfritTimer(party, kLeader) >= start + kRaidLossLock);
    }
    SECTION("the leader warps out")
    {
        REQUIRE(party.GotoPost(kLeader));
        CHECK(party.Session(kLeader).contentAreas.empty());
        CHECK(HardIfritTimer(party, kLeader) >= start + kRaidLossLock);
    }

    const std::uint32_t endpoint = HardIfritTimer(party, kSecond);
    CHECK(endpoint >= start + kRaidLossLock);
    CHECK(endpoint <= WallSeconds() + kRaidLossLock);
}

TEST_CASE("Losing World during a primal raid sets no retry timer", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party(IfritHardRecruits({ kItKillsWithFireLimsa }), kIfritHard);
    party.SyncParty({ kLeader, kSecond });
    const auto talk = party.Enter();
    REQUIRE(talk.succeeded);
    RequireRaidAsk(talk.clientSends, 3.0);
    REQUIRE(AnswerRaid(party).succeeded);
    party.ArriveHelper(kLeader);
    party.ArriveHelper(kSecond);
    REQUIRE(party.LeaderArea().abandonLockout.has_value());

    party.Runtime().EndAllSessionsForPeerLoss();

    for (const std::uint32_t sessionId : { kLeader, kSecond })
    {
        INFO("session " << sessionId);
        REQUIRE(party.Runtime().Sessions().GetSession(sessionId) == nullptr);
        REQUIRE(party.Player(sessionId).Login().succeeded);
        CHECK(HardIfritTimer(party, sessionId) == 0);
    }
}

namespace
{

[[nodiscard]] std::vector<std::uint32_t> BattleNpcIds(TrialParty& party)
{
    std::vector<std::uint32_t> ids;
    for (const auto& actor : party.LeaderArea().spawnedActors)
    {
        if (actor.isBattleNpc)
        {
            ids.push_back(actor.actorId);
        }
    }
    return ids;
}

} // namespace

TEST_CASE("Eye of the Dragon admits a party of four to an ironshell and three crabfishers", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond }, { kThird, false }, { kFourth, false } }, kCrabs);
    party.SyncParty({ kLeader, kSecond, kThird, kFourth });
    party.EnterParty({ kSecond, kThird, kFourth });

    CHECK(party.LeaderArea().maxPartySize == 4);
    CHECK(party.LeaderArea().participants.size() == 3);

    struct Post
    {
        double        x;
        double        z;
        std::uint32_t hp;
    };

    const std::array<Post, 4>        posts{ {
        { 1458.0, -902.0, 4920 },
        { 1462.0, -897.0, 2655 },
        { 1465.0, -898.0, 2655 },
        { 1464.0, -903.0, 2655 },
    } };
    const std::vector<std::uint32_t> mobIds = BattleNpcIds(party);
    REQUIRE(mobIds.size() == posts.size());
    for (const Post& post : posts)
    {
        INFO("post " << post.x << ", " << post.z);
        CHECK(std::count_if(
                  mobIds.begin(),
                  mobIds.end(),
                  [&party, &post](std::uint32_t actorId)
                  {
                      const bahamut::map::MobState* mob = party.Runtime().Mobs().Get(actorId);
                      return mob != nullptr && mob->hpMax == post.hp &&
                             std::abs(mob->homePosition.x - post.x) < 0.01 && std::abs(mob->homePosition.z - post.z) < 0.01;
                  }) == 1);
    }
    party.RequireOwnerRunIntact();
}

TEST_CASE("Eye of the Dragon enemies engage when only a helper walks up", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond } }, kCrabs);
    party.SyncParty({ kLeader, kSecond });
    party.EnterParty({ kSecond });

    const auto engaged = [&party]()
    {
        const std::vector<std::uint32_t> ids = BattleNpcIds(party);
        return std::count_if(ids.begin(), ids.end(), [&party](std::uint32_t actorId)
                             {
                                 const bahamut::map::MobState* mob = party.Runtime().Mobs().Get(actorId);
                                 return mob != nullptr && mob->scriptEngaged && mob->enmity.Size() > 0U;
                             });
    };
    party.Runtime().TickContentUpdate(party.Now());
    REQUIRE(BattleNpcIds(party).size() == 4);
    REQUIRE(engaged() == 0);

    // 9 units from the nearest post, while the leader stays past the 15 unit radius.
    const bahamut::map::CharacterPosition leader = party.Session(kLeader).character->position;
    REQUIRE(std::hypot(leader.x - 1465.0, leader.z + 898.0) > 15.0);
    WalkTo(party, kSecond, 1474.0F, -898.0F);
    party.Runtime().TickContentUpdate(party.Now());

    CHECK(engaged() == 4);
}

TEST_CASE("Eye of the Dragon refuses a party of five and an unready member", "[map][content][lua][database][party][map-runtime-content-party]")
{
    std::vector<Recruit>       recruits{ { kLeader }, { kSecond }, { kThird } };
    std::vector<std::uint32_t> members{ kLeader, kSecond, kThird };
    std::string                refusal;
    SECTION("five members")
    {
        recruits.push_back({ kFourth });
        recruits.push_back({ kFifth });
        members.push_back(kFourth);
        members.push_back(kFifth);
        refusal = "too large";
    }
    SECTION("a member in another zone")
    {
        recruits[2].zoneId = kCrabs.otherZoneId;
        refusal            = "not ready";
    }

    TrialParty party(recruits, kCrabs);
    party.SyncParty(members);
    const std::uint32_t nextContentAreaId = party.Session(kLeader).nextContentAreaId;
    const auto          talk              = party.Enter();
    INFO(talk.errorName);
    REQUIRE(talk.succeeded);
    party.RequireRefused(talk, nextContentAreaId, refusal);
}

TEST_CASE("Pride and Duty admits a party of four to four antling workers", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond }, { kThird, false }, { kFourth, false } }, kAntlings);
    party.SyncParty({ kLeader, kSecond, kThird, kFourth });
    party.EnterParty({ kSecond, kThird, kFourth });

    CHECK(party.LeaderArea().maxPartySize == 4);
    CHECK(party.LeaderArea().participants.size() == 3);

    const std::array<std::pair<double, double>, 4> posts{ {
        { -1090.31, 18.33 },
        { -1090.50, 15.51 },
        { -1093.33, 15.70 },
        { -1093.14, 18.52 },
    } };
    const std::vector<std::uint32_t>               mobIds = BattleNpcIds(party);
    REQUIRE(mobIds.size() == posts.size());
    for (const auto& [x, z] : posts)
    {
        INFO("post " << x << ", " << z);
        CHECK(std::count_if(
                  mobIds.begin(),
                  mobIds.end(),
                  [&party, x = x, z = z](std::uint32_t actorId)
                  {
                      const bahamut::map::MobState* mob = party.Runtime().Mobs().Get(actorId);
                      return mob != nullptr && mob->hpMax == 2973 &&
                             std::abs(mob->homePosition.x - x) < 0.01 && std::abs(mob->homePosition.z - z) < 0.01;
                  }) == 1);
    }
    party.RequireOwnerRunIntact();
}

TEST_CASE("Pride and Duty refuses a party of five and an unready member", "[map][content][lua][database][party][map-runtime-content-party]")
{
    std::vector<Recruit>       recruits{ { kLeader }, { kSecond }, { kThird } };
    std::vector<std::uint32_t> members{ kLeader, kSecond, kThird };
    std::string                refusal;
    SECTION("five members")
    {
        recruits.push_back({ kFourth });
        recruits.push_back({ kFifth });
        members.push_back(kFourth);
        members.push_back(kFifth);
        refusal = "too large";
    }
    SECTION("a member in another zone")
    {
        recruits[2].zoneId = kAntlings.otherZoneId;
        refusal            = "not ready";
    }

    TrialParty party(recruits, kAntlings);
    party.SyncParty(members);
    const std::uint32_t nextContentAreaId = party.Session(kLeader).nextContentAreaId;
    const auto          talk              = party.Enter();
    INFO(talk.errorName);
    REQUIRE(talk.succeeded);
    party.RequireRefused(talk, nextContentAreaId, refusal);
}

TEST_CASE("Pride and Duty keeps the leader's run when a helper leaves", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond } }, kAntlings);
    party.SyncParty({ kLeader, kSecond });
    party.EnterParty({ kSecond });

    REQUIRE(party.GotoPost(kSecond));
    party.RequireDetached(kSecond);
    party.RequireOwnerRunIntact();
}

TEST_CASE("Pride and Duty returns the helpers when the leader disconnects", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond } }, kAntlings);
    party.SyncParty({ kLeader, kSecond });
    party.EnterParty({ kSecond });

    bahamut::ipc::SessionEnd end;
    end.sessionId                   = kLeader;
    end.worldRegistrationGeneration = party.Session(kLeader).worldRegistrationGeneration;
    REQUIRE(party.Runtime().ProcessSessionEnd(end).Succeeded());
    CHECK_FALSE(party.Session(kSecond).contentParticipation.has_value());
    party.RequirePublicAtPost(kSecond);
}

TEST_CASE("Pride and Duty credits only the leader when a helper lands the kills", "[map][content][lua][database][party][map-runtime-content-party]")
{
    const bool leaderDown = GENERATE(false, true);
    CAPTURE(leaderDown);
    TrialParty party({ { kLeader }, { kSecond } }, kAntlings);
    party.SyncParty({ kLeader, kSecond });
    party.EnterParty({ kSecond });

    // The helper holds the quest and gets its own entry notice.
    const std::uint32_t helperDirector = party.Player(kSecond).FindDirector(kAntlings.director);
    REQUIRE(helperDirector != 0);
    const auto helperNotice = party.Player(kSecond).StartEvent(helperDirector, "noticeEvent", 5);
    INFO(helperNotice.errorName);
    REQUIRE(helperNotice.succeeded);
    REQUIRE(HasDelegatedEvent(helperNotice.clientSends, "questBaseRewardSeting"));
    REQUIRE(party.Player(kSecond).UpdateEvent(helperDirector, 5).succeeded);
    CHECK(party.Player(kSecond).CoroutineWaitSignal().empty());

    const std::vector<std::uint32_t> mobIds = BattleNpcIds(party);
    REQUIRE(mobIds.size() == 4);
    party.Runtime().TickContentUpdate(party.Now());
    if (leaderDown)
    {
        REQUIRE(party.Player(kLeader).KnockOut().succeeded);
    }
    for (const std::uint32_t mobId : mobIds)
    {
        REQUIRE(party.Runtime().DamageMob(mobId, kSecond, 100000).Succeeded());
    }
    party.AwaitWin();
    CHECK_FALSE(party.Session(kLeader).IsKO());

    const std::uint32_t director = party.Player(kLeader).FindDirector(kAntlings.director);
    REQUIRE(director != 0);
    const auto notice = party.Player(kLeader).StartEvent(director, "noticeEvent", 5);
    INFO(notice.errorName);
    REQUIRE(notice.succeeded);
    REQUIRE(party.Player(kLeader).CoroutineWaitTime() == 7.0);

    const auto messages = party.Player(kLeader).AdvanceEventTime(7.0);
    INFO(messages.errorName);
    REQUIRE(messages.succeeded);
    const std::vector<std::uint16_t> textIds = GameMessageTextIds(messages.clientSends);
    CHECK(std::count(textIds.begin(), textIds.end(), kObjectivesCompleteText) == 1);
    CHECK(std::count(textIds.begin(), textIds.end(), kJournalUpdatedText) == 0);
    CHECK(party.Player(kLeader).GetCharVar(kAntlings.progVar) == 10);
    REQUIRE(party.Player(kLeader).CoroutineWaitTime() == 3.0);

    const auto finished = party.Player(kLeader).AdvanceEventTime(3.0);
    INFO(finished.errorName);
    REQUIRE(finished.succeeded);
    const std::vector<std::uint16_t> finishedTextIds = GameMessageTextIds(finished.clientSends);
    CHECK(std::count(finishedTextIds.begin(), finishedTextIds.end(), kJournalUpdatedText) == 1);
    CHECK(std::count(finishedTextIds.begin(), finishedTextIds.end(), kObjectivesCompleteText) == 0);
    CHECK(std::count(finishedTextIds.begin(), finishedTextIds.end(), kUnboundFromDutyText) == 1);
    CHECK(party.Player(kLeader).GetCharVar(kAntlings.progVar) == 20);
    CHECK(party.Player(kLeader).QuestPhase(kAntlings.questId) == 2);
    party.RequirePublicAtPost(kLeader);
    CHECK_FALSE(party.Session(kLeader).IsKO());
    party.RequirePublicAtPost(kSecond);
    CHECK_FALSE(party.Session(kSecond).contentParticipation.has_value());
    CHECK(party.Player(kSecond).GetCharVar(kAntlings.progVar) == 10);
    CHECK(party.Player(kSecond).QuestPhase(kAntlings.questId) == 1);
}

TEST_CASE("Hearing Voices admits a party of four to three guano gnats", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond }, { kThird, false }, { kFourth, false } }, kGnats);
    party.SyncParty({ kLeader, kSecond, kThird, kFourth });
    party.EnterParty({ kSecond, kThird, kFourth });

    CHECK(party.LeaderArea().maxPartySize == 4);
    CHECK(party.LeaderArea().participants.size() == 3);

    const std::array<std::pair<double, double>, 3> posts{ {
        { -843.04, -74.15 },
        { -846.04, -74.15 },
        { -844.54, -76.75 },
    } };
    const std::vector<std::uint32_t>               mobIds = BattleNpcIds(party);
    REQUIRE(mobIds.size() == posts.size());
    for (const auto& [x, z] : posts)
    {
        INFO("post " << x << ", " << z);
        CHECK(std::count_if(
                  mobIds.begin(),
                  mobIds.end(),
                  [&party, x = x, z = z](std::uint32_t actorId)
                  {
                      const bahamut::map::MobState* mob = party.Runtime().Mobs().Get(actorId);
                      return mob != nullptr && mob->hpMax == 4050 && mob->level == 34 &&
                             mob->spellListId == 96 && mob->skillListId == 96 &&
                             std::abs(mob->homePosition.x - x) < 0.01 && std::abs(mob->homePosition.z - z) < 0.01;
                  }) == 1);
    }
    party.RequireOwnerRunIntact();
}

TEST_CASE("Hearing Voices refuses a party of five", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond }, { kThird }, { kFourth }, { kFifth } }, kGnats);
    party.SyncParty({ kLeader, kSecond, kThird, kFourth, kFifth });
    const std::uint32_t nextContentAreaId = party.Session(kLeader).nextContentAreaId;
    const auto          talk              = party.Enter();
    INFO(talk.errorName);
    REQUIRE(talk.succeeded);
    party.RequireRefused(talk, nextContentAreaId, "too large");
}

TEST_CASE("Hearing Voices credits only the leader when a helper lands the kills", "[map][content][lua][database][party][map-runtime-content-party]")
{
    const bool leaderDown = GENERATE(false, true);
    CAPTURE(leaderDown);
    TrialParty party({ { kLeader }, { kSecond } }, kGnats);
    party.SyncParty({ kLeader, kSecond });
    party.EnterParty({ kSecond });

    const std::uint32_t helperDirector = party.Player(kSecond).FindDirector(kGnats.director);
    REQUIRE(helperDirector != 0);
    const auto helperNotice = party.Player(kSecond).StartEvent(helperDirector, "noticeEvent", 5);
    INFO(helperNotice.errorName);
    REQUIRE(helperNotice.succeeded);
    REQUIRE(party.Player(kSecond).UpdateEvent(helperDirector, 5).succeeded);
    CHECK(party.Player(kSecond).CoroutineWaitSignal().empty());

    const std::vector<std::uint32_t> mobIds = BattleNpcIds(party);
    REQUIRE(mobIds.size() == 3);
    party.Runtime().TickContentUpdate(party.Now());
    if (leaderDown)
    {
        REQUIRE(party.Player(kLeader).KnockOut().succeeded);
    }
    for (const std::uint32_t mobId : mobIds)
    {
        REQUIRE(party.Runtime().DamageMob(mobId, kSecond, 100000).Succeeded());
    }
    party.AwaitWin();
    CHECK_FALSE(party.Session(kLeader).IsKO());

    REQUIRE(party.Player(kLeader).CoroutineWaitTime() == 5.0);
    REQUIRE(party.Player(kLeader).AdvanceEventTime(5.0).succeeded);
    const std::uint32_t director = party.Player(kLeader).FindDirector(kGnats.director);
    REQUIRE(director != 0);
    const auto scene = party.Player(kLeader).StartEvent(director, "noticeEvent", 5);
    INFO(scene.errorName);
    REQUIRE(scene.succeeded);
    REQUIRE(HasDelegatedEvent(scene.clientSends, "processEvent010"));
    const auto finished = party.Player(kLeader).UpdateEvent(director, 5);
    INFO(finished.errorName);
    REQUIRE(finished.succeeded);

    CHECK(party.Player(kLeader).GetCharVar(kGnats.progVar) == 10);
    CHECK(party.Player(kLeader).QuestPhase(kGnats.questId) == 1);
    party.RequirePublicAtPost(kLeader);
    CHECK_FALSE(party.Session(kLeader).IsKO());
    party.RequirePublicAtPost(kSecond);
    CHECK(party.Player(kSecond).GetCharVar(kGnats.progVar) == 0);
    CHECK(party.Player(kSecond).QuestPhase(kGnats.questId) == 0);
}

TEST_CASE("Paladin's Pledge admits a party of four to its four enemies", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond }, { kThird, false }, { kFourth, false } }, kWanderers);
    party.SyncParty({ kLeader, kSecond, kThird, kFourth });
    party.EnterParty({ kSecond, kThird, kFourth });

    CHECK(party.LeaderArea().maxPartySize == 4);
    CHECK(party.LeaderArea().participants.size() == 3);

    // Mage, wisp, soldier, bogy: post, hp and level.
    struct Enemy
    {
        double        x;
        double        z;
        std::uint32_t hp;
        std::uint16_t level;
        std::uint32_t classId;
    };

    const std::array<Enemy, 4>       enemies{ {
        { -1791.00, -8.98, 3830, 34, 2201808 },
        { -1783.20, 1.92, 2700, 32, 2209905 },
        { -1826.30, -5.18, 3830, 34, 2201807 },
        { -1822.60, 10.92, 2700, 32, 2204318 },
    } };
    const std::vector<std::uint32_t> mobIds = BattleNpcIds(party);
    REQUIRE(mobIds.size() == enemies.size());
    for (const Enemy& enemy : enemies)
    {
        INFO("class " << enemy.classId);
        CHECK(std::count_if(
                  mobIds.begin(),
                  mobIds.end(),
                  [&party, &enemy](std::uint32_t actorId)
                  {
                      const bahamut::map::MobState* mob = party.Runtime().Mobs().Get(actorId);
                      return mob != nullptr && mob->classId == enemy.classId && mob->hpMax == enemy.hp &&
                             mob->level == enemy.level && std::abs(mob->homePosition.x - enemy.x) < 0.01 &&
                             std::abs(mob->homePosition.z - enemy.z) < 0.01;
                  }) == 1);
    }
    party.RequireOwnerRunIntact();
}

TEST_CASE("Paladin's Pledge refuses a party of five and an unready member", "[map][content][lua][database][party][map-runtime-content-party]")
{
    std::vector<Recruit>       recruits{ { kLeader }, { kSecond }, { kThird } };
    std::vector<std::uint32_t> members{ kLeader, kSecond, kThird };
    std::string                refusal;
    SECTION("five members")
    {
        recruits.push_back({ kFourth });
        recruits.push_back({ kFifth });
        members.push_back(kFourth);
        members.push_back(kFifth);
        refusal = "too large";
    }
    SECTION("a member in another zone")
    {
        recruits[2].zoneId = kWanderers.otherZoneId;
        refusal            = "not ready";
    }

    TrialParty party(recruits, kWanderers);
    party.SyncParty(members);
    const std::uint32_t nextContentAreaId = party.Session(kLeader).nextContentAreaId;
    const auto          talk              = party.Enter();
    INFO(talk.errorName);
    REQUIRE(talk.succeeded);
    party.RequireRefused(talk, nextContentAreaId, refusal);
}

TEST_CASE("Paladin's Pledge raises a fallen leader and credits no helper", "[map][content][lua][database][party][map-runtime-content-party]")
{
    constexpr std::uint32_t kCrystal         = 11000558;
    constexpr std::uint16_t kUnboundFromDuty = 50012;
    constexpr std::uint16_t kObtainItem      = 25246;

    TrialParty party({ { kLeader }, { kSecond } }, kWanderers);
    party.SyncParty({ kLeader, kSecond });
    party.EnterParty({ kSecond });

    const std::uint32_t helperDirector = party.Player(kSecond).FindDirector(kWanderers.director);
    REQUIRE(helperDirector != 0);
    REQUIRE(party.Player(kSecond).StartEvent(helperDirector, "noticeEvent", 5).succeeded);
    REQUIRE(party.Player(kSecond).UpdateEvent(helperDirector, 5).succeeded);
    CHECK(party.Player(kSecond).CoroutineWaitSignal().empty());

    const auto crystals = [&party](std::uint32_t sessionId)
    {
        std::uint32_t amount = 0;
        for (const auto& package : party.Session(sessionId).character->itemPackages)
        {
            if (package.packageId != bahamut::map::kCharacterItemPackageKeyItems)
            {
                continue;
            }
            for (const auto& item : package.items)
            {
                amount += item.itemId == kCrystal ? item.quantity : 0;
            }
        }
        return amount;
    };
    std::vector<std::uint16_t> leaderTexts;
    std::vector<std::uint16_t> helperTexts;
    // A step's sends can address either member, and the helper also has a pending queue.
    const auto record = [&party, &leaderTexts, &helperTexts](const std::vector<bahamut::test::ClientSendView>& sends)
    {
        for (const auto& send : sends)
        {
            const std::vector<std::uint16_t> textIds = GameMessageTextIds({ send });
            auto&                            texts   = send.targetId == kSecond ? helperTexts : leaderTexts;
            texts.insert(texts.end(), textIds.begin(), textIds.end());
        }
        const std::vector<std::uint16_t> pending = GameMessageTextIds(party.Player(kSecond).DrainPendingSessionSends().clientSends);
        helperTexts.insert(helperTexts.end(), pending.begin(), pending.end());
    };
    const auto dead = [&party]()
    {
        const auto state = party.Session(kLeader).character->actorState;
        return state == bahamut::protocol::map::kSetActorStateDead || state == bahamut::protocol::map::kSetActorStateDead2;
    };

    const std::vector<std::uint32_t> mobIds = BattleNpcIds(party);
    REQUIRE(mobIds.size() == 4);
    static_cast<void>(party.Player(kLeader).DrainPendingSessionSends());
    party.Runtime().TickContentUpdate(party.Now());
    REQUIRE(party.Player(kLeader).KnockOut().succeeded);
    party.Runtime().TickContentUpdate(party.Now());
    REQUIRE(dead());
    for (const std::uint32_t mobId : mobIds)
    {
        REQUIRE(party.Runtime().DamageMob(mobId, kSecond, 100000).Succeeded());
    }
    party.Runtime().TickContentUpdate(party.Now());
    CHECK_FALSE(dead());
    for (int tick = 0; tick < 12 && party.Player(kLeader).CoroutineWaitSignal() == kWanderers.winSignal; ++tick)
    {
        party.Runtime().TickContentUpdate(party.Now());
    }
    record(party.Player(kLeader).DrainPendingSessionSends().clientSends);
    REQUIRE(party.Player(kLeader).CoroutineWaitSignal().empty());
    REQUIRE(party.Player(kLeader).CoroutineWaitTime() == 8.0);

    const auto completed = party.Player(kLeader).AdvanceEventTime(8.0);
    INFO(completed.errorName);
    REQUIRE(completed.succeeded);
    record(completed.clientSends);
    REQUIRE(party.Player(kLeader).CoroutineWaitTime() == 4.0);

    const auto kicked = party.Player(kLeader).AdvanceEventTime(4.0);
    INFO(kicked.errorName);
    REQUIRE(kicked.succeeded);
    record(kicked.clientSends);
    const std::uint32_t director = party.Player(kLeader).FindDirector(kWanderers.director);
    REQUIRE(director != 0);
    const auto scene = party.Player(kLeader).StartEvent(director, "noticeEvent", 5);
    INFO(scene.errorName);
    REQUIRE(scene.succeeded);
    REQUIRE(HasDelegatedEvent(scene.clientSends, "processEvent010"));
    record(scene.clientSends);
    CHECK(party.Player(kLeader).GetCharVar(kWanderers.progVar) == 10);

    const auto finished = party.Player(kLeader).UpdateEvent(director, 5);
    INFO(finished.errorName);
    REQUIRE(finished.succeeded);
    record(finished.clientSends);
    const std::vector<std::uint16_t> finishedTexts = GameMessageTextIds(finished.clientSends);
    CHECK(std::count(finishedTexts.begin(), finishedTexts.end(), kJournalUpdatedText) == 1);
    CHECK(std::count(finishedTexts.begin(), finishedTexts.end(), kUnboundFromDuty) == 1);
    CHECK_FALSE(helperTexts.empty());
    for (const std::uint16_t textId : { kObtainItem, kObjectivesCompleteText })
    {
        CAPTURE(textId);
        CHECK(std::count(leaderTexts.begin(), leaderTexts.end(), textId) == 1);
        CHECK(std::count(helperTexts.begin(), helperTexts.end(), textId) == 0);
    }
    CHECK(party.Player(kLeader).GetCharVar(kWanderers.progVar) == 20);
    CHECK(party.Player(kLeader).QuestPhase(kWanderers.questId) == 2);
    CHECK(crystals(kLeader) == 1);
    party.RequirePublicAtPost(kLeader);
    party.RequirePublicAtPost(kSecond);
    CHECK_FALSE(party.Session(kSecond).contentParticipation.has_value());
    CHECK(party.Player(kSecond).GetCharVar(kWanderers.progVar) == 10);
    CHECK(party.Player(kSecond).QuestPhase(kWanderers.questId) == 1);
    CHECK(crystals(kSecond) == 0);
}

TEST_CASE("A Song of Bards and Bowmen admits a party of four to four shirrers", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond }, { kThird, false }, { kFourth, false } }, kShirrers);
    party.SyncParty({ kLeader, kSecond, kThird, kFourth });
    party.EnterParty({ kSecond, kThird, kFourth });

    CHECK(party.LeaderArea().maxPartySize == 4);
    CHECK(party.LeaderArea().participants.size() == 3);

    const std::array<std::pair<double, double>, 4> posts{ {
        { 1549.81, 1010.26 },
        { 1552.81, 1010.26 },
        { 1549.81, 1013.26 },
        { 1552.81, 1013.26 },
    } };
    const std::vector<std::uint32_t>               mobIds = BattleNpcIds(party);
    REQUIRE(mobIds.size() == posts.size());
    for (const auto& [x, z] : posts)
    {
        INFO("post " << x << ", " << z);
        CHECK(std::count_if(
                  mobIds.begin(),
                  mobIds.end(),
                  [&party, x = x, z = z](std::uint32_t actorId)
                  {
                      const bahamut::map::MobState* mob = party.Runtime().Mobs().Get(actorId);
                      return mob != nullptr && mob->hpMax == 2973 &&
                             std::abs(mob->homePosition.x - x) < 0.01 && std::abs(mob->homePosition.z - z) < 0.01;
                  }) == 1);
    }
    party.RequireOwnerRunIntact();
}

TEST_CASE("A Song of Bards and Bowmen refuses a party of five", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ { kLeader }, { kSecond }, { kThird }, { kFourth }, { kFifth } }, kShirrers);
    party.SyncParty({ kLeader, kSecond, kThird, kFourth, kFifth });
    const std::uint32_t nextContentAreaId = party.Session(kLeader).nextContentAreaId;
    const auto          talk              = party.Enter();
    INFO(talk.errorName);
    REQUIRE(talk.succeeded);
    party.RequireRefused(talk, nextContentAreaId, "too large");
}

TEST_CASE("A Song of Bards and Bowmen credits only the leader and sends each line once", "[map][content][lua][database][party][map-runtime-content-party]")
{
    const bool leaderDown = GENERATE(false, true);
    CAPTURE(leaderDown);
    TrialParty party({ { kLeader }, { kSecond } }, kShirrers);
    party.SyncParty({ kLeader, kSecond });
    party.EnterParty({ kSecond });

    const std::vector<std::uint32_t> mobIds = BattleNpcIds(party);
    REQUIRE(mobIds.size() == 4);
    party.Runtime().TickContentUpdate(party.Now());
    if (leaderDown)
    {
        REQUIRE(party.Player(kLeader).KnockOut().succeeded);
    }
    for (const std::uint32_t mobId : mobIds)
    {
        REQUIRE(party.Runtime().DamageMob(mobId, kSecond, 100000).Succeeded());
    }
    party.AwaitWin();
    CHECK_FALSE(party.Session(kLeader).IsKO());

    const std::uint32_t director = party.Player(kLeader).FindDirector(kShirrers.director);
    REQUIRE(director != 0);
    const auto notice = party.Player(kLeader).StartEvent(director, "noticeEvent", 5);
    INFO(notice.errorName);
    REQUIRE(notice.succeeded);
    REQUIRE(party.Player(kLeader).CoroutineWaitTime() == 7.0);

    const auto messages = party.Player(kLeader).AdvanceEventTime(7.0);
    INFO(messages.errorName);
    REQUIRE(messages.succeeded);
    REQUIRE(party.Player(kLeader).CoroutineWaitTime() == 3.0);
    const auto finished = party.Player(kLeader).AdvanceEventTime(3.0);
    INFO(finished.errorName);
    REQUIRE(finished.succeeded);

    // The whole win, including the slice that moves Prog, sends the objectives line once.
    std::vector<std::uint16_t>       textIds = GameMessageTextIds(messages.clientSends);
    const std::vector<std::uint16_t> last    = GameMessageTextIds(finished.clientSends);
    textIds.insert(textIds.end(), last.begin(), last.end());
    CHECK(std::count(textIds.begin(), textIds.end(), kObjectivesCompleteText) == 1);
    CHECK(std::count(textIds.begin(), textIds.end(), kJournalUpdatedText) == 1);
    CHECK(std::count(textIds.begin(), textIds.end(), kUnboundFromDutyText) == 1);

    CHECK(party.Player(kLeader).GetCharVar(kShirrers.progVar) == 30);
    CHECK(party.Player(kLeader).QuestPhase(kShirrers.questId) == 3);
    const bahamut::map::MapSession& leader = party.Session(kLeader);
    CHECK(leader.character->currentZoneId == kSouthShroud);
    CHECK_FALSE(leader.character->currentPrivateArea.has_value());
    CHECK(std::abs(leader.character->position.x - 1540.310) < 0.01);
    CHECK(std::abs(leader.character->position.z - 1006.760) < 0.01);
    CHECK_FALSE(party.Session(kLeader).IsKO());
    party.RequirePublicAtPost(kSecond);
    CHECK(party.Player(kSecond).GetCharVar(kShirrers.progVar) == 20);
    CHECK(party.Player(kSecond).QuestPhase(kShirrers.questId) == 2);
}

namespace
{

// The Monk entry needs an active Pugilist 30 who has Lancer 15.
[[nodiscard]] Recruit ImpsLeader()
{
    Recruit leader{ kLeader, true, static_cast<std::uint8_t>(bahamut::ClassId::Pug), 0, 0.0, 30 };
    leader.spareClassId     = static_cast<std::uint8_t>(bahamut::ClassId::Lnc);
    leader.spareClassLevel  = 15;
    leader.spareWeaponId    = kLancerWeaponId;
    leader.spareWeaponDurab = kLancerWeaponDurability;
    return leader;
}

[[nodiscard]] std::size_t PackageCount(TrialParty& party, std::uint16_t packageId, std::uint32_t itemId)
{
    std::size_t count = 0;
    for (const auto& package : party.Session(kLeader).character->itemPackages)
    {
        if (package.packageId != packageId)
        {
            continue;
        }
        count += static_cast<std::size_t>(std::count_if(
            package.items.begin(), package.items.end(), [itemId](const auto& item)
            {
                return item.itemId == itemId;
            }));
    }
    return count;
}

} // namespace

TEST_CASE("Brother from Another Mother admits a party of four to three imps", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ ImpsLeader(), { kSecond }, { kThird, false }, { kFourth, false } }, kImps);
    party.SyncParty({ kLeader, kSecond, kThird, kFourth });
    party.EnterParty({ kSecond, kThird, kFourth });

    CHECK(party.LeaderArea().maxPartySize == 4);
    CHECK(party.LeaderArea().participants.size() == 3);

    const std::array<std::pair<double, double>, 3> posts{ {
        { 1279.36, -149.00 },
        { 1283.36, -149.00 },
        { 1281.36, -145.50 },
    } };
    const std::vector<std::uint32_t>               mobIds = BattleNpcIds(party);
    REQUIRE(mobIds.size() == posts.size());
    for (const auto& [x, z] : posts)
    {
        INFO("post " << x << ", " << z);
        CHECK(std::count_if(
                  mobIds.begin(),
                  mobIds.end(),
                  [&party, x = x, z = z](std::uint32_t actorId)
                  {
                      const bahamut::map::MobState* mob = party.Runtime().Mobs().Get(actorId);
                      return mob != nullptr && mob->hpMax == 4050 && mob->level == 35 &&
                             mob->spellListId == 97 && mob->skillListId == 99 && mob->isCaster && mob->mp > 0 &&
                             std::abs(mob->homePosition.x - x) < 0.01 && std::abs(mob->homePosition.z - z) < 0.01;
                  }) == 1);
    }
    party.RequireOwnerRunIntact();
}

TEST_CASE("Brother from Another Mother refuses a party of five", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ ImpsLeader(), { kSecond }, { kThird }, { kFourth }, { kFifth } }, kImps);
    party.SyncParty({ kLeader, kSecond, kThird, kFourth, kFifth });
    const std::uint32_t nextContentAreaId = party.Session(kLeader).nextContentAreaId;
    const auto          talk              = party.Enter();
    INFO(talk.errorName);
    REQUIRE(talk.succeeded);
    party.RequireRefused(talk, nextContentAreaId, "too large");
}

TEST_CASE("The imps engage a helper who walks into sight", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ ImpsLeader(), { kSecond } }, kImps);
    party.SyncParty({ kLeader, kSecond });
    party.EnterParty({ kSecond });

    const std::vector<std::uint32_t> mobIds = BattleNpcIds(party);
    REQUIRE(mobIds.size() == 3);
    const auto engaged = [&party, &mobIds]
    {
        return std::count_if(mobIds.begin(), mobIds.end(), [&party](std::uint32_t mobId)
                             {
                                 const bahamut::map::MobState* mob = party.Runtime().Mobs().Get(mobId);
                                 return mob != nullptr && mob->enmity.Size() > 0U;
                             });
    };
    party.Runtime().TickContentUpdate(party.Now());
    CHECK(engaged() == 0);

    party.Session(kSecond).character->position.x = 1281.36F;
    party.Session(kSecond).character->position.z = -158.0F;
    party.Runtime().TickContentUpdate(party.Now());
    CHECK(engaged() == 3);
}

namespace
{

// Commits the transaction that inserted a completed quest, then loses its reply.
class LostSettlementReplyDatabase final : public bahamut::db::Database
{
public:
    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& sql, const std::vector<bahamut::db::BoundValue>& params) override
    {
        completionSeen_ = completionSeen_ || sql == bahamut::map::kInsertCompletedQuestStrictSql;
        auto result     = production_.Execute(sql, params);
        if (sql == "COMMIT" && completionSeen_ && !lost_)
        {
            lost_ = true;
            bahamut::db::detail::SetLastErrorNumber(2013);
            return nullptr;
        }
        return result;
    }

    std::string GetVersion() override
    {
        return production_.GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return production_.GetDriverVersion();
    }

    [[nodiscard]] bool Lost() const
    {
        return lost_;
    }

private:
    bahamut::db::Database& production_     = bahamut::db::GetDatabase();
    bool                   completionSeen_ = false;
    bool                   lost_           = false;
};

} // namespace

TEST_CASE("Brother from Another Mother returns the party when the settlement reply is lost", "[map][content][lua][database][party][map-runtime-content-party]")
{
    TrialParty party({ ImpsLeader(), { kSecond } }, kImps);
    REQUIRE(bahamut::map::SetCharacterVar(kLeader, kImps.progVar, kImps.progress, 0).Succeeded());
    party.SyncParty({ kLeader, kSecond });
    party.EnterParty({ kSecond });

    const std::vector<std::uint32_t> mobIds = BattleNpcIds(party);
    REQUIRE(mobIds.size() == 3);
    party.Runtime().TickContentUpdate(party.Now());
    for (const std::uint32_t mobId : mobIds)
    {
        REQUIRE(party.Runtime().DamageMob(mobId, kSecond, 100000).Succeeded());
    }
    party.AwaitWin();

    REQUIRE(party.Player(kLeader).AdvanceEventTime(5.0).succeeded);
    const std::uint32_t director = party.Player(kLeader).FindDirector(kImps.director);
    REQUIRE(director != 0);
    REQUIRE(party.Player(kLeader).StartEvent(director, "noticeEvent", 5).succeeded);
    REQUIRE(party.Player(kLeader).UpdateEvent(director, 5).succeeded);
    REQUIRE(party.Player(kLeader).UpdateEvent(director, 5).succeeded);

    LostSettlementReplyDatabase                 faults;
    bahamut::db::testing::ScopedDatabaseInstall install(&faults);
    CHECK_FALSE(party.Player(kLeader).UpdateEvent(director, 5).succeeded);
    REQUIRE(faults.Lost());

    for (int tick = 0; tick < 70; ++tick)
    {
        party.Runtime().TickContentUpdate(party.Now());
    }
    CHECK_FALSE(party.Session(kLeader).character->currentPrivateArea.has_value());
    CHECK_FALSE(party.Session(kSecond).character->currentPrivateArea.has_value());
}

TEST_CASE("Brother from Another Mother pays only the leader when a helper lands the kills", "[map][content][lua][database][party][map-runtime-content-party]")
{
    // A seeded variable alone is not saved progress, so settlement refuses it.
    const bool saved = GENERATE(true, false);
    CAPTURE(saved);

    TrialParty party({ ImpsLeader(), { kSecond } }, kImps);
    REQUIRE(bahamut::map::SetCharacterVar(kLeader, kImps.progVar, saved ? kImps.progress : 0, 0).Succeeded());
    party.SyncParty({ kLeader, kSecond });
    party.EnterParty({ kSecond });

    const std::uint32_t helperDirector = party.Player(kSecond).FindDirector(kImps.director);
    REQUIRE(helperDirector != 0);
    const auto helperNotice = party.Player(kSecond).StartEvent(helperDirector, "noticeEvent", 5);
    INFO(helperNotice.errorName);
    REQUIRE(helperNotice.succeeded);
    REQUIRE(party.Player(kSecond).UpdateEvent(helperDirector, 5).succeeded);
    CHECK(party.Player(kSecond).CoroutineWaitSignal().empty());

    const std::vector<std::uint32_t> mobIds = BattleNpcIds(party);
    REQUIRE(mobIds.size() == 3);
    party.Runtime().TickContentUpdate(party.Now());
    for (const std::uint32_t mobId : mobIds)
    {
        REQUIRE(party.Runtime().DamageMob(mobId, kSecond, 100000).Succeeded());
    }
    party.AwaitWin();

    REQUIRE(party.Player(kLeader).CoroutineWaitTime() == 5.0);
    REQUIRE(party.Player(kLeader).AdvanceEventTime(5.0).succeeded);
    const std::uint32_t director = party.Player(kLeader).FindDirector(kImps.director);
    REQUIRE(director != 0);
    const auto scene = party.Player(kLeader).StartEvent(director, "noticeEvent", 5);
    INFO(scene.errorName);
    REQUIRE(scene.succeeded);
    REQUIRE(HasDelegatedEvent(scene.clientSends, "processEvent010"));
    const auto second = party.Player(kLeader).UpdateEvent(director, 5);
    REQUIRE(second.succeeded);
    REQUIRE(HasDelegatedEvent(second.clientSends, "processEvent010_2_system"));
    const auto third = party.Player(kLeader).UpdateEvent(director, 5);
    REQUIRE(third.succeeded);
    REQUIRE(HasDelegatedEvent(third.clientSends, "processEvent010_3_system"));
    const auto finished = party.Player(kLeader).UpdateEvent(director, 5);
    INFO(finished.errorName);
    INFO(DescribeSends(finished.clientSends));
    const auto& completed = party.Session(kLeader).character->completedQuests;
    CHECK((std::find(completed.begin(), completed.end(), kImps.questId) != completed.end()) == saved);
    CHECK(PackageCount(party, bahamut::map::kCharacterItemPackageNormal, 3020410) == (saved ? 1U : 0U));
    CHECK(PackageCount(party, bahamut::map::kCharacterItemPackageKeyItems, 2000202) == 1U);
    if (!saved)
    {
        // The refusal drops the teardown, so the duty's win deadline returns the players.
        CHECK_FALSE(finished.succeeded);
        CHECK(party.Session(kLeader).currentEventOwner == 0);
        for (int tick = 0; tick < 70; ++tick)
        {
            party.Runtime().TickContentUpdate(party.Now());
        }
        CHECK_FALSE(party.Session(kLeader).character->currentPrivateArea.has_value());
        CHECK(party.Player(kLeader).GetCharVar(kImps.progVar) == 10);
        return;
    }
    REQUIRE(finished.succeeded);
    const std::vector<std::uint16_t> textIds = GameMessageTextIds(finished.clientSends);
    CHECK(std::count(textIds.begin(), textIds.end(), kUnboundFromDutyText) == 1);
    party.RequirePublicAtPost(kLeader);
    party.RequirePublicAtPost(kSecond);
    CHECK(party.Player(kSecond).GetCharVar(kImps.progVar) == 10);
    CHECK(party.Player(kSecond).QuestPhase(kImps.questId) == 1);
}
