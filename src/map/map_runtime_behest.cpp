#include "map_runtime.h"

#include "actor/achievement_data.h"
#include "actor/character_persistence.h"
#include "actor/script/script_actor_init_params.h"
#include "actor/script/script_actor_spawn.h"
#include "actor/status_effect.h"
#include "actor/system_actor_spawn.h"
#include "data/enums/status_effect.h"
#include "hash/murmur2.h"
#include "map_runtime_internal.h"
#include "map_runtime_movement.h"
#include "map_runtime_social.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/c2s/0x00cd_set_target.h"
#include "protocol/game/s2c/0x00cb_remove_actor.h"
#include "protocol/game/s2c/0x0193_set_control_state.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace bahamut::map
{

using runtime_detail::AppendDirectorProjectionPackets;
using runtime_detail::BuildContentSpawnInitReturnParams;
using runtime_detail::ContentSpawnAppearanceFor;
using runtime_detail::ContentSpawnEventConditions;
using runtime_detail::FindGuildleveContentActorSpawnMetadata;
using runtime_detail::kActorNumberMask;

namespace
{

// Site anchors use the public warden.
constexpr double kBehestAdmissionRadius = 50.0;

constexpr std::string_view kBehestOnWaveCleared = "onWaveCleared";

// A script error must not flood the area. No authored stage holds more spawn points.
constexpr std::size_t kBehestMaxWaveTargets = 16;

// Marks a warden handler running inside a Lua coroutine for its scope.
class BehestWardenHandlerScope
{
public:
    explicit BehestWardenHandlerScope(bool& flag)
    : flag_(flag)
    , previous_(flag)
    {
        flag_ = true;
    }

    ~BehestWardenHandlerScope()
    {
        flag_ = previous_;
    }

    BehestWardenHandlerScope(const BehestWardenHandlerScope&)            = delete;
    BehestWardenHandlerScope& operator=(const BehestWardenHandlerScope&) = delete;

private:
    bool& flag_;
    bool  previous_;
};

struct BehestBinding
{
    std::uint32_t                 actorClassId;
    std::uint32_t                 placeNameId;
    std::uint32_t                 returnAetheryteId;
    std::uint8_t                  level;
    std::uint32_t                 achievementId;
    bool                          wideMarker;
    std::array<std::uint32_t, 16> targets;
};

// Camp aetheryte IDs also fill the unknown RequestDirector.requestId key. Join A2-A5 producers/ranges
// remain unknown. xivl-client-scripts:docs/request-warden-event-contract.md, Incoming argument
// boundary. Camp achievements: xivl-client-data:manifests/tables.json xtx_achievement.csv rows
// 1066-1088, col 9; Tam-Tara has none. Halatali alone uses the wide objective circle.
constexpr BehestBinding kBehestBindings[] = {
    { 1500013, 1005, 1280002, 5, 1066, false, { 3205702, 3203901, 3205601, 3206201, 3205602, 3204102, 3202701, 3202601, 3205401 } },
    { 1500018, 1015, 1280007, 35, 1067, false, { 3200902, 3200601, 3205306, 3205101, 3205001, 3202305, 3207603, 3204007, 3200302, 3202003, 3205507, 3202604, 3204601 } },
    { 1500014, 1006, 1280003, 15, 1068, false, { 3205304, 3202001, 3203903, 3202703, 3203902, 3200502, 3202603, 3206004, 3205803, 3202304, 3206601 } },
    { 1500015, 1007, 1280004, 45, 1069, false, { 3202705, 3202605, 3201412, 3201602, 3201701, 3206012, 3205102, 3203101, 3205404, 3205402 } },
    { 1500016, 1008, 1280005, 25, 1070, false, { 3206601, 3202301, 3201601, 3204601, 3200401, 3204701, 3204801, 3205001, 3202305 } },
    { 1500021, 1113, 1280020, 35, 1071, false, { 3205101, 3205001, 3202305, 3204007, 3200302, 3204202, 3202003, 3202604, 3204601, 3204503, 3207603, 3201301 } },
    { 1500017, 1009, 1280006, 45, 1072, false, { 3201602, 3201701, 3200602, 3202302, 3205509, 3201412, 3203101, 3205705, 3200702 } },
    { 1500034, 2012, 1280062, 5, 1074, false, { 3205901, 3205601, 3205702, 3205801, 3205301, 3206202, 3205501, 3205902, 3202601, 3205704, 3205302, 3202702 } },
    { 1500043, 2113, 1280083, 10, 0, false, {} },
    { 1500039, 2020, 1280067, 35, 1075, false, { 3204013, 3204007, 3202604, 3205101, 3200104, 3205507, 3201501, 3201701, 3201302, 3202605 } },
    { 1500035, 2013, 1280063, 45, 1076, false, { 3204207, 3204203, 3200504, 3205002, 3200701, 3202706, 3210001, 3203101, 3205706, 3204902 } },
    { 1500036, 2014, 1280064, 15, 1077, false, { 3200501, 3204501, 3204202, 3205303, 3202603, 3200502, 3201402, 3205803, 3203903, 3207604, 3200301, 3200105, 3207601 } },
    { 1500040, 2028, 1280073, 45, 1078, false, { 3200107, 3200602, 3204207, 3204203, 3207606, 3200504, 3205002, 3200303, 3200701, 3203101 } },
    { 1500042, 2101, 1280082, 35, 1079, false, { 3200104, 3205507, 3204104, 3201501, 3201701, 3204902, 3201302, 3202605, 3204015, 3202706 } },
    { 1500038, 2016, 1280066, 25, 1080, false, { 3204013, 3204007, 3200302, 3205101, 3206007, 3200601, 3202305, 3202301, 3200902, 3201403, 3207604, 3200401 } },
    { 1500023, 3006, 1280032, 5, 1082, false, { 3205702, 3204008, 3203901, 3205601, 3206202, 3205307, 3202101, 3206201, 3205501, 3205308, 3202102 } },
    { 1500031, 3101, 1280052, 35, 1083, false, { 3200106, 3203001, 3200104, 3205507, 3200107, 3202605, 3204802 } },
    { 1500024, 3007, 1280033, 15, 1084, false, { 3204009, 3205704, 3205304, 3202001, 3200901, 3202603, 3209901, 3203903 } },
    { 1500028, 3015, 1280039, 45, 1085, true, { 3202302, 3202004, 3200602, 3200701, 3201413, 3205706, 3203101 } },
    { 1500025, 3008, 1280034, 25, 1086, false, { 3200601, 3202003, 3204801, 3205606, 3202305, 3204601, 3201601, 3200401, 3200503, 3205001, 3202301, 3202105 } },
    { 1500029, 3019, 1280042, 35, 1087, false, { 3209902, 3200106, 3207603, 3202604, 3204601, 3200104, 3205507, 3200107 } },
    { 1500027, 3010, 1280036, 45, 1088, false, { 3205607, 3201602, 3200602, 3202605, 3201701, 3201413, 3205706, 3202004, 3203101 } },
};

bool sameParticipant(const BehestParticipant& participant, const MapSession& session)
{
    return participant.sessionId == session.sessionId &&
           participant.generation == session.registrationGeneration &&
           participant.worldGeneration == session.worldRegistrationGeneration;
}

std::vector<BehestParticipant>::iterator findParticipant(std::vector<BehestParticipant>& roster, const MapSession& session)
{
    return std::find_if(roster.begin(), roster.end(), [&](const auto& member)
                        {
                            return sameParticipant(member, session);
                        });
}

constexpr std::uint32_t kBehestCampThreshold = 10;

// Each completion counts toward the total-Behest tiers and, at ten, the camp's own achievement.
// xivl-client-data:manifests/tables.json xtx_achievement.csv rows 1032-1038 and 1066-1088, col 9.
std::vector<AchievementProgressChange> behestAchievementChanges(const std::uint32_t campAchievementId)
{
    constexpr std::array<std::uint32_t, 7> thresholds{ 10, 50, 100, 500, 1000, 5000, 10000 };
    std::vector<AchievementProgressChange> changes;
    for (std::size_t index = 0; index < thresholds.size(); ++index)
    {
        changes.push_back({ 1032U + static_cast<std::uint32_t>(index), 1, 0, thresholds[index], true });
    }
    if (campAchievementId != 0)
    {
        changes.push_back({ campAchievementId, 1, 0, kBehestCampThreshold, true });
    }
    return changes;
}

// Region metas over their camps' achievements. xtx_achievement.csv rows 1065, 1073, 1081, 1089
// and 1090, col 9: one Behest at every camp, ten at every camp of a region, then of all three.
struct BehestRegionMeta
{
    std::uint32_t achievementId;
    std::uint32_t firstCamp;
    std::uint32_t lastCamp;
};

constexpr std::array<BehestRegionMeta, 3> kBehestRegionMetas{ { { 1073, 1066, 1072 }, { 1081, 1074, 1080 }, { 1089, 1082, 1088 } } };

// The metas' progress from the saved camp rows, or nothing when a read failed.
std::optional<std::vector<AchievementProgressChange>> behestMetaChanges(const std::uint32_t characterId)
{
    // A completed camp counts even when its row keeps no progress.
    const auto completed = GetCompletedAchievementIds(characterId);
    if (!completed)
    {
        return std::nullopt;
    }
    std::vector<AchievementProgressChange> changes;
    std::uint32_t                          camps   = 0;
    std::uint32_t                          visited = 0;
    std::uint32_t                          served  = 0;
    for (const auto& meta : kBehestRegionMetas)
    {
        std::uint32_t regionServed = 0;
        for (auto campId = meta.firstCamp; campId <= meta.lastCamp; ++campId)
        {
            const auto read = GetAchievementProgress(characterId, campId);
            if (!read.Succeeded())
            {
                return std::nullopt;
            }
            const bool done = std::find(completed->begin(), completed->end(), campId) != completed->end();
            visited += done || read.progress->progress >= 1 ? 1U : 0U;
            regionServed += done || read.progress->progress >= kBehestCampThreshold ? 1U : 0U;
        }
        const auto regionCamps = meta.lastCamp - meta.firstCamp + 1;
        changes.push_back({ meta.achievementId, regionServed, 0, regionCamps, false });
        camps += regionCamps;
        served += regionServed;
    }
    changes.push_back({ 1065, visited, 0, camps, false });
    changes.push_back({ 1090, served, 0, camps, false });
    return changes;
}

// Holds the warp point's position as the reach origin for one handler call.
class BehestWarpOriginScope
{
public:
    BehestWarpOriginScope(std::optional<CharacterPosition>& origin, const std::optional<CharacterPosition>& at)
    : origin_(origin)
    {
        origin_ = at;
    }

    ~BehestWarpOriginScope()
    {
        origin_.reset();
    }

    BehestWarpOriginScope(const BehestWarpOriginScope&)            = delete;
    BehestWarpOriginScope& operator=(const BehestWarpOriginScope&) = delete;

private:
    std::optional<CharacterPosition>& origin_;
};

const lua::LuaHandleTable* tableField(const lua::LuaHandleTable& table, const std::string& key)
{
    const auto found = table.fields.find(key);
    return found == table.fields.end() ? nullptr : found->second.AsTable();
}

std::optional<double> numberField(const lua::LuaHandleTable& table, const std::string& key)
{
    const auto  found  = table.fields.find(key);
    const auto* number = found == table.fields.end() ? nullptr : std::get_if<double>(&found->second.value);
    return number && std::isfinite(*number) ? std::optional<double>(*number) : std::nullopt;
}

std::optional<CharacterPosition> positionField(const lua::LuaHandleTable& table)
{
    const auto x = numberField(table, "x");
    const auto y = numberField(table, "y");
    const auto z = numberField(table, "z");
    if (!x || !y || !z)
    {
        return std::nullopt;
    }
    CharacterPosition position;
    position.x = *x;
    position.y = *y;
    position.z = *z;
    return position;
}

std::optional<std::uint64_t> unsignedArgument(const lua::LuaHandleValue& value)
{
    const auto* number = std::get_if<double>(&value.value);
    if (!number || !std::isfinite(*number) || *number < 0 ||
        *number > 9007199254740991.0 || std::floor(*number) != *number)
    {
        return std::nullopt;
    }
    return static_cast<std::uint64_t>(*number);
}

} // namespace

bool MapRuntime::BehestEntrantReady(const MapSession& session, const BehestSite& site) const
{
    // A KO keeps the roster place. Admission and the claim check KO themselves.
    // A trust never joins a behest.
    if (!session.character || session.isClientless || !session.zoneInComplete ||
        session.character->currentZoneId != site.zoneId || session.character->currentPrivateArea ||
        session.character->currentContentInstanceId || session.contentParticipation ||
        (session.currentContentGroupId && session.currentContentGroupId != site.contentGroupId) || session.synthesisTransaction || session.activeTradeTransaction ||
        (session.currentParty && session.currentParty->isLocalContentBoundary))
    {
        return false;
    }
    if (!IsCombatDisciplineClass(session.character->parameters.mainSkill))
    {
        return false;
    }
    return std::none_of(session.contentAreas.begin(), session.contentAreas.end(), [](const auto& area)
                        {
                            return !area.isFinished && !area.publicEvent;
                        });
}

BehestVisit MapRuntime::VisitBehest(const std::uint32_t sessionId, const std::uint32_t wardenActorId, const std::uint64_t nowSeconds, const bool leadEvent)
{
    auto*       session = sessions_.GetSession(sessionId);
    const auto* warden  = scriptActorLookup_ ? scriptActorLookup_->FindByActorId(wardenActorId) : nullptr;
    if (!session || !session->character || !warden ||
        warden->spawn.className != "PopulaceRequestWarden" || !warden->spawn.privateAreaName.empty() ||
        warden->spawn.zoneId != session->character->currentZoneId)
    {
        return {};
    }
    const auto&  origin = behestWarpOrigin_ ? *behestWarpOrigin_ : warden->spawn.position;
    const double dx     = session->character->position.x - origin.x;
    const double dz     = session->character->position.z - origin.z;
    if (dx * dx + dz * dz > kBehestAdmissionRadius * kBehestAdmissionRadius)
    {
        return {};
    }
    const auto binding = std::find_if(std::begin(kBehestBindings), std::end(kBehestBindings), [&](const auto& row)
                                      {
                                          return row.actorClassId == warden->spawn.actorClassId;
                                      });
    if (binding == std::end(kBehestBindings))
    {
        return {};
    }
    auto [found, inserted] = behestSites_.try_emplace(wardenActorId);
    if (inserted)
    {
        found->second.wardenActorId     = wardenActorId;
        found->second.wardenClassId     = binding->actorClassId;
        found->second.zoneId            = warden->spawn.zoneId;
        found->second.position          = warden->spawn.position;
        found->second.placeNameId       = binding->placeNameId;
        found->second.returnAetheryteId = binding->returnAetheryteId;
        found->second.recommendedLevel  = binding->level;
        found->second.achievementId     = binding->achievementId;
        found->second.wideMarker        = binding->wideMarker;
        found->second.requestTargets    = binding->targets;
    }
    TickBehests(nowSeconds);
    // A participant of last cycle's encounter still running here talks about that encounter.
    const auto  run         = std::find_if(previousBehests_.begin(), previousBehests_.end(), [&](auto& entry)
                                           {
                                      return entry.wardenActorId == wardenActorId && findParticipant(entry.participants, *session) != entry.participants.end();
                                           });
    const bool  previous    = run != previousBehests_.end();
    auto&       site        = previous ? *run : found->second;
    const auto  participant = findParticipant(site.participants, *session);
    BehestVisit visit;
    visit.valid             = true;
    visit.placeNameId       = site.placeNameId;
    visit.returnAetheryteId = site.returnAetheryteId;
    visit.wardenClassId     = site.wardenClassId;
    visit.siteLevel         = site.recommendedLevel;
    // Join A4 and the admission floor are four levels under the full-party enemy cap,
    // the recommended level plus nine, capped at level 50.
    visit.recommendedLevel  = static_cast<std::uint8_t>(std::min(50, site.recommendedLevel + 9) - 4);
    visit.level             = session->character->parameters.mainSkillLevel;
    visit.phase             = site.phase;
    visit.cycle             = site.cycle;
    visit.secondsRemaining  = site.deadline > nowSeconds ? site.deadline - nowSeconds : 0;
    visit.participants      = static_cast<std::uint32_t>(site.participants.size());
    visit.startParticipants = site.startParticipants;
    visit.clearSeconds      = site.clearSeconds;
    visit.uncleared         = site.unclearedCycles;
    visit.registered        = participant != site.participants.end();
    visit.earlyRegistered   = findParticipant(site.earlyParticipants, *session) != site.earlyParticipants.end();
    // Sign-up for the next cycle opens five minutes before it, once this cycle's entry has closed.
    const auto nextCycle = site.cycle + kBehestCycleSeconds;
    visit.early          = !previous && site.phase != BehestPhase::Entry && nowSeconds + kBehestEarlySignupSeconds >= nextCycle;
    visit.nextRemaining  = visit.early ? nextCycle + kBehestEntrySeconds - nowSeconds : 0;
    visit.cooldown       = session->character->timers.GetValue(CharacterTimerSlot::Behests) > nowSeconds;
    const auto& roster   = visit.early ? site.earlyParticipants : site.participants;
    visit.full           = roster.size() >= kBehestMaxParticipants;
    visit.eligible       = (site.phase == BehestPhase::Entry ? !visit.registered : visit.early) && !visit.earlyRegistered &&
                           !visit.full && !visit.cooldown && !session->IsKO() && visit.level >= visit.recommendedLevel &&
                           BehestEntrantReady(*session, site);
    visit.reward         = site.phase == BehestPhase::Reward && visit.registered &&
                           !participant->claimed && !participant->rewardHeld && BehestContributed(site, *session);
    PublishBehestTimers(*session, nowSeconds, leadEvent);
    return visit;
}

void MapRuntime::SetBehestClock(std::function<std::uint64_t()> clock)
{
    behestClock_ = std::move(clock);
}

void MapRuntime::PublishBehestTimers(MapSession& session, const std::uint64_t nowSeconds, const bool leadEvent)
{
    if (!session.character)
    {
        return;
    }
    // xivl-client-scripts:docs/request-warden-event-contract.md, Normal/company timer scalar.
    // Both endpoints add the wire seconds to the game-header whole-second clock.
    // Sign-up is open during entry and the early window before the next cycle.
    const std::uint64_t personal  = session.character->timers.GetValue(CharacterTimerSlot::Behests);
    const auto          cycle     = nowSeconds - nowSeconds % kBehestCycleSeconds;
    const auto          earlyAt   = cycle + kBehestCycleSeconds - kBehestEarlySignupSeconds;
    const auto          available = std::max(personal, nowSeconds < cycle + kBehestEntrySeconds || nowSeconds >= earlyAt ? nowSeconds : earlyAt);
    const auto          offset    = static_cast<std::uint32_t>(std::min(available - nowSeconds, std::uint64_t{ 0xfffffffe }));
    auto                normal    = protocol::map::BuildSetControlStatePacket(session.ActorId(), 0x10, offset, static_cast<std::uint32_t>(nowSeconds));
    // Company admission is unavailable; retain its independent saved endpoint.
    const auto companyAt     = session.character->timers.GetValue(CharacterTimerSlot::CompanyBehests);
    const auto companyOffset = companyAt == 0 ? 0xffffffffU : companyAt > nowSeconds ? companyAt - static_cast<std::uint32_t>(nowSeconds)
                                                                                     : 0U;
    auto       company       = protocol::map::BuildSetControlStatePacket(session.ActorId(), 0x11, companyOffset, static_cast<std::uint32_t>(nowSeconds));
    if (normal && company)
    {
        if (leadEvent)
        {
            // The warden dialog reads the timer when its client function runs, so the
            // packets must reach the client ahead of that request.
            session.leadingEventSends = { *normal, *company };
            return;
        }
        AppendPendingSessionSends(session.sessionId, { *normal, *company });
    }
}

bool MapRuntime::JoinBehest(const std::uint32_t sessionId, const std::uint32_t wardenActorId, const std::uint64_t cycle, const std::uint64_t nowSeconds)
{
    const auto visit   = VisitBehest(sessionId, wardenActorId, nowSeconds);
    auto*      session = sessions_.GetSession(sessionId);
    if (!session || !session->character || !visit.eligible || visit.cycle != cycle)
    {
        return false;
    }
    // One place per roster kind: an early sign-up may coexist with a running Behest.
    for (auto& [id, other] : behestSites_)
    {
        static_cast<void>(id);
        if (findParticipant(other.earlyParticipants, *session) != other.earlyParticipants.end() ||
            (!visit.early && findParticipant(other.participants, *session) != other.participants.end()))
        {
            return false;
        }
    }
    for (auto& run : previousBehests_)
    {
        if (!visit.early && findParticipant(run.participants, *session) != run.participants.end())
        {
            return false;
        }
    }
    BehestParticipant entry{ sessionId, session->registrationGeneration, session->worldRegistrationGeneration };
    entry.priorCooldown = session->character->timers.GetValue(CharacterTimerSlot::Behests);
    // The retry timer runs from registration and must be saved before the place is taken.
    if (!SetBehestCooldown(*session, static_cast<std::uint32_t>(nowSeconds + kBehestCooldownSeconds)))
    {
        return false;
    }
    auto& site = behestSites_.at(wardenActorId);
    (visit.early ? site.earlyParticipants : site.participants).push_back(entry);
    PublishBehestTimers(*session, nowSeconds);
    return true;
}

bool MapRuntime::SetBehestCooldown(MapSession& session, const std::uint32_t endpoint)
{
    if (!session.character || !SaveCharacterBehestTimer(session.character->id, endpoint).Succeeded())
    {
        return false;
    }
    session.character->timers.values[static_cast<std::size_t>(CharacterTimerSlot::Behests)] = endpoint;
    // A newer saved endpoint supersedes a restore still owed.
    pendingBehestCooldowns_.erase(session.character->id);
    return true;
}

void MapRuntime::RestoreBehestCooldown(MapSession& session, const std::uint32_t endpoint)
{
    if (session.character && !SetBehestCooldown(session, endpoint))
    {
        pendingBehestCooldowns_[session.character->id] = { endpoint, session.character->timers.GetValue(CharacterTimerSlot::Behests) };
    }
}

void MapRuntime::RestoreBehestCooldowns(const std::vector<BehestParticipant>& roster)
{
    for (const auto& participant : roster)
    {
        auto* member = sessions_.GetSession(participant.sessionId);
        if (member && sameParticipant(participant, *member))
        {
            RestoreBehestCooldown(*member, participant.priorCooldown);
        }
    }
}

void MapRuntime::RetryBehestCooldowns(const std::uint64_t nowSeconds)
{
    for (auto pending = pendingBehestCooldowns_.begin(); pending != pendingBehestCooldowns_.end();)
    {
        const auto characterId          = pending->first;
        const auto [endpoint, replaced] = pending->second;
        const auto saved                = RestoreCharacterBehestTimer(characterId, endpoint, replaced);
        if (!saved.Succeeded())
        {
            ++pending;
            continue;
        }
        pending = pendingBehestCooldowns_.erase(pending);
        // A member online here sees the restored timer at once; others load it at login.
        // No row changed when a newer sign-up replaced the endpoint, which then stands.
        if (auto* member = sessions_.FindSessionByCharacterId(characterId); saved.rowsAffected != 0 && member && member->character)
        {
            member->character->timers.values[static_cast<std::size_t>(CharacterTimerSlot::Behests)] = endpoint;
            PublishBehestTimers(*member, nowSeconds);
        }
    }
}

bool MapRuntime::LeaveBehest(const std::uint32_t sessionId, const std::uint32_t wardenActorId, const std::uint64_t cycle, const std::optional<BehestPhase> expectedPhase)
{
    auto* found   = FindBehestSite(wardenActorId, cycle);
    auto* session = sessions_.GetSession(sessionId);
    if (!session || !found || (expectedPhase && found->phase != *expectedPhase))
    {
        return false;
    }
    auto& site = *found;
    // Cancelling before the start restores the timer the registration replaced.
    // A battle give-up keeps it.
    // A restore that did not save stays pending and the map tick saves it.
    const auto restore = [&](const BehestParticipant& member)
    {
        RestoreBehestCooldown(*session, member.priorCooldown);
        PublishBehestTimers(*session, behestClock_ ? behestClock_() : CurrentMillisecondsUtc() / 1000);
    };
    const auto early = findParticipant(site.earlyParticipants, *session);
    if (early != site.earlyParticipants.end() && findParticipant(site.participants, *session) == site.participants.end())
    {
        restore(*early);
        site.earlyParticipants.erase(early);
        return true;
    }
    if (const auto entrant = findParticipant(site.participants, *session);
        site.phase == BehestPhase::Entry && entrant != site.participants.end())
    {
        restore(*entrant);
    }
    for (const auto& member : site.participants)
    {
        if (sameParticipant(member, *session))
        {
            DetachBehestUi(site, member);
        }
    }
    const auto removed = std::erase_if(site.participants,
                                       [&](const auto& member)
                                       {
                                           return sameParticipant(member, *session);
                                       });
    if (removed && site.phase != BehestPhase::Entry && (site.participants.empty() || site.ownerSessionId == sessionId))
    {
        if (inBehestWardenHandler_)
        {
            // Teardown and transfer run content hooks, which must not nest in a warden handler.
            // The next map tick closes an empty roster and settles a departed owner.
            site.ownerDeparturePending = site.ownerDeparturePending || site.ownerSessionId == sessionId;
            return removed != 0;
        }
        if (site.phase == BehestPhase::Reward && !site.participants.empty())
        {
            TearDownBehestEncounter(site);
        }
        else if (site.phase == BehestPhase::Battle && !site.participants.empty() && TransferBehestHost(site))
        {
            SyncBehestUi(site);
        }
        else
        {
            CloseBehest(site);
        }
    }
    else if (removed && site.ownerSessionId)
    {
        if (auto* owner = sessions_.GetSession(site.ownerSessionId))
        {
            if (auto* director = FindDirector(*owner, site.directorActorId))
            {
                std::erase(director->memberActorIds, session->ActorId());
            }
        }
        SyncBehestUi(site);
    }
    return removed != 0;
}

void MapRuntime::RemoveBehestParticipant(MapSession& session)
{
    for (auto& [id, site] : behestSites_)
    {
        static_cast<void>(id);
        // A dropped early sign-up gives back the timer it replaced, so the next cycle stays open.
        if (const auto early = findParticipant(site.earlyParticipants, session); early != site.earlyParticipants.end())
        {
            RestoreBehestCooldown(session, early->priorCooldown);
            site.earlyParticipants.erase(early);
        }
        static_cast<void>(LeaveBehest(session.sessionId, site.wardenActorId, site.cycle));
    }
    for (const auto& run : previousBehests_)
    {
        static_cast<void>(LeaveBehest(session.sessionId, run.wardenActorId, run.cycle));
    }
}

BehestSite* MapRuntime::FindBehestSite(const std::uint32_t wardenActorId, const std::uint64_t cycle)
{
    if (const auto found = behestSites_.find(wardenActorId); found != behestSites_.end() && found->second.cycle == cycle)
    {
        return &found->second;
    }
    const auto run = std::find_if(previousBehests_.begin(), previousBehests_.end(), [&](const auto& entry)
                                  {
                                      return entry.wardenActorId == wardenActorId && entry.cycle == cycle;
                                  });
    return run == previousBehests_.end() ? nullptr : &*run;
}

bool MapRuntime::StartBehest(BehestSite& site, const std::uint64_t nowSeconds)
{
    auto*      owner = sessions_.GetSession(site.participants.front().sessionId);
    const auto slot  = AllocateContentInstanceSlot(site.zoneId);
    if (!owner || !slot)
    {
        return false;
    }
    MapDirectorState director;
    director.directorId      = owner->nextDirectorId++;
    director.actorId         = MakeDirectorActorId(site.zoneId, director.directorId);
    director.zoneId          = site.zoneId;
    director.isOwned         = true;
    director.isStarted       = true;
    director.scriptPath      = "/Director/Guildleve/RequestDirector";
    director.hasContentGroup = true;
    director.behest          = MapDirectorState::Behest{ site.returnAetheryteId, site.wideMarker };
    for (const auto& participant : site.participants)
    {
        const auto* member = sessions_.GetSession(participant.sessionId);
        AddDirectorMember(*owner, director, member->ActorId());
    }
    site.directorActorId = director.actorId;
    site.ownerSessionId  = owner->sessionId;
    site.ownerGeneration = owner->registrationGeneration;
    site.contentGroupId  = director.contentGroupId;
    auto group           = std::find_if(owner->contentGroups.begin(), owner->contentGroups.end(), [&](const auto& entry)
                                        {
                                  return entry.groupId == site.contentGroupId;
                                        });
    group->isStarted     = true;
    group->memberActorIds.push_back(director.actorId);
    owner->RegisterDirector(director);
    owner->directors.push_back(std::move(director));

    MapContentAreaState area;
    area.contentAreaId   = owner->nextContentAreaId++;
    area.ownerSessionId  = owner->sessionId;
    area.starterActorId  = owner->ActorId();
    area.parentZoneId    = site.zoneId;
    area.privateAreaType = 0;
    area.instanceSlot    = *slot;
    area.directorActorId = site.directorActorId;
    area.publicEvent     = true;
    area.areaName        = "Behest";
    area.maxPartySize    = kBehestMaxParticipants;
    area.runId           = ++lastContentRunId_;
    owner->RegisterContentArea(area);
    site.contentAreaId = area.contentAreaId;
    owner->contentAreas.push_back(std::move(area));
    site.phase             = BehestPhase::Battle;
    site.deadline          = nowSeconds + kBehestBattleSeconds;
    site.startTime         = nowSeconds;
    site.startParticipants = static_cast<std::uint8_t>(site.participants.size());
    site.clearSeconds      = 0;
    site.wave              = 0;
    site.spawnedHp         = 0;
    site.uiDead            = {};
    site.targets.clear();
    site.objectives.clear();
    site.spawned.clear();
    site.damage.clear();
    for (const auto& participant : site.participants)
    {
        auto* member = sessions_.GetSession(participant.sessionId);
        if (member != owner)
        {
            auto mirror                = owner->directors.back();
            mirror.isParticipantMirror = true;
            member->RegisterDirector(mirror);
            member->directors.push_back(std::move(mirror));
            member->contentGroups.push_back(*group);
            member->currentContentGroupId = site.contentGroupId;
        }
        if (!ProjectBehestDirector(*member, member->directors.back()))
        {
            return false;
        }
        auto roster = Social().SendCurrentContentGroup(member->sessionId, site.zoneId);
        AppendPendingSessionSends(member->sessionId, std::move(roster.clientSends));
    }
    // The area routes to the declared Behest content script; its onCreate spawns the first wave.
    // A wave counts only when every target spawned, so a partial first wave fails the start.
    if (!RunBehestHook(site, runtime_detail::kOnCreateFunctionName) || site.wave == 0)
    {
        return false;
    }
    SyncBehestUi(site);
    return true;
}

void MapRuntime::DetachBehestUi(const BehestSite& site, const BehestParticipant& participant)
{
    auto* session = sessions_.GetSession(participant.sessionId);
    if (!session || !sameParticipant(participant, *session) || site.directorActorId == 0)
    {
        return;
    }
    auto removedGroup = Social().DeleteGroup(session->sessionId, site.directorActorId, site.contentGroupId);
    AppendPendingSessionSends(session->sessionId, std::move(removedGroup.clientSends));
    if (session->currentContentGroupId == site.contentGroupId)
    {
        const auto clear   = protocol::map::MakeSetActorPropertyUInt32(hash::MurmurHash2("charaWork.currentContentGroup"), 0);
        auto       cleared = SetActorPropertyValues(session->sessionId, session->ActorId(), "charaWork/currentContentGroup", std::span(&clear, 1));
        AppendPendingSessionSends(session->sessionId, std::move(cleared.clientSends));
        session->currentContentGroupId = 0;
    }
    auto removed = RemoveActor(session->sessionId, site.directorActorId);
    AppendPendingSessionSends(session->sessionId, std::move(removed.clientSends));
    std::erase_if(session->contentGroups, [&](const auto& group)
                  {
                      return group.groupId == site.contentGroupId;
                  });
    if (session->sessionId != site.ownerSessionId)
    {
        std::erase_if(session->directors, [&](const auto& director)
                      {
                          return director.actorId == site.directorActorId;
                      });
    }
}

void MapRuntime::SyncBehestUi(BehestSite& site)
{
    if (site.directorActorId == 0 || site.uiClosed)
    {
        return;
    }
    using namespace protocol::map;
    std::vector<SetActorPropertyValue> info;
    const auto*                        owner = sessions_.GetSession(site.ownerSessionId);
    const auto*                        area  = owner ? FindContentArea(*owner, site.contentAreaId) : nullptr;
    // One aim row per objective species, counting its defeats across every wave.
    std::array<std::uint8_t, kBehestAimRows> dead{};
    for (const auto& [id, objective] : site.spawned)
    {
        const auto* mob = mobs_.Get(id);
        if (objective < kBehestAimRows &&
            ((mob && mob->currentAIState == MobAIState::Dead) ||
             (area && std::any_of(area->spawnedActors.begin(), area->spawnedActors.end(), [&](const auto& actor)
                                  {
                                      return actor.actorId == id && actor.isDefeated;
                                  }))))
        {
            ++dead[objective];
        }
    }
    std::vector<std::uint32_t> members;
    for (const auto& participant : site.participants)
    {
        if (const auto* member = sessions_.GetSession(participant.sessionId))
        {
            members.push_back(member->ActorId());
        }
    }
    if (site.uiPublished && site.uiPhase == site.phase && site.uiWave == site.wave && site.uiDead == dead && site.uiMembers == members)
    {
        return;
    }
    for (std::size_t index = 0; index < kBehestAimRows; ++index)
    {
        const auto* objective = index < site.objectives.size() ? &site.objectives[index] : nullptr;
        info.push_back(MakeSetActorPropertyByte(kGuildleveAimNumProperties[index], static_cast<std::uint8_t>(objective ? objective->count : 0)));
        info.push_back(MakeSetActorPropertyByte(kGuildleveAimNumNowProperties[index], dead[index]));
        // Unknown request row/key join uses the site's target order, or empty slot 16.
        info.push_back(MakeSetActorPropertyByte(kGuildleveUiStateProperties[index], static_cast<std::uint8_t>(objective ? objective->selector : 0)));
    }
    const bool resolved = site.phase == BehestPhase::Reward;
    // The client clock runs a fixed span, so its start is shifted to end with the battle deadline.
    const std::array clock  = { MakeSetActorPropertyUInt32(kGuildleveStartTimeProperty, static_cast<std::uint32_t>(site.deadline - kBehestClientClockSeconds)) };
    const std::array signal = { MakeSetActorPropertyByte(kGuildleveSignalProperty, 1) };
    // xivl-client-scripts:docs/content-director-ui-contracts.md, Guildleve and request directors.
    // Finish while startTime is positive, then clock, markers and the neutral signal; the client
    // skips its marker refresh once startTime and signal are both clear.
    const std::array                   finish   = { MakeSetActorPropertyByte(kGuildleveSignalProperty, 0xff) };
    const std::array                   clockOff = { MakeSetActorPropertyUInt32(kGuildleveStartTimeProperty, 0) };
    const std::array                   idle     = { MakeSetActorPropertyByte(kGuildleveSignalProperty, 0) };
    std::vector<SetActorPropertyValue> markers;
    for (std::size_t index = 0; index < kGuildleveMarkerProperties.size(); ++index)
    {
        const auto position = index == 0 && site.phase == BehestPhase::Battle ? site.objectivePosition : CharacterPosition{};
        markers.push_back(MakeSetActorPropertyFloat32(kGuildleveMarkerProperties[index][0], static_cast<float>(position.x)));
        markers.push_back(MakeSetActorPropertyFloat32(kGuildleveMarkerProperties[index][1], static_cast<float>(position.y)));
        markers.push_back(MakeSetActorPropertyFloat32(kGuildleveMarkerProperties[index][2], static_cast<float>(position.z)));
    }
    for (const auto& participant : site.participants)
    {
        auto* member = sessions_.GetSession(participant.sessionId);
        if (!member || !sameParticipant(participant, *member))
        {
            continue;
        }
        if (auto* director = FindDirector(*member, site.directorActorId))
        {
            director->memberActorIds = members;
        }
        for (auto& group : member->contentGroups)
        {
            if (group.groupId == site.contentGroupId)
            {
                group.memberActorIds = members;
                group.memberActorIds.push_back(site.directorActorId);
            }
        }
        if (!resolved)
        {
            auto roster = Social().SendCurrentContentGroup(member->sessionId, site.zoneId);
            AppendPendingSessionSends(member->sessionId, std::move(roster.clientSends));
        }
        using Update                      = std::pair<std::string_view, std::span<const SetActorPropertyValue>>;
        const std::vector<Update> updates = resolved ? std::vector<Update>{ { kGuildleveInfoTarget, info },
                                                                            { kGuildleveSignalTarget, finish },
                                                                            { kGuildleveStartTarget, clockOff },
                                                                            { kGuildleveMarkerTarget, markers },
                                                                            { kGuildleveSignalTarget, idle } }
                                                     : std::vector<Update>{ { kGuildleveInfoTarget, info },
                                                                            { kGuildleveMarkerTarget, markers },
                                                                            { kGuildleveStartTarget, clock },
                                                                            { kGuildleveSignalTarget, signal } };
        for (const auto& [target, values] : updates)
        {
            auto update = SetActorPropertyValues(member->sessionId, site.directorActorId, target, values);
            AppendPendingSessionSends(member->sessionId, std::move(update.clientSends));
        }
    }
    site.uiClosed    = resolved;
    site.uiPublished = true;
    site.uiPhase     = site.phase;
    site.uiWave      = site.wave;
    site.uiDead      = dead;
    site.uiMembers   = std::move(members);
}

bool MapRuntime::SpawnBehestWave(BehestSite& site, const std::uint64_t nowSeconds, const lua::LuaHandleTable& wave)
{
    auto*       owner   = sessions_.GetSession(site.ownerSessionId);
    auto*       area    = owner ? FindContentArea(*owner, site.contentAreaId) : nullptr;
    const auto* mobs    = tableField(wave, "mobs");
    const auto  hpScale = numberField(wave, "hpScale").value_or(1.0);
    if (!area || owner->registrationGeneration != site.ownerGeneration || !mobs || mobs->indexedFields.empty() ||
        mobs->indexedFields.size() > kBehestMaxWaveTargets || hpScale < 1.0 || hpScale > 10.0)
    {
        return false;
    }
    // The first wave declares the run's objective species, one aim row each.
    if (site.wave == 0)
    {
        const auto* objectives = tableField(wave, "objectives");
        if (!objectives || objectives->indexedFields.empty() || objectives->indexedFields.size() > kBehestAimRows)
        {
            return false;
        }
        for (const auto& [index, value] : objectives->indexedFields)
        {
            static_cast<void>(index);
            const auto* row     = value.AsTable();
            const auto  classId = row ? numberField(*row, "classId") : std::nullopt;
            const auto  count   = row ? numberField(*row, "count") : std::nullopt;
            if (!classId || !count || *classId < 1 || *classId > std::numeric_limits<std::uint32_t>::max() || *count < 1 || *count > 255)
            {
                site.objectives.clear();
                return false;
            }
            BehestObjective objective;
            objective.actorClassId = static_cast<std::uint32_t>(*classId);
            objective.count        = static_cast<std::uint8_t>(*count);
            // The request rows name display IDs, which the actor class row maps.
            // No fixed offset holds.
            const auto species   = mobSpeciesTemplates_.find(objective.actorClassId);
            const auto displayId = species == mobSpeciesTemplates_.end() ? 0U : species->second.spawn.displayNameId;
            const auto selector  = std::find_if(site.requestTargets.begin(), site.requestTargets.end(), [&](const auto id)
                                                {
                                                   return id != 0 && (id == objective.actorClassId || id == displayId);
                                                });
            if (selector != site.requestTargets.end())
            {
                objective.selector = static_cast<std::uint8_t>(selector - site.requestTargets.begin() + 1);
            }
            site.objectives.push_back(objective);
        }
    }
    if (const auto* marker = tableField(wave, "marker"))
    {
        if (const auto position = positionField(*marker))
        {
            site.objectivePosition = *position;
        }
    }
    const ZoneDefinition* zone = zoneRegistry_.GetZone(site.zoneId);
    site.targets.clear();
    for (const auto& [index, value] : mobs->indexedFields)
    {
        static_cast<void>(index);
        const auto* row       = value.AsTable();
        const auto  objective = row ? numberField(*row, "objective") : std::nullopt;
        const auto  level     = row ? numberField(*row, "level") : std::nullopt;
        const auto  position  = row ? positionField(*row) : std::nullopt;
        if (!objective || !level || !position || *objective < 1 || *objective > static_cast<double>(site.objectives.size()) ||
            *level < 1 || *level > 99)
        {
            return false;
        }
        const auto objectiveIndex = static_cast<std::uint8_t>(*objective - 1);
        const auto classId        = site.objectives[objectiveIndex].actorClassId;
        // A species the zone places keeps that placement's stats and loot.
        // Otherwise its pool template stands in.
        const AmbientMobSpawn* selected = nullptr;
        for (const auto& [id, definition] : ambientMobDefinitions_)
        {
            static_cast<void>(id);
            if (definition.spawn.zoneId == site.zoneId && definition.privateAreaName.empty() && definition.spawn.requiredQuestIds.empty() &&
                definition.isHostile && definition.spawn.actorClassId == classId && (!selected || definition.bnpcId < selected->bnpcId))
            {
                selected = &definition;
            }
        }
        if (!selected)
        {
            const auto found = mobSpeciesTemplates_.find(classId);
            selected         = found == mobSpeciesTemplates_.end() ? nullptr : &found->second;
        }
        if (!selected)
        {
            ShowErrorFmt("behest wave has no species for class {}: warden={}", classId, site.wardenActorId);
            return false;
        }
        AmbientMobSpawn spawn         = *selected;
        const auto      memberNumber  = static_cast<std::uint32_t>(area->spawnedActors.size());
        spawn.spawn.actorId           = MakeContentBattleNpcActorId(site.zoneId, area->instanceSlot, memberNumber);
        spawn.spawn.actorNumber       = kContentActorNumberOffset | MakeContentInstanceActorNumber(area->instanceSlot, memberNumber);
        spawn.spawn.uniqueId          = "behest_" + std::to_string(site.wardenActorId) + "_" + std::to_string(memberNumber);
        spawn.spawn.zoneId            = site.zoneId;
        spawn.spawn.zoneName          = zone ? zone->zoneName : std::string();
        spawn.spawn.position          = *position;
        spawn.spawn.level             = static_cast<std::uint16_t>(*level);
        spawn.spawn.contentInstanceId = 0;
        spawn.spawn.privateAreaName.clear();
        spawn.spawn.privateAreaLevel = 0;
        spawn.spawn.isPrivateArea    = false;
        spawn.contentInstanceId      = ContentInstanceIdOf(*area);
        spawn.privateAreaName.clear();
        spawn.privateAreaLevel = 0;
        spawn.sharedSlotKey.clear();
        spawn.linkGroup.clear();
        spawn.respawnTimeSeconds   = 0;
        spawn.spawnStartHour       = 0;
        spawn.spawnEndHour         = 0;
        spawn.spawnWeather         = 0;
        spawn.level                = static_cast<std::uint16_t>(*level);
        spawn.maxLevel             = spawn.level;
        spawn.hpScale              = hpScale;
        spawn.isHostile            = true;
        spawn.engageContentGroupId = site.contentGroupId;
        // Behest targets hunt by sight and sound from at least ten yalms.
        spawn.behaviorFlags           = MobBehaviorFlags::Aggressive | MobBehaviorFlags::Sight | MobBehaviorFlags::Sound;
        spawn.detectionRangeYalms     = std::max<std::uint16_t>(spawn.detectionRangeYalms, 10);
        spawn.spawn.battleKind        = ScriptActorBattleKind::HostileBattleNpc;
        const auto returnParams       = BuildBattleNpcInitReturnParams(spawn.spawn.partsExistsMask, true);
        spawn.spawn.encodedInitParams = BuildScriptActorInitParams(spawn.spawn.classPath, spawn.spawn.actorClassId, returnParams);
        const auto actorId            = spawn.spawn.actorId;
        if (spawn.bnpcId == 0)
        {
            spawn.bnpcId = actorId;
        }
        // A species without loot of its own drops its content list.
        if (const auto drops = contentMobDrops_.find(classId); !spawn.loot && drops != contentMobDrops_.end())
        {
            spawn.loot = drops->second;
        }
        if (ambientMobInstanceDefinitions_.contains(actorId) || mobs_.Get(actorId))
        {
            return false;
        }
        ambientMobInstanceDefinitions_.emplace(actorId, std::move(spawn));
        const auto& stored = ambientMobInstanceDefinitions_.at(actorId);
        if (!SpawnAmbientMobDefinition(stored, nowSeconds * 1000, false))
        {
            ambientMobInstanceDefinitions_.erase(actorId);
            return false;
        }
        MapContentActorState actor;
        actor.actorId       = actorId;
        actor.actorClassId  = stored.spawn.actorClassId;
        actor.contentAreaId = area->contentAreaId;
        actor.isBattleNpc   = true;
        actor.isHostile     = true;
        actor.position      = stored.spawn.position;
        owner->RegisterContentActor(actor);
        area->spawnedActors.push_back(std::move(actor));
        area->spawnedActorIds.push_back(actorId);
        site.targets.push_back(actorId);
        site.spawned.emplace_back(actorId, objectiveIndex);
        if (const auto* mob = mobs_.Get(actorId))
        {
            site.spawnedHp += mob->HpMax();
        }
    }
    ++site.wave;
    return true;
}

void MapRuntime::RecordBehestDamage(const std::uint32_t mobActorId, const std::uint32_t attackerActorId, const std::uint64_t amount)
{
    if (amount == 0)
    {
        return;
    }
    const auto record = [&](BehestSite& site)
    {
        if (site.phase == BehestPhase::Battle && std::find(site.targets.begin(), site.targets.end(), mobActorId) != site.targets.end())
        {
            site.damage[attackerActorId] += amount;
            return true;
        }
        return false;
    };
    for (auto& [id, site] : behestSites_)
    {
        static_cast<void>(id);
        if (record(site))
        {
            return;
        }
    }
    for (auto& run : previousBehests_)
    {
        if (record(run))
        {
            return;
        }
    }
}

bool MapRuntime::BehestContributed(const BehestSite& site, const MapSession& session) const
{
    // Payout needs five percent of every spawned target's maximum HP, rounded up.
    const auto dealt  = site.damage.find(session.ActorId());
    const auto needed = (site.spawnedHp * kBehestContributionPercent + 99) / 100;
    return dealt != site.damage.end() && dealt->second >= needed;
}

void MapRuntime::RecordBehestPulseDamage(const MobState& mob, const std::uint64_t amount, const std::uint64_t pulse)
{
    if (amount == 0 || pulse == 0)
    {
        return;
    }
    // Each damage-over-time status adds its share of the pulse, as its effect script adds it.
    std::vector<std::pair<std::uint32_t, std::uint64_t>> shares;
    for (const auto& effect : mob.statusEffects.Effects())
    {
        const auto    statusId = kCharacterStatusEffectIdBase + ToRawEffectId(effect.id);
        std::uint64_t share    = 0;
        if (statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Bloodletter) ||
            statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Bloodletter2))
        {
            share = 15;
        }
        else if (statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Poison) ||
                 statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Aero) ||
                 statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Flare2) ||
                 statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::GoringBlade))
        {
            share = effect.magnitude;
        }
        if (share != 0 && effect.sourceActorId != 0)
        {
            shares.emplace_back(effect.sourceActorId, share);
        }
    }
    // Cumulative shares round once, so the credits sum to the damage dealt when the shares cover the pulse.
    std::uint64_t covered  = 0;
    std::uint64_t credited = 0;
    for (const auto& [sourceActorId, share] : shares)
    {
        covered            = std::min(covered + share, pulse);
        const auto through = amount * covered / pulse;
        RecordBehestDamage(mob.actorId, sourceActorId, through - credited);
        credited = through;
    }
}

