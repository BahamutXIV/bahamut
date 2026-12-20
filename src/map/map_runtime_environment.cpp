#include "map_runtime.h"

#include "actor/script/script_actors.h"
#include "battle/battle_entity.h"
#include "battle/combat_status.h"
#include "data/enums/music.h"
#include "data/enums/weather.h"
#include "environment/zone_weather.h"
#include "map_runtime_internal.h"
#include "map_settings.h"
#include "protocol/game/s2c/0x0005_set_map.h"
#include "protocol/game/s2c/0x000c_set_music.h"
#include "protocol/game/s2c/0x000d_set_weather.h"
#include "protocol/game/s2c/0x0010_set_dalamud.h"
#include "protocol/game/s2c/0x00cb_remove_actor.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/sub_packet.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <functional>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::AppendEventPacket;
using runtime_detail::DolRandomInt;
using runtime_detail::HasPublicPresentation;
using runtime_detail::QueuePublicWeatherChange;
using runtime_detail::ResetSessionPresentation;
using runtime_detail::SessionMusic;
using runtime_detail::SessionWeather;

namespace runtime_detail
{

bool HasPublicPresentation(const MapSession& session)
{
    return session.character.has_value() &&
           !session.character->currentPrivateArea.has_value() &&
           session.character->currentPrivateAreaType == 0 &&
           session.character->currentContentInstanceId == 0 &&
           !session.contentParticipation.has_value();
}

void ResetSessionPresentation(MapSession& session, const std::uint32_t zoneId)
{
    session.presentationZoneId = zoneId;
    session.contentWeather.reset();
    session.personalWeather.reset();
    session.contentMusic.reset();
    session.personalMusic.reset();
}

std::uint16_t SessionWeather(const MapSession& session, const std::uint32_t zoneId, const std::uint16_t publicWeather)
{
    return ResolveZoneWeather(publicWeather, std::nullopt, session.presentationZoneId == zoneId ? session.contentWeather : std::nullopt, session.presentationZoneId == zoneId ? session.personalWeather : std::nullopt);
}

std::uint16_t SessionMusic(const MapSession& session, const std::uint32_t zoneId, const std::uint16_t publicMusic)
{
    if (session.presentationZoneId == zoneId)
    {
        return session.personalMusic.value_or(session.contentMusic.value_or(publicMusic));
    }
    return publicMusic;
}

void QueuePublicWeatherChange(MapRuntime& runtime, const std::uint32_t zoneId, const std::uint16_t before, const std::uint16_t after)
{
    if (before == after)
    {
        return;
    }
    // A dispatched arrival can receive corrections before ZoneInComplete.
    for (const auto sessionId : runtime.Players().SessionsInZone(zoneId))
    {
        auto* session = runtime.Sessions().GetSession(sessionId);
        if (session == nullptr || session->zoneId != zoneId || !HasPublicPresentation(*session) ||
            (!session->zoneInComplete && (!session->pendingZoneIn.has_value() || session->pendingZoneIn->zoneId != zoneId)) || session->updatesLocked)
        {
            continue;
        }
        if (runtime.IsNormalWeatherZone(zoneId))
        {
            session->personalWeather.reset();
        }
        const auto weather = SessionWeather(*session, zoneId, after);
        if (SessionWeather(*session, zoneId, before) == weather)
        {
            continue;
        }
        auto packet = protocol::map::BuildSetWeatherPacket(session->character->id, weather, runtime.IsNormalWeatherZone(zoneId) ? kPublicWeatherTransitionSeconds : ArrivalWeatherTransition());
        if (packet.has_value())
        {
            packet->header.targetId = sessionId;
            runtime.AppendPendingSessionSends(sessionId, { std::move(*packet) });
        }
    }
}

} // namespace runtime_detail

namespace
{

bool matchesPrivateArea(const MapSession& session, const std::uint32_t zoneId, const MapBroadcastScope& scope)
{
    // Same identity as ReceivesBroadcastScope, so arrivals and live receivers agree; public sessions never match.
    if (!session.character || HasPublicPresentation(session) ||
        (scope.contentGroupId.has_value() && *scope.contentGroupId != session.currentContentGroupId))
    {
        return false;
    }
    return session.character->EffectiveZoneId() == zoneId &&
           session.character->currentPrivateArea == scope.privateArea &&
           session.character->currentPrivateAreaType == scope.privateAreaType &&
           session.character->currentContentInstanceId == scope.contentInstanceId;
}

} // namespace

AllSaintsWakeClockSample MapRuntime::AllSaintsWakeNow() const
{
    if (allSaintsWakeClock_)
    {
        return allSaintsWakeClock_();
    }
    const auto now     = std::chrono::system_clock::now();
    const auto seconds = std::chrono::system_clock::to_time_t(now);
    std::tm    local{};
#ifdef _WIN32
    const bool valid = localtime_s(&local, &seconds) == 0;
#else
    const bool valid = localtime_r(&seconds, &local) != nullptr;
#endif
    if (!valid)
    {
        ShowErrorFmt("All Saints' Wake local time conversion failed; disabling the event");
        return { 0, 0, 0 };
    }
    const auto unixMillis = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count());
    return { unixMillis, local.tm_mon + 1, local.tm_mday };
}

void MapRuntime::StartAllSaintsWake()
{
    if (luaRuntime_ == nullptr)
    {
        return;
    }
    const auto definition = luaRuntime_->AllSaintsWakePolicy();
    if (!definition)
    {
        return;
    }
    static_cast<void>(LoadAllSaintsWakeModeFromProcessSettings());
    allSaintsWakeDefinition_ = *definition;
    allSaintsWakeStarted_    = true;
    // Construction publishes presentation without querying the population catalog.
    const auto clock = AllSaintsWakeNow();
    ApplyAllSaintsWakeState(clock.localMonth == 0 ? AllSaintsWakeState{} : luaRuntime_->EvaluateAllSaintsWake(AllSaintsWakeModeName(ActiveMapSettings().allSaintsWake), clock), clock.unixMillis);
    luaRuntime_->SetAllSaintsWakeHandler(
        [this](const AllSaintsWakeRequest& request)
        {
            return ApplyAllSaintsWakeOperation(request);
        },
        [this]()
        {
            return allSaintsWakeState_;
        });
}

const AllSaintsWakeState& MapRuntime::AllSaintsWake() const noexcept
{
    return allSaintsWakeState_;
}

const AllSaintsWakeDefinition& MapRuntime::AllSaintsWakePolicy() const noexcept
{
    return allSaintsWakeDefinition_;
}

void MapRuntime::SetAllSaintsWakeClock(AllSaintsWakeClock clock)
{
    allSaintsWakeClock_ = std::move(clock);
}

void MapRuntime::SetAllSaintsWakeRandom(std::function<std::uint32_t(std::uint32_t)> random)
{
    allSaintsWakeRandom_ = std::move(random);
}

void MapRuntime::ReconcileAllSaintsWake()
{
    if (!allSaintsWakeStarted_)
    {
        return;
    }
    const auto clock = AllSaintsWakeNow();
    if (clock.localMonth == 0)
    {
        ApplyAllSaintsWakeState({}, clock.unixMillis);
        ReconcileAllSaintsWakePopulation(clock.unixMillis);
        return;
    }
    ApplyAllSaintsWakeState(luaRuntime_->EvaluateAllSaintsWake(
                                AllSaintsWakeModeName(ActiveMapSettings().allSaintsWake), clock),
                            clock.unixMillis);
    ReconcileAllSaintsWakePopulation(clock.unixMillis);
}

void MapRuntime::ApplyAllSaintsWakeState(AllSaintsWakeState state, const std::uint64_t /*nowMillis*/)
{
    if (allSaintsWakeState_.generation != 0 &&
        state.active == allSaintsWakeState_.active && state.night == allSaintsWakeState_.night)
    {
        return;
    }
    if (state.active && !allSaintsWakeState_.active)
    {
        allSaintsWakeClassesRetryAtMillis_.reset();
        allSaintsWakeClasses_.clear();
        allSaintsWakeFailedClasses_.clear();
        allSaintsWakeFailedCities_.clear();
    }
    state.generation    = allSaintsWakeState_.generation + 1;
    allSaintsWakeState_ = state;
    ReconcileAllSaintsWakePresentation();
    luaRuntime_->PublishAllSaintsWakeState(allSaintsWakeState_);
}

void MapRuntime::StopAllSaintsWake()
{
    if (!allSaintsWakeStarted_)
    {
        return;
    }
    ApplyAllSaintsWakeState({}, 0);
    ReconcileAllSaintsWakePopulation(0);
    allSaintsWakeStarted_ = false;
}

bool MapRuntime::IsAllSaintsWakeZone(const std::uint32_t zoneId) const noexcept
{
    const auto* zone = zoneRegistry_.GetZone(zoneId);
    if (zone == nullptr || zone->isIsolated || zone->isInstanceRaid)
    {
        return false;
    }
    return std::any_of(allSaintsWakeDefinition_.cities.begin(), allSaintsWakeDefinition_.cities.end(), [zoneId](const auto& city)
                       {
                           return city.zones[0] == zoneId || city.zones[1] == zoneId;
                       });
}

const WeatherRotation* MapRuntime::NormalWeatherGroupForZone(const std::uint32_t zoneId) const noexcept
{
    const auto* zone = zoneRegistry_.GetZone(zoneId);
    if (zone == nullptr)
    {
        return nullptr;
    }
    const auto found = std::find_if(normalWeatherGroups_.begin(), normalWeatherGroups_.end(), [&](const auto& group)
                                    {
                                        return group.Region() == zone->regionId && group.Contains(zoneId);
                                    });
    return found != normalWeatherGroups_.end() ? &*found : nullptr;
}

bool MapRuntime::IsNormalWeatherZone(const std::uint32_t zoneId) const noexcept
{
    return NormalWeatherGroupForZone(zoneId) != nullptr;
}

std::uint16_t MapRuntime::SelectNormalWeather(const std::uint32_t zoneId, const std::uint64_t unixMillis) const noexcept
{
    const auto* group = NormalWeatherGroupForZone(zoneId);
    return group != nullptr ? group->Select(zoneId, unixMillis) : 8001U;
}

std::uint16_t MapRuntime::NormalZoneWeather(const std::uint32_t zoneId) const noexcept
{
    if (IsNormalWeatherZone(zoneId))
    {
        const auto scheduled = scheduledZoneWeather_.find(zoneId);
        if (scheduled != scheduledZoneWeather_.end())
        {
            return scheduled->second;
        }
        const auto nowMillis = weatherUnixMillis_ ? *weatherUnixMillis_ : AllSaintsWakeNow().unixMillis;
        return SelectNormalWeather(zoneId, nowMillis);
    }
    const auto found = zoneWeather_.find(zoneId);
    return found != zoneWeather_.end() ? found->second : ArrivalWeatherId();
}

void MapRuntime::SetNormalZoneWeather(const std::uint32_t zoneId, const std::uint16_t weatherId)
{
    if (zoneRegistry_.GetZone(zoneId) != nullptr)
    {
        const auto before = PublicZoneWeather(zoneId);
        if (IsNormalWeatherZone(zoneId))
        {
            scheduledZoneWeather_[zoneId] = weatherId;
        }
        else
        {
            zoneWeather_[zoneId] = weatherId;
        }
        const auto after = PublicZoneWeather(zoneId);
        if (IsNormalWeatherZone(zoneId))
        {
            zoneWeather_[zoneId] = after;
        }
        QueuePublicWeatherChange(*this, zoneId, before, after);
    }
}

std::uint16_t MapRuntime::PublicZoneWeather(const std::uint32_t zoneId, const std::optional<std::uint64_t> unixMillis) const noexcept
{
    const auto found        = allSaintsWakeWeather_.find(zoneId);
    const auto zoneOverride = zoneWeatherOverrides_.find(zoneId);
    auto       normal       = IsNormalWeatherZone(zoneId) && unixMillis ? SelectNormalWeather(zoneId, *unixMillis) : NormalZoneWeather(zoneId);
    if (IsNormalWeatherZone(zoneId) && ActiveMapSettings().arrivalWeatherDalamud)
    {
        normal = protocol::map::kSetWeatherDalamud;
    }
    return ResolveZoneWeather(normal,
                              found != allSaintsWakeWeather_.end() ? std::optional(found->second) : std::nullopt,
                              std::nullopt,
                              std::nullopt,
                              zoneOverride != zoneWeatherOverrides_.end() ? std::optional(zoneOverride->second) : std::nullopt);
}