std::uint32_t MapRuntime::BehestReturnAetheryte(const MapSession& session) const
{
    if (!session.character)
    {
        return 0;
    }
    // Only a running encounter's roster in the camp's zone returns to the camp. A roster past
    // its deadline or a member now in other content waits for the tick to drop it.
    const auto nowSeconds = behestClock_ ? behestClock_() : CurrentMillisecondsUtc() / 1000;
    const auto onRoster   = [&](const BehestSite& entry)
    {
        return (entry.phase == BehestPhase::Battle || entry.phase == BehestPhase::Reward) && nowSeconds < entry.deadline &&
               BehestEntrantReady(session, entry) &&
               std::any_of(entry.participants.begin(), entry.participants.end(), [&](const auto& participant)
                           {
                               return sameParticipant(participant, session);
                           });
    };
    for (const auto& [id, entry] : behestSites_)
    {
        static_cast<void>(id);
        if (onRoster(entry))
        {
            return entry.returnAetheryteId;
        }
    }
    for (const auto& run : previousBehests_)
    {
        if (onRoster(run))
        {
            return run.returnAetheryteId;
        }
    }
    return 0;
}

bool MapRuntime::SaveBehestCredit(PendingBehestCredit& credit)
{
    if (!achievementLookupEnabled_)
    {
        return true;
    }
    const auto publish = [&](const AchievementSaveResult& saved)
    {
        auto* member = sessions_.FindSessionByCharacterId(credit.characterId);
        if (!member || !member->character)
        {
            return;
        }
        member->character->achievementPoints = saved.points;
        if (saved.earnedIds.empty())
        {
            return;
        }
        const auto                       summary = GetAchievementSummary(credit.characterId);
        std::vector<protocol::SubPacket> sends;
        if (summary.Succeeded() && PublishEarnedAchievements(*member, saved, *summary.summary, sends))
        {
            AppendPendingSessionSends(member->sessionId, std::move(sends));
        }
    };
    if (!credit.counted)
    {
        const auto saved = SaveCharacterAchievementProgress(credit.characterId, behestAchievementChanges(credit.campAchievementId));
        // A reply lost after the commit may already hold the completion.
        // Counting it again would grant twice.
        if (!saved.save.Succeeded() && !saved.replyLost)
        {
            return false;
        }
        credit.counted = true;
        if (saved.save.Succeeded())
        {
            publish(saved);
        }
    }
    // The metas only raise progress to what the camp rows show, so a retry never adds twice.
    const auto metas = behestMetaChanges(credit.characterId);
    if (!metas)
    {
        return false;
    }
    const auto saved = SaveCharacterAchievementProgress(credit.characterId, *metas);
    if (!saved.save.Succeeded())
    {
        return false;
    }
    publish(saved);
    return true;
}