void MapRuntime::ReconcileZoneWeather(const std::uint32_t zoneId, const std::uint64_t nowMillis)
{
    ReconcilePrivateAreaWeather(zoneId);
    if (!IsNormalWeatherZone(zoneId))
    {
        return;
    }
    weatherUnixMillis_            = nowMillis;
    scheduledZoneWeather_[zoneId] = SelectNormalWeather(zoneId, nowMillis);
    const auto found              = zoneWeather_.find(zoneId);
    const auto after              = PublicZoneWeather(zoneId);
    const auto before             = found != zoneWeather_.end() ? found->second : after;
    zoneWeather_[zoneId]          = after;
    QueuePublicWeatherChange(*this, zoneId, before, after);
    if (before != after)
    {
        ReconcileAmbientMobSpawns(nowMillis);
    }
}

void MapRuntime::ClearZoneWeatherOverride(const std::uint32_t zoneId)
{
    if (zoneWeatherOverrides_.erase(zoneId) != 0)
    {
        ReconcileZoneWeather(zoneId, AllSaintsWakeNow().unixMillis);
    }
}

bool MapRuntime::HasPrivateAreaWeatherMembers(const PrivateAreaWeather& weather) const
{
    for (const auto sessionId : players_.SessionsInZone(weather.zoneId))
    {
        const auto* session = sessions_.GetSession(sessionId);
        // Zone-in resets presentation before selection, so a new occupant cannot revive an empty area's weather.
        if (session != nullptr && matchesPrivateArea(*session, weather.zoneId, weather.scope) &&
            session->presentationZoneId == weather.zoneId && session->contentWeather == weather.weatherId)
        {
            return true;
        }
    }
    return false;
}

std::optional<std::uint16_t> MapRuntime::PrivateAreaWeatherForSession(const MapSession& session, const std::uint32_t zoneId) const
{
    for (const auto& weather : privateAreaWeather_)
    {
        if (weather.zoneId == zoneId && matchesPrivateArea(session, zoneId, weather.scope) && HasPrivateAreaWeatherMembers(weather))
        {
            return weather.weatherId;
        }
    }
    return std::nullopt;
}

void MapRuntime::ReconcilePrivateAreaWeather(const std::uint32_t zoneId)
{
    std::erase_if(privateAreaWeather_, [this, zoneId](const auto& weather)
                  {
                      return weather.zoneId == zoneId && !HasPrivateAreaWeatherMembers(weather);
                  });
}

std::uint16_t MapRuntime::SessionZoneWeather(const MapSession& session, const std::uint32_t zoneId) const noexcept
{
    const auto broad = HasPublicPresentation(session) ? PublicZoneWeather(zoneId, IsNormalWeatherZone(zoneId) ? std::optional(AllSaintsWakeNow().unixMillis) : std::nullopt)
                                                      : PrivateAreaWeatherForSession(session, zoneId).value_or(IsNormalWeatherZone(zoneId) ? ArrivalWeatherId() : NormalZoneWeather(zoneId));
    return SessionWeather(session, zoneId, broad);
}

std::uint16_t MapRuntime::PublicZoneMusic(const std::uint32_t zoneId, const bool night) const noexcept
{
    const auto found = allSaintsWakeMusic_.find(zoneId);
    if (found != allSaintsWakeMusic_.end())
    {
        return found->second;
    }
    const auto* zone = zoneRegistry_.GetZone(zoneId);
    return zone != nullptr ? (night ? zone->nightMusic : zone->dayMusic) : 0;
}

std::uint16_t MapRuntime::CurrentContextMusic(
    const CharacterCore*   character,
    const ZonePrivateArea* privateArea,
    const std::uint16_t    fallback) noexcept
{
    if (character != nullptr && character->actorState == protocol::map::kSetActorStateMounted)
    {
        if (character->chocobo.rentalExpireTime != 0)
        {
            return static_cast<std::uint16_t>(MusicSongId::BoDown);
        }
        if (character->chocobo.mountState == kCharacterMountStateChocobo)
        {
            return static_cast<std::uint16_t>(MusicSongId::EorzeaDeChocobo);
        }
        return static_cast<std::uint16_t>(MusicSongId::TheRidersBoon);
    }
    if (privateArea != nullptr && privateArea->dayMusic != 0)
    {
        return privateArea->dayMusic;
    }
    return fallback;
}

std::uint16_t MapRuntime::CurrentContextMusic(
    const MapSession& session, const std::uint32_t zoneId, const bool includeMount) const
{
    const auto*            character   = session.character.has_value() ? &*session.character : nullptr;
    const ZonePrivateArea* privateArea = nullptr;
    if (character != nullptr && character->currentPrivateArea.has_value() && zonePrivateAreaRegistry_ != nullptr)
    {
        privateArea = zonePrivateAreaRegistry_->GetPrivateArea(
            zoneId, *character->currentPrivateArea, character->currentPrivateAreaType);
    }
    const auto*   zone     = zoneRegistry_.GetZone(zoneId);
    std::uint16_t fallback = HasPublicPresentation(session) ? PublicZoneMusic(zoneId, false)
                                                            : (zone != nullptr ? zone->dayMusic : 0);
    // Content music outranks the private-area track; the fallback then carries it.
    if (session.presentationZoneId == zoneId && session.contentMusic.has_value())
    {
        fallback    = *session.contentMusic;
        privateArea = nullptr;
    }
    return CurrentContextMusic(includeMount ? character : nullptr, privateArea, fallback);
}