void MapRuntime::SpawnBehestWarpPoint(BehestSite& site, const CharacterPosition& at)
{
    // The guildleve result point: its class, exit icon and talk triggers.
    constexpr std::uint32_t kWarpPointClassId = 1200040;
    constexpr std::uint32_t kExitIcon         = 0x1D;
    const auto*             metadata          = FindGuildleveContentActorSpawnMetadata(kWarpPointClassId);
    const auto*             zone              = zoneRegistry_.GetZone(site.zoneId);
    if (!metadata || !zone || site.warpActorId != 0)
    {
        return;
    }
    ScriptActorSpawnDefinition definition;
    definition.actorClassId      = metadata->actorClassId;
    definition.propertyFlags     = metadata->propertyFlags;
    definition.classPath         = BuildScriptActorClientClassPath(metadata->classPath);
    definition.className         = BuildScriptActorClassName(definition.classPath);
    definition.actorState        = metadata->spawnActorState;
    definition.displayNameId     = metadata->displayNameId;
    definition.appearance        = ContentSpawnAppearanceFor(*metadata, LookupBattleNpcAppearance(metadata->actorClassId));
    definition.encodedInitParams = BuildScriptActorInitParams(definition.classPath, definition.actorClassId, BuildContentSpawnInitReturnParams(metadata->initKind));
    if (const auto* conditions = ContentSpawnEventConditions(metadata->eventConditionKind))
    {
        definition.eventConditions = *conditions;
    }
    definition.actorIcon = kExitIcon;
    while (definition.actorId == 0)
    {
        const auto number = NextGmActorNumber();
        if (!number)
        {
            break;
        }
        const auto candidateId = MakeNpcActorId(site.zoneId, *number);
        const auto taken       = [candidateId](const ScriptActorSpawnDefinition& actor)
        {
            return actor.actorId == candidateId;
        };
        if (std::none_of(forcedInstanceActorSpawn_.begin(), forcedInstanceActorSpawn_.end(), taken) &&
            std::none_of(gmActorSpawn_.begin(), gmActorSpawn_.end(), taken) && !mobs_.Get(candidateId))
        {
            definition.actorId     = candidateId;
            definition.actorNumber = candidateId & kActorNumberMask;
        }
    }
    if (definition.actorId == 0)
    {
        return;
    }
    definition.uniqueId               = "behest_warp_" + std::to_string(definition.actorNumber);
    definition.registrationGeneration = nextGmActorRegistrationGeneration_++;
    definition.zoneId                 = site.zoneId;
    definition.zoneName               = zone->zoneName;
    definition.position               = at;
    auto plan                         = BuildScriptActorSpawnAndInitPlan(definition);
    if (!plan.Succeeded())
    {
        return;
    }
    std::vector<protocol::SubPacket> packets;
    for (const auto& entry : plan.entries)
    {
        if (!entry.packet)
        {
            return;
        }
        packets.push_back(*entry.packet);
    }
    gmActorSpawn_.push_back(definition);
    site.warpActorId = definition.actorId;
    RefreshBehestWarpPointLookup();
    // The point stands in the public zone, so every player there sees it.
    for (const auto sessionId : players_.SessionsInZone(site.zoneId))
    {
        auto* session = sessions_.GetSession(sessionId);
        if (session && session->character && !session->character->currentPrivateArea)
        {
            session->streamedActorIds.push_back(definition.actorId);
            AppendPendingSessionSends(sessionId, std::vector<protocol::SubPacket>(packets));
        }
    }
}