void MapRuntime::ReconcileAllSaintsWakePresentation()
{
    const auto previousWeather = allSaintsWakeWeather_;
    const auto previousMusic   = allSaintsWakeMusic_;
    allSaintsWakeWeather_.clear();
    allSaintsWakeMusic_.clear();
    if (allSaintsWakeState_.active)
    {
        for (const auto& city : allSaintsWakeDefinition_.cities)
        {
            for (const auto zoneId : city.zones)
            {
                if (IsAllSaintsWakeZone(zoneId))
                {
                    allSaintsWakeWeather_[zoneId] = allSaintsWakeDefinition_.weatherId;
                    allSaintsWakeMusic_[zoneId]   = allSaintsWakeDefinition_.musicId;
                }
            }
        }
    }

    for (const auto& city : allSaintsWakeDefinition_.cities)
    {
        for (const auto zoneId : city.zones)
        {
            if (!IsAllSaintsWakeZone(zoneId))
            {
                continue;
            }
            const auto oldWeather = previousWeather.find(zoneId);
            if (IsNormalWeatherZone(zoneId))
            {
                ReconcileZoneWeather(zoneId, weatherUnixMillis_ ? *weatherUnixMillis_ : AllSaintsWakeNow().unixMillis);
            }
            else
            {
                QueuePublicWeatherChange(*this, zoneId, oldWeather != previousWeather.end() ? oldWeather->second : NormalZoneWeather(zoneId), PublicZoneWeather(zoneId));
            }
            const auto  oldMusic = previousMusic.find(zoneId);
            const auto* zone     = zoneRegistry_.GetZone(zoneId);
            const auto  before   = oldMusic != previousMusic.end() ? oldMusic->second : zone->dayMusic;
            const auto  after    = PublicZoneMusic(zoneId, false);
            for (const auto sessionId : players_.SessionsInZone(zoneId))
            {
                const auto* session = sessions_.GetSession(sessionId);
                if (session == nullptr || session->zoneId != zoneId || !HasPublicPresentation(*session) ||
                    (!session->zoneInComplete && (!session->pendingZoneIn.has_value() || session->pendingZoneIn->zoneId != zoneId)) || session->updatesLocked || session->battleMusicPlaying ||
                    std::any_of(session->directors.begin(), session->directors.end(), [](const MapDirectorState& director)
                                {
                                    return director.guildleve.has_value();
                                }) ||
                    session->character->actorState == protocol::map::kSetActorStateMounted || SessionMusic(*session, zoneId, before) == SessionMusic(*session, zoneId, after))
                {
                    continue;
                }
                auto packet = protocol::map::BuildSetMusicPacket(session->character->id,
                                                                 SessionMusic(*session, zoneId, after),
                                                                 protocol::map::kSetMusicEffectFadeIn);
                if (packet.has_value())
                {
                    packet->header.targetId = sessionId;
                    AppendPendingSessionSends(sessionId, { std::move(*packet) });
                }
            }
        }
    }
}

void MapRuntime::RemoveAllSaintsWakeActor(const std::uint32_t actorId, const bool refreshLookup)
{
    if (!allSaintsWakeActors_.contains(actorId))
    {
        return;
    }
    const auto packet = protocol::map::BuildRemoveActorPacket(actorId);
    if (!packet.has_value())
    {
        return;
    }
    RemoveActorFromStreams(actorId, &*packet);
    std::erase_if(forcedInstanceActorSpawn_, [actorId](const auto& actor)
                  {
                      return actor.actorId == actorId;
                  });
    gmActorPositionOverrides_.erase(actorId);
    allSaintsWakeActors_.erase(actorId);
    if (refreshLookup)
    {
        RefreshAllSaintsWakeActorLookup();
    }
}

void MapRuntime::RefreshAllSaintsWakeActorLookup()
{
    std::vector<MapLuaStaticActorEntry> entries;
    for (const auto& [actorId, actor] : allSaintsWakeActors_)
    {
        const auto&            definition = actor.definition;
        MapLuaStaticActorEntry entry;
        entry.actorId        = actorId;
        entry.actorName      = definition.uniqueId;
        entry.actorClassId   = definition.actorClassId;
        entry.classPath      = definition.classPath;
        entry.className      = definition.className;
        entry.hasPosition    = true;
        entry.position       = definition.position;
        entry.sourceIdentity = definition.registrationGeneration;
        entries.push_back(std::move(entry));
    }
    std::sort(entries.begin(), entries.end(), [](const auto& first, const auto& second)
              {
                  return first.actorId < second.actorId;
              });
    luaRuntime_->SetAllSaintsWakeActors(std::move(entries));
}