void MapRuntime::DespawnBehestWarpPoint(BehestSite& site)
{
    const auto actorId = std::exchange(site.warpActorId, 0U);
    if (actorId == 0 || std::erase_if(gmActorSpawn_, [actorId](const auto& actor)
                                      {
                                          return actor.actorId == actorId;
                                      }) == 0)
    {
        return;
    }
    RefreshBehestWarpPointLookup();
    if (const auto packet = protocol::map::BuildRemoveActorPacket(actorId))
    {
        RemoveActorFromStreams(actorId, &*packet, 0, nullptr);
        gmActorPositionOverrides_.erase(actorId);
        // A spawn reply in this packet stream can reach its client before the queued removal.
        heldGmActorIds_.push_back(actorId);
    }
}

void MapRuntime::RefreshBehestWarpPointLookup()
{
    if (!luaRuntime_)
    {
        return;
    }
    const auto holds = [](const BehestSite& site, const std::uint32_t actorId)
    {
        return site.warpActorId != 0 && site.warpActorId == actorId;
    };
    std::vector<MapLuaStaticActorEntry> entries;
    for (const auto& actor : gmActorSpawn_)
    {
        const bool standing = std::any_of(behestSites_.begin(), behestSites_.end(), [&](const auto& entry)
                                          {
                                              return holds(entry.second, actor.actorId);
                                          }) ||
                              std::any_of(previousBehests_.begin(), previousBehests_.end(), [&](const auto& run)
                                          {
                                              return holds(run, actor.actorId);
                                          });
        if (!standing)
        {
            continue;
        }
        MapLuaStaticActorEntry entry;
        entry.actorId        = actor.actorId;
        entry.actorName      = actor.uniqueId;
        entry.actorClassId   = actor.actorClassId;
        entry.classPath      = actor.classPath;
        entry.className      = actor.className;
        entry.hasPosition    = true;
        entry.position       = actor.position;
        entry.sourceIdentity = actor.registrationGeneration;
        entries.push_back(std::move(entry));
    }
    luaRuntime_->SetBehestWarpPoints(std::move(entries));
}

bool MapRuntime::RunBehestHook(const BehestSite& site, const std::string_view hook)
{
    auto* owner = sessions_.GetSession(site.ownerSessionId);
    if (!luaRuntime_ || !owner || owner->registrationGeneration != site.ownerGeneration || !FindContentArea(*owner, site.contentAreaId))
    {
        return false;
    }
    const ZoneDefinition*     zone   = zoneRegistry_.GetZone(site.zoneId);
    const MapLuaRuntimeStatus status = luaRuntime_->CallContentHook(*owner, site.zoneId, zone ? zone->zoneName : "", site.contentAreaId, hook);
    if (status.eventCoroutineId != 0)
    {
        luaRuntime_->ReleaseCoroutine(status.eventCoroutineId);
    }
    // A failed or absent hook closes the encounter at the caller; the log names why.
    if (!status.Succeeded() || !status.executed)
    {
        ShowErrorFmt(
            "behest {} hook did not run: warden={} error=\"{}\"",
            hook,
            site.wardenActorId,
            status.message);
        return false;
    }
    return true;
}

bool MapRuntime::BehestWaveCleared(const BehestSite& site, const MapContentAreaState& area) const
{
    return std::all_of(site.targets.begin(), site.targets.end(), [&](const auto actorId)
                       {
                           const auto* mob   = mobs_.Get(actorId);
                           const auto  actor = std::find_if(area.spawnedActors.begin(), area.spawnedActors.end(), [&](const auto& entry)
                                                            {
                                                               return entry.actorId == actorId;
                                                            });
                           return (mob && mob->currentAIState == MobAIState::Dead) ||
                                  (actor != area.spawnedActors.end() && actor->isDefeated);
                       });
}