void MapRuntime::ReconcileAllSaintsWakePopulation(const std::uint64_t nowMillis)
{
    std::vector<std::uint64_t> claims;
    for (const auto& [id, claim] : allSaintsWakeClaims_)
    {
        const auto* owner     = sessions_.FindSessionByCharacterId(claim.request.characterId);
        const bool  sameOwner = owner && owner->sessionId == claim.request.sessionId &&
                                owner->registrationGeneration == claim.request.sessionGeneration;
        if ((claim.granted && !claim.published) ||
            (claim.before && (claim.resultCode == InventorySaveResult::Unknown || !sameOwner || !owner->questOutcomeSaving)))
        {
            claims.push_back(id);
        }
    }
    for (const auto id : claims)
    {
        static_cast<void>(RecoverAllSaintsWakeClaim(id));
    }
    std::vector<std::uint32_t> despawned;
    for (auto& [actorId, actor] : allSaintsWakeActors_)
    {
        const bool finished = std::any_of(allSaintsWakeClaims_.begin(), allSaintsWakeClaims_.end(), [&](const auto& entry)
                                          {
                                              const auto& claim = entry.second;
                                              return claim.request.operation == AllSaintsWakeOperation::ClaimImp &&
                                                     claim.request.actorId == actorId && claim.request.actorGeneration == actor.definition.registrationGeneration &&
                                                     (claim.retiring || (!claim.before && nowMillis >= claim.expiresAtMillis));
                                          });
        if (!allSaintsWakeState_.active || (!allSaintsWakeState_.night && (actor.slot != 0 || actor.basket)) ||
            (actor.basket && nowMillis >= actor.expiresAtMillis) || finished)
        {
            bool waiting = false;
            for (const auto id : players_.SessionsInZone(actor.definition.zoneId))
            {
                auto* session = sessions_.GetSession(id);
                // Runner offers retain their stale-authority continuation after removal.
                if (session && session->currentEventOwner == actorId && (actor.slot != 0 || actor.basket))
                {
                    if (actor.respawnAtMillis == 0)
                    {
                        actor.respawnAtMillis = nowMillis + allSaintsWakeDefinition_.impFinalizeDelayMillis;
                    }
                    if (nowMillis < actor.respawnAtMillis)
                    {
                        waiting = true;
                    }
                    else
                    {
                        auto ended = EndCurrentEvent(id);
                        if (!ended.Succeeded())
                        {
                            waiting = true;
                        }
                        AppendPendingSessionSends(id, std::move(ended.clientSends));
                    }
                }
            }
            if (waiting)
            {
                continue;
            }
            despawned.push_back(actorId);
        }
        else
        {
            actor.eventGeneration = allSaintsWakeState_.generation;
        }
    }
    for (const auto actorId : despawned)
    {
        RemoveAllSaintsWakeActor(actorId, false);
    }
    std::erase_if(allSaintsWakeClaims_, [&](const auto& entry)
                  {
                      const auto& claim = entry.second;
                      if (claim.before || (claim.resultCode == InventorySaveResult::Unknown && !claim.retiring))
                      {
                          return false;
                      }
                      if (claim.request.operation == AllSaintsWakeOperation::ClaimImp)
                      {
                          const auto actor      = allSaintsWakeActors_.find(claim.request.actorId);
                          const auto basket     = allSaintsWakeActors_.find(claim.basketActorId);
                          const bool actorGone  = actor == allSaintsWakeActors_.end() || actor->second.definition.registrationGeneration != claim.request.actorGeneration;
                          const bool basketGone = basket == allSaintsWakeActors_.end() || basket->second.definition.registrationGeneration != claim.basketGeneration;
                          return actorGone && (!claim.granted || (claim.published && basketGone));
                      }
                      if (claim.request.operation == AllSaintsWakeOperation::SearchBasket)
                      {
                          const auto actor = allSaintsWakeActors_.find(claim.request.actorId);
                          return actor == allSaintsWakeActors_.end() || actor->second.definition.registrationGeneration != claim.request.actorGeneration;
                      }
                      const auto* session = sessions_.GetSession(claim.request.sessionId);
                      return !session || session->registrationGeneration != claim.request.sessionGeneration ||
                             session->allSaintsWakeEventGeneration != claim.request.interactionGeneration ||
                             session->currentEventOwner == 0;
                  });
    if (!allSaintsWakeState_.active)
    {
        if (!despawned.empty())
        {
            RefreshAllSaintsWakeActorLookup();
        }
        return;
    }

    if (allSaintsWakeClasses_.empty())
    {
        constexpr std::uint64_t kCatalogRetryIntervalMillis = 5 * 60 * 1000U;
        if (allSaintsWakeClassesRetryAtMillis_)
        {
            // A backward clock step must not defer recovery beyond one interval.
            *allSaintsWakeClassesRetryAtMillis_ = std::min(*allSaintsWakeClassesRetryAtMillis_, nowMillis + kCatalogRetryIntervalMillis);
            if (nowMillis < *allSaintsWakeClassesRetryAtMillis_)
            {
                return;
            }
        }
        std::vector<std::uint32_t> classes{ allSaintsWakeDefinition_.basketClassId };
        for (const auto& city : allSaintsWakeDefinition_.cities)
        {
            classes.push_back(city.runnerClassId);
            classes.insert(classes.end(), city.disguiseClasses.begin(), city.disguiseClasses.end());
        }
        QueryScriptActors query;
        auto              metadata = query.GetActorClassDefinitions(classes);
        if (!metadata.Succeeded())
        {
            allSaintsWakeClassesRetryAtMillis_ = nowMillis + kCatalogRetryIntervalMillis;
            std::string classIds;
            for (const auto classId : classes)
            {
                if (!classIds.empty())
                {
                    classIds += ",";
                }
                classIds += std::to_string(classId);
            }
            ShowWarningFmt("All Saints' Wake catalog load failed: classIds={} error={}", classIds, metadata.dbStatus.message);
            return;
        }
        allSaintsWakeClassesRetryAtMillis_.reset();
        allSaintsWakeClasses_ = std::move(metadata.definitions);
    }

    const auto findSlot = [&](const std::size_t cityIndex, const std::uint32_t slot)
    {
        return std::find_if(allSaintsWakeActors_.begin(), allSaintsWakeActors_.end(), [&](const auto& entry)
                            {
                                return entry.second.cityIndex == cityIndex && entry.second.slot == slot &&
                                       !entry.second.basket && entry.second.privateViewerId == 0;
                            });
    };
    std::unordered_set<std::uint32_t> addedZones;
    for (std::size_t cityIndex = 0; cityIndex < allSaintsWakeDefinition_.cities.size(); ++cityIndex)
    {
        const auto&                city = allSaintsWakeDefinition_.cities[cityIndex];
        std::vector<std::uint32_t> missingClasses;
        if (IsAllSaintsWakeZone(city.runnerZoneId) && findSlot(cityIndex, 0) == allSaintsWakeActors_.end())
        {
            missingClasses.push_back(city.runnerClassId);
        }
        if (allSaintsWakeState_.night && IsAllSaintsWakeZone(city.impZoneId))
        {
            for (std::uint32_t slot = 1; slot <= city.impSlots; ++slot)
            {
                if (findSlot(cityIndex, slot) == allSaintsWakeActors_.end())
                {
                    missingClasses.push_back(city.disguiseClasses[(slot - 1) % city.disguiseClasses.size()]);
                }
            }
        }
        if (missingClasses.empty())
        {
            continue;
        }
        const auto spawn = [&](const std::uint32_t classId, const std::uint32_t zoneId, const std::uint32_t slot, const std::size_t homeIndex, const CharacterPosition& position, std::string uniqueId)
        {
            const auto source = std::find_if(allSaintsWakeClasses_.begin(), allSaintsWakeClasses_.end(), [classId](const auto& definition)
                                             {
                                                 return definition.actorClassId == classId;
                                             });
            if (source == allSaintsWakeClasses_.end())
            {
                if (allSaintsWakeFailedClasses_.insert(classId).second)
                {
                    ShowWarningFmt("All Saints' Wake spawn class missing: classId={} city={} zoneId={}", classId, cityIndex, zoneId);
                }
                return;
            }
            auto definition        = *source;
            definition.actorNumber = kAllSaintsWakeActorNumberBase +
                                     static_cast<std::uint32_t>(cityIndex) * kAllSaintsWakeCityActorNumberCount + slot;
            definition.actorId     = MakeNpcActorId(zoneId, definition.actorNumber);
            while (allSaintsWakeActors_.contains(definition.actorId) ||
                   std::any_of(allSaintsWakeClaims_.begin(), allSaintsWakeClaims_.end(), [&](const auto& entry)
                               {
                                   return entry.second.basketActorId == definition.actorId;
                               }))
            {
                ++definition.actorNumber;
                if (definition.actorNumber >= kAllSaintsWakeActorNumberBase + (cityIndex + 1) * kAllSaintsWakeCityActorNumberCount)
                {
                    return;
                }
                definition.actorId = MakeNpcActorId(zoneId, definition.actorNumber);
            }
            definition.registrationGeneration = nextAllSaintsWakeActorGeneration_++;
            definition.uniqueId               = std::move(uniqueId);
            definition.zoneId                 = zoneId;
            definition.zoneName               = zoneRegistry_.GetZone(zoneId)->zoneName;
            definition.position               = position;
            if (!BuildScriptActorSpawnAndInitPlan(definition).Succeeded())
            {
                if (allSaintsWakeFailedClasses_.insert(classId).second)
                {
                    ShowWarningFmt("All Saints' Wake spawn plan failed: classId={} city={} zoneId={}", classId, cityIndex, zoneId);
                }
                return;
            }
            allSaintsWakeFailedClasses_.erase(classId);
            AllSaintsWakeActor actor;
            actor.definition      = definition;
            actor.eventGeneration = allSaintsWakeState_.generation;
            actor.cityIndex       = cityIndex;
            actor.slot            = slot;
            actor.homeIndex       = homeIndex;
            forcedInstanceActorSpawn_.push_back(definition);
            allSaintsWakeActors_.emplace(definition.actorId, std::move(actor));
            addedZones.insert(zoneId);
        };
        if (IsAllSaintsWakeZone(city.runnerZoneId) && findSlot(cityIndex, 0) == allSaintsWakeActors_.end())
        {
            spawn(city.runnerClassId, city.runnerZoneId, 0, 0, city.runnerHome, city.runnerName);
        }
        if (!allSaintsWakeState_.night || !IsAllSaintsWakeZone(city.impZoneId) || allSaintsWakeFailedCities_.contains(cityIndex))
        {
            continue;
        }

        std::vector<std::size_t> choices;
        for (std::size_t home = 0; home < city.homes.size(); ++home)
        {
            choices.push_back(home);
        }
        for (std::size_t count = choices.size(); count > 1; --count)
        {
            const auto upper = static_cast<std::uint32_t>(count);
            const auto draw  = allSaintsWakeRandom_ ? allSaintsWakeRandom_(upper) : static_cast<std::uint32_t>(DolRandomInt(0, static_cast<int>(upper - 1)));
            std::swap(choices[count - 1], choices[draw % upper]);
        }
        std::vector<std::size_t>   pack;
        std::vector<std::uint32_t> slots;
        for (std::uint32_t slot = 1; slot <= city.impSlots; ++slot)
        {
            const auto found = findSlot(cityIndex, slot);
            if (found == allSaintsWakeActors_.end())
            {
                slots.push_back(slot);
            }
        }
        const auto separated = [](const CharacterPosition& first, const CharacterPosition& second, const double minimum)
        {
            const double dx = first.x - second.x;
            const double dz = first.z - second.z;
            return dx * dx + dz * dz >= minimum * minimum;
        };
        // Reserve a complete separated pack before spawning, so a greedy draw cannot strand a slot.
        const auto search = [&](auto&& self, const std::size_t start) -> bool
        {
            if (pack.size() == slots.size())
            {
                return true;
            }
            for (std::size_t index = start; index < choices.size(); ++index)
            {
                const auto  home     = choices[index];
                const auto& position = city.homes[home].imp;
                const bool  occupied = std::any_of(allSaintsWakeActors_.begin(), allSaintsWakeActors_.end(), [&](const auto& entry)
                                                   {
                                                      const auto& other = entry.second;
                                                      return other.cityIndex == cityIndex && (other.slot != 0 || other.basket) &&
                                                             (other.homeIndex == home || !separated(position, other.definition.position, other.basket ? allSaintsWakeDefinition_.minimumBasketDistance : allSaintsWakeDefinition_.minimumImpDistance));
                                                   });
                if (occupied || std::any_of(pack.begin(), pack.end(), [&](const auto selected)
                                            {
                                                return !separated(position, city.homes[selected].imp, allSaintsWakeDefinition_.minimumImpDistance);
                                            }))
                {
                    continue;
                }
                pack.push_back(home);
                if (self(self, index + 1))
                {
                    return true;
                }
                pack.pop_back();
            }
            return false;
        };
        if (search(search, 0))
        {
            for (std::size_t index = 0; index < slots.size(); ++index)
            {
                const auto slot = slots[index];
                spawn(city.disguiseClasses[(slot - 1) % city.disguiseClasses.size()], city.impZoneId, slot, pack[index], city.homes[pack[index]].imp, "Halloween_Imp_" + std::to_string(cityIndex) + "_" + std::to_string(slot));
            }
        }
        else
        {
            // The exhaustive search is deterministic for fixed homes and separation policy; retry on activation.
            if (allSaintsWakeClaims_.empty())
            {
                allSaintsWakeFailedCities_.insert(cityIndex);
                ShowWarningFmt("All Saints' Wake imp separation impossible: city={} zoneId={}", cityIndex, city.impZoneId);
            }
        }
    }
    if (!addedZones.empty() || !despawned.empty())
    {
        RefreshAllSaintsWakeActorLookup();
    }
    for (const auto zoneId : addedZones)
    {
        for (const auto sessionId : players_.SessionsInZone(zoneId))
        {
            auto* session = sessions_.GetSession(sessionId);
            if (session == nullptr || session->zoneId != zoneId || !session->zoneInComplete || session->updatesLocked ||
                !HasPublicPresentation(*session))
            {
                continue;
            }
            MapRuntimeResult result;
            static_cast<void>(StreamNearbyZoneActors(result, *session));
            AppendPendingSessionSends(sessionId, std::move(result.clientSends));
        }
    }
}

bool MapRuntime::IsCurrentAllSaintsWakeActor(const AllSaintsWakeRequest& request, const std::optional<std::uint32_t> actorClassId) const
{
    const auto found = allSaintsWakeActors_.find(request.actorId);
    return allSaintsWakeState_.active && request.eventGeneration == allSaintsWakeState_.generation &&
           found != allSaintsWakeActors_.end() &&
           (!actorClassId || found->second.definition.actorClassId == *actorClassId) &&
           found->second.definition.registrationGeneration == request.actorGeneration &&
           found->second.definition.zoneId == request.zoneId && IsAllSaintsWakeZone(request.zoneId);
}

EventRuntimeResult MapRuntime::SetDalamud(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint8_t  dalamudLevel)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetDalamudPacket(actorId, dalamudLevel);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetMusic(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint16_t musicId,
    std::uint16_t musicTrackMode)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetMusicPacket(actorId, musicId, musicTrackMode);
    if (!packet.has_value())
    {
        result.error = EventRuntimeError::PacketBuildFailed;
        return result;
    }

    if (session->presentationZoneId != session->zoneId)
    {
        ResetSessionPresentation(*session, session->zoneId);
    }
    session->personalMusic = musicId;
    result.clientSends.push_back(std::move(*packet));
    return result;
}