bool MapRuntime::TransferBehestHost(BehestSite& site)
{
    auto* from = sessions_.GetSession(site.ownerSessionId);
    if (!from || from->registrationGeneration != site.ownerGeneration)
    {
        return false;
    }
    MapSession* to = nullptr;
    for (const auto& participant : site.participants)
    {
        auto* candidate = sessions_.GetSession(participant.sessionId);
        if (candidate && candidate != from && sameParticipant(participant, *candidate))
        {
            to = candidate;
            break;
        }
    }
    if (!to)
    {
        return false;
    }
    const auto area   = std::find_if(from->contentAreas.begin(), from->contentAreas.end(), [&](const auto& entry)
                                     {
                                       return entry.contentAreaId == site.contentAreaId;
                                     });
    const auto mirror = std::find_if(to->directors.begin(), to->directors.end(), [&](const auto& entry)
                                     {
                                         return entry.actorId == site.directorActorId && entry.isParticipantMirror;
                                     });
    const auto group  = std::find_if(to->contentGroups.begin(), to->contentGroups.end(), [&](const auto& entry)
                                     {
                                        return entry.groupId == site.contentGroupId;
                                     });
    if (area == from->contentAreas.end() || mirror == to->directors.end() || group == to->contentGroups.end())
    {
        return false;
    }

    // The area id is reissued from the new host's counter so it cannot collide with a
    // finished area there; every mob definition then follows the new instance identity.
    // The run id stays: it names the run, not its host.
    MapContentAreaState moved = std::move(*area);
    from->contentAreas.erase(area);
    std::erase_if(from->directors, [&](const auto& entry)
                  {
                      return entry.actorId == site.directorActorId;
                  });
    const auto previousInstanceId = ContentInstanceIdOf(moved);
    moved.contentAreaId           = to->nextContentAreaId++;
    moved.ownerSessionId          = to->sessionId;
    moved.starterActorId          = to->ActorId();
    moved.registrationGeneration  = 0;
    to->RegisterContentArea(moved);
    const auto instanceId = ContentInstanceIdOf(moved);
    for (auto& actor : moved.spawnedActors)
    {
        actor.contentAreaId          = moved.contentAreaId;
        actor.registrationGeneration = 0;
        to->RegisterContentActor(actor);
        const auto definition = ambientMobInstanceDefinitions_.find(actor.actorId);
        if (definition != ambientMobInstanceDefinitions_.end() && definition->second.contentInstanceId == previousInstanceId)
        {
            definition->second.contentInstanceId = instanceId;
        }
    }
    // The director keeps its id and actor id, so the new host's client sees no change.
    mirror->isParticipantMirror = false;
    to->nextDirectorId          = std::max(to->nextDirectorId, mirror->directorId + 1);
    group->ownerSessionId       = to->sessionId;
    site.ownerSessionId         = to->sessionId;
    site.ownerGeneration        = to->registrationGeneration;
    site.contentAreaId          = moved.contentAreaId;
    to->contentAreas.push_back(std::move(moved));
    return true;
}

void MapRuntime::TearDownBehestEncounter(BehestSite& site)
{
    for (const auto& participant : site.participants)
    {
        DetachBehestUi(site, participant);
    }
    auto* owner = sessions_.GetSession(site.ownerSessionId);
    auto* area  = owner && owner->registrationGeneration == site.ownerGeneration ? FindContentArea(*owner, site.contentAreaId) : nullptr;
    if (area)
    {
        // The hook runs once, while the area's actors and slot are still held.
        FireContentDestroy(*owner, *area);
        for (const auto sessionId : sessions_.SessionIds())
        {
            auto* session = sessions_.GetSession(sessionId);
            if (!session || std::find(area->spawnedActorIds.begin(), area->spawnedActorIds.end(), session->attackTarget) == area->spawnedActorIds.end())
            {
                continue;
            }
            auto disengaged = DisengagePlayer(sessionId);
            AppendPendingSessionSends(sessionId, std::move(disengaged.clientSends));
            session->currentTarget       = kInvalidActorId;
            session->attackTarget        = protocol::map::kSetTargetNoAttackTarget;
            session->isAutoAttackEnabled = false;
        }
        for (const auto& actor : area->spawnedActors)
        {
            const auto spawn = ambientMobInstanceDefinitions_.find(actor.actorId);
            if (spawn != ambientMobInstanceDefinitions_.end())
            {
                static_cast<void>(DespawnAmbientMobDefinition(spawn->second, false, true));
                ambientMobInstanceRuntimeStates_.erase(actor.actorId);
                ambientMobInstanceDefinitions_.erase(spawn);
            }
        }
        if (!area->isFinished)
        {
            ReleaseContentInstanceSlot(area->parentZoneId, area->instanceSlot);
        }
        std::erase_if(owner->contentAreas, [&](const auto& entry)
                      {
                          return entry.contentAreaId == site.contentAreaId;
                      });
        std::erase_if(owner->directors, [&](const auto& entry)
                      {
                          return entry.actorId == site.directorActorId;
                      });
    }
    site.contentAreaId   = 0;
    site.directorActorId = 0;
    site.ownerSessionId  = 0;
    site.ownerGeneration = 0;
    site.contentGroupId  = 0;
    site.uiPublished     = false;
    site.uiClosed        = false;
    site.uiMembers.clear();
    site.targets.clear();
    site.ownerDeparturePending = false;
}

void MapRuntime::CloseBehest(BehestSite& site)
{
    TearDownBehestEncounter(site);
    // The warp point outlives a departed host and stands until the roster's reward window closes.
    DespawnBehestWarpPoint(site);
    site.participants.clear();
    site.phase = BehestPhase::Closed;
}

void MapRuntime::TickBehests(const std::uint64_t nowSeconds)
{
    // A point removed before this tick has reached every viewer.
    // An open talk on it keeps the number.
    const auto ids = sessions_.SessionIds();
    std::erase_if(heldGmActorIds_, [&](const std::uint32_t actorId)
                  {
                      if (std::any_of(ids.begin(), ids.end(), [&](const std::uint32_t sessionId)
                                      {
                                          const auto* session = sessions_.GetSession(sessionId);
                                          return session && session->currentEventOwner == actorId;
                                      }))
                      {
                          return false;
                      }
                      freeGmActorNumbers_.push_back(actorId & kActorNumberMask);
                      return true;
                  });
    // Settles one roster: departures, a due start, the deadline and a cleared wave.
    const auto tickSite = [&](BehestSite& site)
    {
        std::erase_if(site.earlyParticipants, [&](const auto& member)
                      {
                          const auto* session = sessions_.GetSession(member.sessionId);
                          return !session || !sameParticipant(member, *session);
                      });
        bool ownerDeparted = std::exchange(site.ownerDeparturePending, false);
        std::erase_if(site.participants, [&](const auto& member)
                      {
                          const auto* session  = sessions_.GetSession(member.sessionId);
                          const bool  departed = !session || !sameParticipant(member, *session) || !BehestEntrantReady(*session, site);
                          if (departed)
                          {
                              DetachBehestUi(site, member);
                          }
                          ownerDeparted |= departed && member.sessionId == site.ownerSessionId;
                          return departed;
                      });
        if (ownerDeparted)
        {
            if (site.phase == BehestPhase::Reward && !site.participants.empty())
            {
                TearDownBehestEncounter(site);
            }
            else if (site.phase != BehestPhase::Battle || site.participants.empty() || !TransferBehestHost(site))
            {
                CloseBehest(site);
                return;
            }
        }
        if (auto* owner = sessions_.GetSession(site.ownerSessionId);
            owner && owner->registrationGeneration == site.ownerGeneration)
        {
            if (auto* director = FindDirector(*owner, site.directorActorId))
            {
                director->memberActorIds.clear();
                for (const auto& member : site.participants)
                {
                    director->memberActorIds.push_back(sessions_.GetSession(member.sessionId)->ActorId());
                }
            }
        }
        if (site.phase == BehestPhase::Entry && nowSeconds >= site.deadline)
        {
            if (site.participants.empty() || !StartBehest(site, nowSeconds))
            {
                RestoreBehestCooldowns(site.participants);
                CloseBehest(site);
            }
        }
        if (site.phase != BehestPhase::Battle && site.phase != BehestPhase::Reward)
        {
            return;
        }
        SyncBehestUi(site);
        if (site.participants.empty() || nowSeconds >= site.deadline)
        {
            CloseBehest(site);
            return;
        }
        const auto* owner = sessions_.GetSession(site.ownerSessionId);
        const auto* area  = owner ? FindContentArea(*owner, site.contentAreaId) : nullptr;
        if (site.phase == BehestPhase::Battle && area && BehestWaveCleared(site, *area))
        {
            // The script answers with another wave or the completion; anything else ends the encounter.
            const auto waveBefore = site.wave;
            if (!RunBehestHook(site, kBehestOnWaveCleared) || (site.phase != BehestPhase::Reward && site.wave == waveBefore))
            {
                CloseBehest(site);
                return;
            }
            SyncBehestUi(site);
        }
    };
    for (auto& [id, site] : behestSites_)
    {
        static_cast<void>(id);
        // A warden handler runs inside a coroutine. Only the map tick may fire content hooks.
        if (inBehestWardenHandler_ && site.initialized)
        {
            continue;
        }
        const auto cycle = nowSeconds - nowSeconds % kBehestCycleSeconds;
        if (!site.initialized || site.cycle != cycle)
        {
            // Early sign-ups become the roster only of the cycle that directly follows.
            auto       early = std::exchange(site.earlyParticipants, {});
            const bool next  = site.initialized && cycle == site.cycle + kBehestCycleSeconds;
            // A running battle keeps its own deadline and reward window beside the next recruitment.
            // It is copied first so its reward keeps the uncleared count it ran under.
            if (site.phase == BehestPhase::Battle || site.phase == BehestPhase::Reward)
            {
                previousBehests_.push_back(site);
                site.participants.clear();
                site.ownerSessionId = 0;
                site.warpActorId    = 0;
            }
            // A completed cycle resets the uncleared streak. Each other
            // elapsed cycle adds one.
            if (site.initialized && cycle > site.cycle)
            {
                const auto elapsed   = static_cast<std::uint32_t>((cycle - site.cycle) / kBehestCycleSeconds);
                site.unclearedCycles = site.cycleCompleted ? elapsed - 1 : site.unclearedCycles + elapsed;
            }
            CloseBehest(site);
            site.initialized    = true;
            site.cycle          = cycle;
            site.cycleCompleted = false;
            site.phase          = nowSeconds < cycle + kBehestEntrySeconds ? BehestPhase::Entry : BehestPhase::Closed;
            site.deadline       = cycle + kBehestEntrySeconds;
            // An entrant still held by an encounter cannot join this one and gets its timer back.
            // A battle or reward roster holds it even without a content group, so a new run never removes an unclaimed reward.
            const auto inRoster = [&](const MapSession& player)
            {
                const auto holds = [&](const BehestSite& other)
                {
                    return (other.phase == BehestPhase::Battle || other.phase == BehestPhase::Reward) &&
                           std::any_of(other.participants.begin(), other.participants.end(), [&](const auto& entrant)
                                       {
                                           return sameParticipant(entrant, player);
                                       });
                };
                return std::any_of(previousBehests_.begin(), previousBehests_.end(), holds) ||
                       std::any_of(behestSites_.begin(), behestSites_.end(), [&](const auto& entry)
                                   {
                                       return holds(entry.second);
                                   });
            };
            std::vector<BehestParticipant> held;
            std::erase_if(early, [&](const auto& member)
                          {
                              const auto* session = sessions_.GetSession(member.sessionId);
                              const bool  busy    = !next || site.phase != BehestPhase::Entry ||
                                                    (session && sameParticipant(member, *session) &&
                                                     (!BehestEntrantReady(*session, site) || inRoster(*session)));
                              if (busy)
                              {
                                  held.push_back(member);
                              }
                              return busy;
                          });
            RestoreBehestCooldowns(held);
            site.participants = std::move(early);
        }
        tickSite(site);
    }
    if (inBehestWardenHandler_)
    {
        return;
    }
    for (auto& run : previousBehests_)
    {
        tickSite(run);
    }
    std::erase_if(previousBehests_, [](const auto& run)
                  {
                      return run.phase == BehestPhase::Closed;
                  });
    // Saves a failed write still owes, until one lands.
    RetryBehestCooldowns(nowSeconds);
    for (auto credit = pendingBehestCredits_.begin(); credit != pendingBehestCredits_.end();)
    {
        // The metas are rebuilt from the camp rows, so an earlier entry for the character already carries them.
        const bool covered = credit->counted && std::any_of(pendingBehestCredits_.begin(), credit, [&](const auto& earlier)
                                                            {
                                                                return earlier.characterId == credit->characterId;
                                                            });
        credit             = covered || SaveBehestCredit(*credit) ? pendingBehestCredits_.erase(credit) : std::next(credit);
    }
}