EventRuntimeResult MapRuntime::SetWeather(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint16_t weatherId,
    std::uint16_t transitionTime)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetWeatherPacket(actorId, weatherId, transitionTime);
    if (!packet.has_value())
    {
        result.error = EventRuntimeError::PacketBuildFailed;
        return result;
    }

    if (session->presentationZoneId != session->zoneId)
    {
        ResetSessionPresentation(*session, session->zoneId);
    }
    session->personalWeather = weatherId;
    result.clientSends.push_back(std::move(*packet));
    return result;
}

EventRuntimeResult MapRuntime::SetWeatherZoneWide(
    std::uint32_t sessionId,
    std::uint16_t weatherId,
    std::uint16_t transitionTime)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }

    const MapPlayer* sourcePlayer = players_.GetPlayer(sessionId);
    if (sourcePlayer == nullptr)
    {
        result.error               = EventRuntimeError::PlayerRegistryFailed;
        result.playerRegistryError = PlayerRegistryError::MissingPlayer;
        return result;
    }

    if (IsNormalWeatherZone(sourcePlayer->zoneId))
    {
        if (!protocol::map::BuildSetWeatherPacket(0, weatherId, transitionTime))
        {
            result.error = EventRuntimeError::PacketBuildFailed;
            return result;
        }
        if (HasPublicPresentation(*session))
        {
            const auto zoneId                           = sourcePlayer->zoneId;
            const auto found                            = zoneWeather_.find(zoneId);
            const auto before                           = found != zoneWeather_.end() ? found->second : PublicZoneWeather(zoneId);
            const auto nowMillis                        = AllSaintsWakeNow().unixMillis;
            scheduledZoneWeather_[zoneId]               = SelectNormalWeather(zoneId, nowMillis);
            zoneWeatherOverrides_[sourcePlayer->zoneId] = weatherId;
            const auto after                            = PublicZoneWeather(zoneId);
            zoneWeather_[zoneId]                        = after;
            if (before == after)
            {
                return result;
            }
            for (const auto receiverId : players_.SessionsInZone(zoneId))
            {
                auto* receiver = sessions_.GetSession(receiverId);
                if (receiver == nullptr || receiver->zoneId != zoneId || !HasPublicPresentation(*receiver) || receiver->updatesLocked ||
                    (!receiver->zoneInComplete && (!receiver->pendingZoneIn || receiver->pendingZoneIn->zoneId != zoneId)))
                {
                    continue;
                }
                receiver->personalWeather.reset();
                const auto effective = SessionWeather(*receiver, zoneId, after);
                if (SessionWeather(*receiver, zoneId, before) == effective)
                {
                    continue;
                }
                auto packet             = protocol::map::BuildSetWeatherPacket(receiver->character->id, effective, kPublicWeatherTransitionSeconds);
                packet->header.targetId = receiverId;
                result.clientSends.push_back(std::move(*packet));
            }
            ReconcileAmbientMobSpawns(nowMillis);
            return result;
        }
        const auto scope = SessionBroadcastScope(*session);
        ReconcilePrivateAreaWeather(sourcePlayer->zoneId);
        std::erase_if(privateAreaWeather_, [&](const auto& weather)
                      {
                          return matchesPrivateArea(*session, weather.zoneId, weather.scope);
                      });
        // Retained so later arrivals into the same occupied area inherit the commanded weather.
        privateAreaWeather_.push_back({ sourcePlayer->zoneId, scope, weatherId });
        for (const auto receiverId : players_.SessionsInZone(sourcePlayer->zoneId))
        {
            auto* receiver = sessions_.GetSession(receiverId);
            if (receiver == nullptr || !receiver->character || !ReceivesBroadcastScope(receiverId, scope))
            {
                continue;
            }
            if (receiver->presentationZoneId != sourcePlayer->zoneId)
            {
                ResetSessionPresentation(*receiver, sourcePlayer->zoneId);
            }
            receiver->contentWeather = weatherId;
            auto packet              = protocol::map::BuildSetWeatherPacket(receiver->character->id, weatherId, transitionTime);
            packet->header.targetId  = receiverId;
            result.clientSends.push_back(std::move(*packet));
        }
        return result;
    }

    const std::vector<std::uint32_t> zoneSessionIds =
        players_.SessionsInZone(sourcePlayer->zoneId);
    const bool                 publicPresentation = HasPublicPresentation(*session);
    const auto                 seasonal           = allSaintsWakeWeather_.find(sourcePlayer->zoneId);
    const auto                 publicWeather      = ResolveZoneWeather(weatherId,
                                                                       seasonal != allSaintsWakeWeather_.end() ? std::optional(seasonal->second) : std::nullopt,
                                                                       std::nullopt,
                                                                       std::nullopt);
    const auto                 sourceScope        = SessionBroadcastScope(*session);
    const bool                 seasonalActive     = seasonal != allSaintsWakeWeather_.end();
    std::vector<std::uint32_t> scopedSessionIds;
    for (std::uint32_t zoneSessionId : zoneSessionIds)
    {
        const MapPlayer* zonePlayer = players_.GetPlayer(zoneSessionId);
        if (zonePlayer == nullptr)
        {
            result.error               = EventRuntimeError::PlayerRegistryFailed;
            result.playerRegistryError = PlayerRegistryError::MissingPlayer;
            result.clientSends.clear();
            return result;
        }

        const auto* receiver = sessions_.GetSession(zoneSessionId);
        bool        inScope  = true;
        if (receiver != nullptr)
        {
            const auto receiverScope = SessionBroadcastScope(*receiver);
            inScope                  = receiverScope.privateArea == sourceScope.privateArea &&
                                       receiverScope.privateAreaType == sourceScope.privateAreaType &&
                                       receiverScope.contentInstanceId == sourceScope.contentInstanceId &&
                                       receiverScope.contentGroupId == sourceScope.contentGroupId;
        }
        else
        {
            inScope = ReceivesBroadcastScope(zoneSessionId, sourceScope);
        }
        // Without an active seasonal override the command keeps its normal unscoped zone-wide send.
        if (seasonalActive && !inScope)
        {
            continue;
        }
        if (inScope)
        {
            scopedSessionIds.push_back(zoneSessionId);
        }
        auto effectiveWeather = publicPresentation ? publicWeather : weatherId;
        if (seasonalActive && receiver != nullptr)
        {
            if (publicPresentation)
            {
                effectiveWeather = SessionWeather(*receiver, sourcePlayer->zoneId, publicWeather);
            }
            else if (receiver->presentationZoneId == sourcePlayer->zoneId)
            {
                effectiveWeather = receiver->personalWeather.value_or(weatherId);
            }
        }
        std::optional<protocol::SubPacket> packet =
            protocol::map::BuildSetWeatherPacket(
                zonePlayer->actorId,
                effectiveWeather,
                transitionTime);
        if (!packet.has_value())
        {
            result.error = EventRuntimeError::PacketBuildFailed;
            result.clientSends.clear();
            return result;
        }

        packet->header.targetId = zoneSessionId;
        result.clientSends.push_back(std::move(*packet));
    }

    zoneWeather_[sourcePlayer->zoneId] = weatherId;
    if (!publicPresentation)
    {
        for (const std::uint32_t scopedSessionId : scopedSessionIds)
        {
            auto* receiver = sessions_.GetSession(scopedSessionId);
            if (receiver != nullptr)
            {
                if (receiver->presentationZoneId != sourcePlayer->zoneId)
                {
                    ResetSessionPresentation(*receiver, sourcePlayer->zoneId);
                }
                receiver->contentWeather = weatherId;
            }
        }
    }
    ReconcileAmbientMobSpawns(CurrentMillisecondsUtc());

    return result;
}

EventRuntimeResult MapRuntime::SetMap(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint32_t regionId,
    std::uint32_t zoneId)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetMapPacket(actorId, regionId, zoneId);
    AppendEventPacket(result, std::move(packet));
    return result;
}

void MapRuntime::SetRegionWeatherPools(RegionWeatherPoolRegistry pools, const std::filesystem::path& normalWeatherDirectory)
{
    regionWeatherPools_  = std::move(pools);
    normalWeatherGroups_ = WeatherRotation::LoadAll(normalWeatherDirectory, regionWeatherPools_);
    scheduledZoneWeather_.clear();
    for (const auto& zone : zoneRegistry_.Zones())
    {
        if (IsNormalWeatherZone(zone.id) && players_.ZonePlayerCount(zone.id) == 0)
        {
            zoneWeather_[zone.id] = PublicZoneWeather(zone.id);
        }
    }
}

const RegionWeatherPoolRegistry& MapRuntime::RegionWeatherPools() const
{
    return regionWeatherPools_;
}

bool MapRuntime::ApplyZoneInWeatherOverride(
    ZoneInDispatchPacketPlan& packetPlan,
    std::uint32_t             zoneId,
    MapSession&               session)
{
    ReconcilePrivateAreaWeather(zoneId);
    const auto privateWeather     = PrivateAreaWeatherForSession(session, zoneId);
    const bool publicPresentation = HasPublicPresentation(session) && (IsAllSaintsWakeZone(zoneId) || IsNormalWeatherZone(zoneId));
    const auto weather            = SessionZoneWeather(session, zoneId);
    const auto replace            = [&](protocol::SubPacket& packet)
    {
        const auto                         opcode = packet.GameOpcode();
        std::optional<protocol::SubPacket> replacement;
        if (opcode == static_cast<std::uint16_t>(protocol::MapServerOpcode::SetWeather))
        {
            replacement = protocol::map::BuildSetWeatherPacket(packet.header.sourceId,
                                                               weather,
                                                               publicPresentation && IsNormalWeatherZone(zoneId) ? kPublicWeatherTransitionSeconds : ArrivalWeatherTransition());
        }
        else if (opcode == static_cast<std::uint16_t>(protocol::MapServerOpcode::SetMusic))
        {
            if (packet.payload.size() < 3)
            {
                return false;
            }
            replacement = protocol::map::BuildSetMusicPacket(packet.header.sourceId,
                                                             CurrentContextMusic(session, zoneId),
                                                             packet.payload[2]);
        }
        else
        {
            return true;
        }
        if (!replacement.has_value())
        {
            return false;
        }
        replacement->header.targetId = packet.header.targetId;
        packet                       = std::move(*replacement);
        return true;
    };
    for (auto& packet : packetPlan.clientSends)
    {
        if (!replace(packet))
        {
            return false;
        }
    }
    if (privateWeather)
    {
        session.contentWeather = *privateWeather;
    }
    return true;
}

bool MapRuntime::ApplyLuaZoneChangeWeather(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (action.weatherZoneWide)
    {
        return AppendLuaActionResult(
            result,
            status,
            SetWeatherZoneWide(
                status.sessionId,
                action.weatherId,
                action.weatherTransitionTime),
            "ChangeWeather");
    }

    return AppendLuaActionResult(
        result,
        status,
        SetWeather(
            status.sessionId,
            status.characterId,
            action.weatherId,
            action.weatherTransitionTime),
        "ChangeWeather");
}

} // namespace bahamut::map