bool MapRuntime::ClaimBehestReward(const std::uint32_t sessionId, const std::uint32_t wardenActorId, const std::uint64_t cycle, const std::uint64_t nowSeconds, const BehestReward reward)
{
    const auto visit = VisitBehest(sessionId, wardenActorId, nowSeconds);
    if (!visit.reward || visit.cycle != cycle)
    {
        return false;
    }
    auto* session = sessions_.GetSession(sessionId);
    auto* found   = FindBehestSite(wardenActorId, cycle);
    if (!session || !session->character || session->IsKO() || !found ||
        found->phase != BehestPhase::Reward || !BehestEntrantReady(*session, *found) || outerGenericVars_)
    {
        return false;
    }
    auto&      site   = *found;
    const auto member = std::find_if(site.participants.begin(), site.participants.end(), [&](const auto& participant)
                                     {
                                         return sameParticipant(participant, *session);
                                     });
    if (member == site.participants.end() || member->claimed || member->rewardHeld)
    {
        return false;
    }
    member->rewardHeld = true;
    InventoryOperation gil;
    gil.packageId = kCharacterItemPackageCurrencyCrystals;
    gil.itemId    = kGilItemId;
    gil.quantity  = reward.gil;
    gil.quality   = 1;
    MapLuaRuntimeStatus status;
    status.sessionId   = sessionId;
    status.characterId = session->ActorId();
    status.zoneId      = site.zoneId;
    MapLuaRuntimeAction action;
    action.kind      = MapLuaRuntimeActionKind::PlayerAddExp;
    action.expAmount = reward.experience;
    // INFERRED: no captured Behest reward, so it takes the quest and leve line.
    action.expReward               = true;
    InventorySaveResult resultCode = InventorySaveResult::NotSaved;
    MapRuntimeResult    result;
    const bool          applied = ApplyLuaPlayerAddExp(result, status, action, std::span(&gil, reward.gil ? 1 : 0), &resultCode);
    // A saved award must never replay after a client publication failure.
    const auto current = std::find_if(site.participants.begin(), site.participants.end(), [&](const auto& participant)
                                      {
                                          return participant.sessionId == sessionId;
                                      });
    const bool claimed = applied || resultCode == InventorySaveResult::Saved;
    if (site.cycle == cycle && current != site.participants.end())
    {
        current->claimed = claimed;
        // An unknown save keeps the reward held for the cycle and never pays twice,
        // so a reward that did not save is lost.
        current->rewardHeld = resultCode == InventorySaveResult::Unknown;
    }
    AppendPendingSessionSends(sessionId, std::move(result.clientSends));
    return claimed;
}

BehestEndResult MapRuntime::EndBehest(const std::uint32_t sessionId, const std::uint32_t wardenActorId, const std::uint64_t cycle, const std::uint64_t nowSeconds, const std::uint32_t choice, const BehestReward reward, const bool fromWarpPoint)
{
    // End acceptance and confirmation policy are server-defined.
    // xivl-client-scripts:docs/request-warden-event-contract.md, Terminal dialogs.
    if (choice != 1 && choice != 2)
    {
        return {};
    }
    const auto  visit   = VisitBehest(sessionId, wardenActorId, nowSeconds);
    const auto* session = sessions_.GetSession(sessionId);
    const auto* spawn   = choice == 1 ? aetheryteSpawns_.Lookup(visit.returnAetheryteId) : nullptr;
    // The warp point returns a member who already claimed or fell short of the gate.
    const bool returnOnly = fromWarpPoint && choice == 1 && !visit.reward && visit.registered && visit.phase == BehestPhase::Reward &&
                            session && !session->IsKO();
    if ((choice == 1 && (!spawn || !session || !session->character || spawn->zoneId != session->character->currentZoneId)) ||
        (!visit.reward && !returnOnly) || visit.cycle != cycle)
    {
        return {};
    }
    const auto destination = spawn ? *spawn : AetheryteSpawn{};
    if (!returnOnly && !ClaimBehestReward(sessionId, wardenActorId, cycle, nowSeconds, reward))
    {
        return {};
    }
    if (choice == 2)
    {
        return { true, false };
    }
    // The transportation offer returns to this site's camp within its public zone.
    auto       result = Movement().MovePlayerWithinZone(sessionId, destination.position, kContentReturnSpawnType);
    const bool moved  = result.Succeeded();
    AppendPendingSessionSends(sessionId, std::move(result.clientSends));
    if (moved)
    {
        static_cast<void>(LeaveBehest(sessionId, wardenActorId, cycle));
    }
    return { !returnOnly, !moved };
}

std::optional<lua::LuaHandleValue> MapRuntime::HandleBehestContentMethod(MapSession& session, const std::string_view method, const std::span<const lua::LuaHandleValue> arguments, const std::uint64_t nowSeconds)
{
    using Value = lua::LuaHandleValue;
    // The hook acts on the live Battle site this session hosts, including one carried past its cycle.
    const auto hosts = [&](const BehestSite& entry)
    {
        return entry.phase == BehestPhase::Battle && entry.ownerSessionId == session.sessionId &&
               entry.ownerGeneration == session.registrationGeneration;
    };
    BehestSite* found = nullptr;
    for (auto& [id, entry] : behestSites_)
    {
        static_cast<void>(id);
        found = !found && hosts(entry) ? &entry : found;
    }
    for (auto& run : previousBehests_)
    {
        found = !found && hosts(run) ? &run : found;
    }
    auto* area = found ? FindContentArea(session, found->contentAreaId) : nullptr;
    if (!area)
    {
        return Value();
    }
    auto& site = *found;
    if (method == "getBehestSite" && arguments.empty())
    {
        // The encounter scales with the roster frozen at the start and its average level.
        std::uint64_t levels  = 0;
        std::uint64_t counted = 0;
        for (const auto& participant : site.participants)
        {
            const auto* member = sessions_.GetSession(participant.sessionId);
            if (member && member->character)
            {
                levels += member->character->parameters.mainSkillLevel;
                ++counted;
            }
        }
        return Value::Table({
            { "wardenClassId", static_cast<double>(site.wardenClassId) },
            { "recommendedLevel", static_cast<double>(site.recommendedLevel) },
            { "participants", static_cast<double>(site.startParticipants) },
            { "averageLevel", static_cast<double>(counted ? levels / counted : 0) },
            { "x", site.position.x },
            { "y", site.position.y },
            { "z", site.position.z },
        });
    }
    if (method == "spawnBehestWave" && arguments.size() == 1)
    {
        const auto* wave = arguments[0].AsTable();
        return Value(wave && SpawnBehestWave(site, nowSeconds, *wave));
    }
    if (method == "completeBehest" && arguments.empty())
    {
        // Only a cleared wave can finish the encounter.
        if (site.wave == 0 || !BehestWaveCleared(site, *area))
        {
            return Value(false);
        }
        site.phase          = BehestPhase::Reward;
        site.deadline       = nowSeconds + kBehestRewardSeconds;
        site.clearSeconds   = nowSeconds - site.startTime;
        site.cycleCompleted = true;
        // A battle cleared after its cycle rolled over still ends the uncleared streak.
        if (const auto live = behestSites_.find(site.wardenActorId);
            live != behestSites_.end() && live->second.cycle == site.cycle + kBehestCycleSeconds)
        {
            live->second.unclearedCycles = 0;
        }
        // Completion credit follows the payout's contribution gate.
        // One that did not save is retried.
        for (const auto& participant : site.participants)
        {
            auto* member = sessions_.GetSession(participant.sessionId);
            if (!member || !member->character || !sameParticipant(participant, *member) || !BehestContributed(site, *member))
            {
                continue;
            }
            PendingBehestCredit credit{ member->character->id, site.achievementId };
            // A counted credit owes only the metas, which any pending entry for the character retries.
            if (!SaveBehestCredit(credit) && (!credit.counted || std::none_of(pendingBehestCredits_.begin(), pendingBehestCredits_.end(), [&](const auto& pending)
                                                                              {
                                                                                  return pending.characterId == credit.characterId;
                                                                              })))
            {
                pendingBehestCredits_.push_back(credit);
            }
        }
        // The warp point rises where the host stands at the clear.
        SpawnBehestWarpPoint(site, session.character ? session.character->position : site.objectivePosition);
        return Value(true);
    }
    return Value();
}

void MapRuntime::InstallBehestLuaHandler()
{
    luaRuntime_->SetBehestHandler([this](const std::uint32_t sessionId, const std::uint64_t generation, const std::string_view method, const std::span<const lua::LuaHandleValue> arguments)
                                      -> std::optional<lua::LuaHandleValue>
                                  {
                                      using Value   = lua::LuaHandleValue;
                                      auto* session = sessions_.GetSession(sessionId);
                                      if (!session || session->registrationGeneration != generation)
                                      {
                                          return Value();
                                      }
                                      const auto now = behestClock_ ? behestClock_() : CurrentMillisecondsUtc() / 1000;
                                      if (method == "spawnBehestWave" || method == "completeBehest" || method == "getBehestSite")
                                      {
                                          return HandleBehestContentMethod(*session, method, arguments, now);
                                      }
                                      // The Skirmish isles share this player-method route.
                                      if (method == "syncSkirmishDirector" || method == "settleSkirmish")
                                      {
                                          return HandleSkirmishMethod(*session, method, arguments, now);
                                      }
                                      if (method == "armRaidLockout" || method == "settleRaidLockout")
                                      {
                                          return HandleRaidLockoutMethod(*session, method, arguments, now);
                                      }
                                      if (arguments.empty())
                                      {
                                          return Value();
                                      }
                                      auto warden = unsignedArgument(arguments[0]);
                                      if (!warden || *warden > std::numeric_limits<std::uint32_t>::max() || session->currentEventOwner != *warden)
                                      {
                                          return Value();
                                      }
                                      // A completion warp point answers for its camp's warden, within reach of the point.
                                      std::optional<CharacterPosition> warpAt;
                                      std::uint64_t                    warpCycle = 0;
                                      const auto                       standsFor = [&](const BehestSite& entry)
                                      {
                                          const auto point = std::find_if(gmActorSpawn_.begin(), gmActorSpawn_.end(), [&](const auto& actor)
                                                                          {
                                                                              return entry.warpActorId != 0 && actor.actorId == entry.warpActorId && actor.actorId == *warden;
                                                                          });
                                          if (point != gmActorSpawn_.end())
                                          {
                                              warpAt    = point->position;
                                              warpCycle = entry.cycle;
                                              warden    = entry.wardenActorId;
                                          }
                                      };
                                      for (const auto& [id, entry] : behestSites_)
                                      {
                                          static_cast<void>(id);
                                          standsFor(entry);
                                      }
                                      for (const auto& run : previousBehests_)
                                      {
                                          standsFor(run);
                                      }
                                      if (warpAt && method != "visitBehest" && method != "claimBehestReward" && method != "endBehest")
                                      {
                                          return Value(false);
                                      }
                                      // The calls below run inside the Lua coroutine; hooks wait for the map tick.
                                      const BehestWardenHandlerScope inWarden(inBehestWardenHandler_);
                                      const BehestWarpOriginScope    fromWarp(behestWarpOrigin_, warpAt);
                                      const auto                     visit = VisitBehest(sessionId, static_cast<std::uint32_t>(*warden), now, method == "visitBehest");
                                      // A point serves only its own cycle's roster, even beside the camp's next cycle.
                                      if (warpAt && visit.cycle != warpCycle)
                                      {
                                          return Value(false);
                                      }
                                      if (method == "visitBehest" && arguments.size() == 1)
                                      {
                                          return Value::Table({
                                              { "cycle", static_cast<double>(visit.cycle) },
                                              { "remaining", static_cast<double>(visit.secondsRemaining) },
                                              { "registered", visit.registered },
                                              { "eligible", visit.eligible },
                                              { "reward", visit.reward },
                                              { "phase", static_cast<double>(visit.phase) },
                                              { "valid", visit.valid },
                                              { "cooldown", visit.cooldown },
                                              { "full", visit.full },
                                              { "placeNameId", static_cast<double>(visit.placeNameId) },
                                              { "recommendedLevel", static_cast<double>(visit.recommendedLevel) },
                                              { "returnAetheryteId", static_cast<double>(visit.returnAetheryteId) },
                                              { "early", visit.early },
                                              { "earlyRegistered", visit.earlyRegistered },
                                              { "nextRemaining", static_cast<double>(visit.nextRemaining) },
                                              { "wardenClassId", static_cast<double>(visit.wardenClassId) },
                                              { "siteLevel", static_cast<double>(visit.siteLevel) },
                                              { "level", static_cast<double>(visit.level) },
                                              { "participants", static_cast<double>(visit.participants) },
                                              { "startParticipants", static_cast<double>(visit.startParticipants) },
                                              { "clearSeconds", static_cast<double>(visit.clearSeconds) },
                                              { "uncleared", static_cast<double>(visit.uncleared) },
                                          });
                                      }
                                      // The reward amounts are non-negative integers that fit 32 bits.
                                      const auto rewardAt = [&](const std::size_t index) -> std::optional<BehestReward>
                                      {
                                          const auto gil        = unsignedArgument(arguments[index]);
                                          const auto experience = unsignedArgument(arguments[index + 1]);
                                          if (!gil || !experience || *gil > std::numeric_limits<std::uint32_t>::max() || *experience > std::numeric_limits<std::uint32_t>::max())
                                          {
                                              return std::nullopt;
                                          }
                                          return BehestReward{ static_cast<std::uint32_t>(*gil), static_cast<std::uint32_t>(*experience) };
                                      };
                                      if (method == "endBehest" && arguments.size() == 5)
                                      {
                                          const auto cycle   = unsignedArgument(arguments[1]);
                                          const auto choice  = unsignedArgument(arguments[2]);
                                          const auto reward  = rewardAt(3);
                                          const auto outcome = cycle && choice && reward && *choice <= 2
                                                                   ? EndBehest(sessionId, static_cast<std::uint32_t>(*warden), *cycle, now, static_cast<std::uint32_t>(*choice), *reward, warpAt.has_value())
                                                                   : BehestEndResult{};
                                          return Value::Table({ { "rewarded", outcome.rewarded }, { "returnFailed", outcome.returnFailed } });
                                      }
                                      if (method == "leaveBehest" && arguments.size() == 3)
                                      {
                                          const auto cycle = unsignedArgument(arguments[1]);
                                          const auto phase = unsignedArgument(arguments[2]);
                                          return Value(cycle && phase && *phase <= static_cast<std::uint64_t>(BehestPhase::Closed) &&
                                                       LeaveBehest(sessionId, static_cast<std::uint32_t>(*warden), *cycle, static_cast<BehestPhase>(*phase)));
                                      }
                                      if (method == "claimBehestReward" && arguments.size() == 4)
                                      {
                                          const auto cycle  = unsignedArgument(arguments[1]);
                                          const auto reward = rewardAt(2);
                                          return Value(cycle && reward && visit.cycle == *cycle &&
                                                       ClaimBehestReward(sessionId, static_cast<std::uint32_t>(*warden), *cycle, now, *reward));
                                      }
                                      if (method == "joinBehest" && arguments.size() == 2)
                                      {
                                          const auto cycle = unsignedArgument(arguments[1]);
                                          return Value(cycle && visit.cycle == *cycle &&
                                                       JoinBehest(sessionId, static_cast<std::uint32_t>(*warden), *cycle, now));
                                      }
                                      return Value(false);
                                  });
}

bool MapRuntime::ApplyLuaWorldManagerGmBehest(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    const MapSession* session = sessions_.GetSession(status.sessionId);
    if (!session || !session->character)
    {
        SetLuaActionFailure(result, status, "WorldManagerGmBehest");
        return false;
    }
    // Every outcome is a reply, so a refusal does not stop the caller's batch.
    const auto reply = [&](const std::uint32_t messageType, const std::string_view text)
    {
        if (!AppendCommandEcho(status.characterId, messageType, "[behest] ", text, result.clientSends))
        {
            result.error = MapRuntimeError::PacketBuildFailed;
            return false;
        }
        return true;
    };
    const auto refuse = [&](const std::string_view text)
    {
        return reply(protocol::map::kMessageTypeSystemError, text);
    };

    const std::uint64_t now = behestClock_ ? behestClock_() : CurrentMillisecondsUtc() / 1000;
    // The caller's own registration names the site; otherwise the nearest warden in reach does.
    std::uint32_t wardenId = 0;
    for (const auto& [id, candidate] : behestSites_)
    {
        if (std::any_of(candidate.participants.begin(), candidate.participants.end(), [&](const auto& member)
                        {
                            return sameParticipant(member, *session);
                        }))
        {
            wardenId = id;
            break;
        }
    }
    if (wardenId == 0 && scriptActorLookup_)
    {
        double nearest = kBehestAdmissionRadius * kBehestAdmissionRadius;
        for (const auto& entry : scriptActorLookup_->Entries())
        {
            const double dx       = session->character->position.x - entry.spawn.position.x;
            const double dz       = session->character->position.z - entry.spawn.position.z;
            const double distance = dx * dx + dz * dz;
            if (entry.spawn.className == "PopulaceRequestWarden" && entry.spawn.privateAreaName.empty() &&
                entry.spawn.zoneId == session->character->currentZoneId && distance <= nearest)
            {
                wardenId = entry.actorId;
                nearest  = distance;
            }
        }
    }
    if (wardenId == 0)
    {
        return refuse("No Behest warden within " + std::to_string(static_cast<int>(kBehestAdmissionRadius)) + " yalms.");
    }

    // The visit keeps every warden check: reach, public area, zone and class.
    const BehestVisit visit = VisitBehest(status.sessionId, wardenId, now);
    if (!visit.valid)
    {
        return refuse("That Behest warden cannot be visited from here.");
    }
    BehestSite&       site    = behestSites_.at(wardenId);
    const auto        seconds = std::to_string(visit.secondsRemaining) + " s";
    const auto* const warden  = scriptActorLookup_->FindByActorId(wardenId);
    const std::string label   = warden->spawn.customDisplayName   ? *warden->spawn.customDisplayName
                                : !warden->spawn.uniqueId.empty() ? warden->spawn.uniqueId
                                                                  : std::to_string(wardenId);

    if (action.message == "status")
    {
        constexpr std::array<std::string_view, 4> kPhaseNames = { "Entry", "Battle", "Reward", "Closed" };
        const auto                                yesNo       = [](const bool value)
        {
            return value ? "yes" : "no";
        };
        return reply(
            protocol::map::kMessageTypeSystem,
            "Phase " + std::string(kPhaseNames[static_cast<std::size_t>(visit.phase)]) + ", cycle " + std::to_string(visit.cycle) +
                ", " + seconds + " remaining, " + std::to_string(visit.participants) + " of " + std::to_string(kBehestMaxParticipants) +
                " registered. You are registered: " + yesNo(visit.registered) + ", cooldown: " + yesNo(visit.cooldown) +
                ", eligible: " + yesNo(visit.eligible) + ".");
    }
    if (action.message == "signup")
    {
        if (visit.eligible && JoinBehest(status.sessionId, wardenId, visit.cycle, now))
        {
            return reply(protocol::map::kMessageTypeSystem, "Registered at " + label + ". The entry window closes in " + seconds + ".");
        }
        // The visit flags give the reason, most specific first.
        const std::string_view why = visit.registered || visit.earlyRegistered           ? "you are already registered."
                                     : visit.phase != BehestPhase::Entry && !visit.early ? "it is outside the entry window."
                                     : visit.full                                        ? "the roster is full."
                                     : visit.cooldown                                    ? "you are in cooldown from your last Behest."
                                     : visit.level < visit.recommendedLevel              ? "your level is below the Behest minimum."
                                                                                         : "you are not ready to enter (zone-in, KO, class, content, party or trade state).";
        return refuse("Sign-up refused: " + std::string(why));
    }
    if (action.message == "start")
    {
        // The visit may describe an earlier cycle's encounter. The start needs this cycle's roster.
        if (findParticipant(site.participants, *session) == site.participants.end() || site.phase != BehestPhase::Entry)
        {
            return refuse("Start refused: you must be registered while the entry window is open.");
        }
        // The map tick starts a due Behest the same way, closing it when the start fails.
        if (!StartBehest(site, now))
        {
            RestoreBehestCooldowns(site.participants);
            CloseBehest(site);
            return refuse("The Behest at " + label + " could not start and was closed.");
        }
        return reply(protocol::map::kMessageTypeSystem, "Started the Behest at " + label + ".");
    }

    const bool          own    = findParticipant(site.participants, *session) != site.participants.end();
    const std::uint32_t others = static_cast<std::uint32_t>(site.participants.size()) - (own ? 1U : 0U);
    if (others != 0)
    {
        return refuse("Reset refused: " + std::to_string(others) + " other " + (others == 1 ? "player is" : "players are") + " registered.");
    }
    CloseBehest(site);
    return reply(
        protocol::map::kMessageTypeSystem,
        "Closed the Behest at " + label + ". Its next recruitment opens with the next cycle.");
}

bool MapRuntime::ProjectBehestDirector(MapSession& session, const MapDirectorState& director)
{
    MapRuntimeResult result;
    if (!AppendDirectorProjectionPackets(result, session, director, zoneRegistry_, result.clientSends))
    {
        return false;
    }
    AppendPendingSessionSends(session.sessionId, std::move(result.clientSends));
    return true;
}

} // namespace bahamut::map
