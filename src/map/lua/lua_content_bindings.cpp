#include "lua_content_bindings.h"

#include "lua_handle_resolver_internal.h"

#include "log/log.h"
#include "lua_binding_arguments.h"
#include "map_session_container.h"
#include "protocol/game/c2s/0x00cd_set_target.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

namespace
{

inline constexpr std::uint32_t kMaxContentActorLevel = 50U;

[[nodiscard]] bool isContentRosterPlayerEngaged(const MapSession& session, const ContentAreaView& contentAreas)
{
    return session.character.has_value() &&
           session.character->actorState == protocol::map::kSetActorStateActive &&
           IsContentRosterPlayerAttacking(session, contentAreas);
}

} // namespace

ArmResult ResolveEntityScope::ResolveGeneratedContent() const
{
    if ((requestedActorId & 0xf0000000U) == kSyntheticContentAreaHandleBase)
    {
        const std::uint32_t areaId = requestedActorId & 0x0fffffffU;
        const auto          area   = std::find_if(
            impl_->contentAreas.begin(), impl_->contentAreas.end(), [areaId](const MapContentAreaState& entry)
            {
                return entry.contentAreaId == areaId && !entry.isFinished;
            });
        if (area != impl_->contentAreas.end())
        {
            impl_->RememberGeneratedContentArea(
                requestedActorId,
                area->directorActorId,
                area->contentAreaId,
                false);
        }
    }

    const auto generatedContent = impl_->generatedContentAreas.find(
        static_cast<std::uint32_t>(key.actorId));
    if (generatedContent != impl_->generatedContentAreas.end())
    {
        fields.emplace("actorId", static_cast<double>(generatedContent->second.first));
        fields.emplace("contentAreaId", static_cast<double>(generatedContent->second.second));
        const auto area = std::find_if(session.contentAreas.begin(), session.contentAreas.end(), [&](const MapContentAreaState& candidate)
                                       {
                                           return candidate.contentAreaId == generatedContent->second.second && !candidate.isFinished;
                                       });
        // An area created in this dispatch has no run id until native registers it.
        fields.emplace("runId", area != session.contentAreas.end() ? static_cast<double>(area->runId) : 0.0);
        fields.emplace("runElapsedSeconds", area != session.contentAreas.end() ? static_cast<double>(area->runElapsedMillis) / 1000.0 : 0.0);
        fields.emplace("warpComplete", area != session.contentAreas.end() && area->warpComplete);
        fields.emplace("admitted", area != session.contentAreas.end() && area->admitted);
        // Keep generated-area handles on the same script surface as registered areas.
        for (std::string_view name : {
                 "setBoundaryCircle", "setBoundaryRect", "setBoundaryLine", "clearBoundaries", "setTrustArena", "setTrustBossRing", "addTrustHazard", "addTrustHazardLine", "clearTrustHazard", "setTrustPriorityTarget", "setTrustRetreat", "clearTrustRetreat", "setTrustGather", "setTrustRecover", "clearTrustGather", "avoidTrustCommand", "getContentDirector", "spawnActor", "getGuildleveInteractionSources", "contentFinished", "sendGameMessage", "sendGameMessageLocalizedDisplayName", "setQuestPhase", "getPlayers", "getMobs", "getAllies" })
        {
            method(name);
        }
        return LuaHandleValue::Table(std::move(fields));
    }

    if (impl_->generatedContentActors.count(static_cast<std::uint32_t>(key.actorId)) != 0)
    {
        fields.emplace("actorId", static_cast<double>(key.actorId));
        method("changeState");
        method("setMod");
        method("setMobMod");
        method("moveTo");
        // A content script dresses its encounter actors as it spawns them.
        for (std::string_view name : { "setAttackable", "setSubStatMode", "setSubStatGuard", "setTargetable", "refreshMapMarker", "addAutoAttack", "clearAutoAttacks", "warp" })
        {
            method(name);
        }
        return LuaHandleValue::Table(std::move(fields));
    }

    return {};
}

ArmResult ResolveEntityScope::ResolveContentActor() const
{
    if (const MapContentActorState* actor = FindContentAreaActor(impl_->contentAreas, key.actorId))
    {
        fields.emplace("actorId", static_cast<double>(actor->actorId));
        fields.emplace("actorClassId", static_cast<double>(actor->actorClassId));
        fields.emplace("actorName", actor->uniqueId);
        for (const auto& area : impl_->contentAreas)
        {
            const bool shared = session.contentParticipation && session.contentParticipation->ownerSessionId == area.ownerSessionId &&
                                session.contentParticipation->contentAreaId == area.contentAreaId &&
                                session.contentParticipation->areaRegistrationGeneration == area.registrationGeneration;
            if (area.contentAreaId != actor->contentAreaId || (area.ownerSessionId != session.sessionId && !shared) || area.guildleveId == 0 || !impl_->context.guildleveDefinition)
            {
                continue;
            }
            const auto definition = impl_->context.guildleveDefinition(area.guildleveId);
            if (!definition || !definition->catalog.placement || !definition->catalog.placement->interactionSources ||
                (definition->catalog.placement->objectiveMode != data::guildleves::ObjectiveMode::Interact &&
                 definition->catalog.placement->objectiveMode != data::guildleves::ObjectiveMode::Tutorial &&
                 definition->catalog.placement->objectiveMode != data::guildleves::ObjectiveMode::Collect) ||
                definition->contentScript != area.contentScript)
            {
                continue;
            }
            const auto& sources = *definition->catalog.placement->interactionSources;
            if (std::any_of(sources.begin(), sources.end(), [&](const auto& source)
                            {
                                return source.actorClassId == actor->actorClassId && source.uniqueId == actor->uniqueId;
                            }))
            {
                method("recordGuildleveInteraction");
            }
        }
        fields.emplace("className", actor->isBattleNpc ? "Monster" : "Actor");
        fields.emplace("positionX", actor->position.x);
        fields.emplace("positionY", actor->position.y);
        fields.emplace("positionZ", actor->position.z);
        fields.emplace("rotation", actor->position.rotation);
        fields.emplace("hp", static_cast<double>(actor->hp));
        fields.emplace("hpMax", static_cast<double>(actor->hpMax));
        fields.emplace("enmityContainer", LuaHandleValue::Table({
                                              { "addBaseEnmity", LuaHandleValue::Method(AppendMethodPath("enmityContainer", "addBaseEnmity")) },
                                              { "updateEnmity", LuaHandleValue::Method(AppendMethodPath("enmityContainer", "updateEnmity")) },
                                              { "hasEnmityForTarget", LuaHandleValue::Method(AppendMethodPath("enmityContainer", "hasEnmityForTarget")) },
                                          }));
        fields.emplace("statusEffects", LuaHandleValue::Reference(LuaHandleKey::Entity({ actor->actorId }), { "statusEffects" }));
        for (std::string_view name : { "getID", "getName", "getActorClassId", "getPos", "getHP", "getMaxHP", "isAlive", "isDead", "isEngaged", "setHP", "moveTo", "addBaseEnmity", "setMod", "setMobMod", "engage", "changeState", "clearEnmity", "removeEnmity", "setAttackable", "setSubStatMode", "setSubStatGuard", "setChant", "addAutoAttack", "clearAutoAttacks", "playAction", "playAnimation", "warp", "setTargetable", "refreshMapMarker", "setQuestGraphic", "useSkillAt", "addStatusEffect" })
        {
            method(name);
        }
        return LuaHandleValue::Table(std::move(fields));
    }

    return {};
}

ArmResult CallEntityScope::CallGuildleveInteractionArm() const
{
    if (name == "recordGuildleveInteraction" || name == "syncGuildleveInteraction")
    {
        if (impl_->context.guildleveInteractionHandler)
        {
            return impl_->context.guildleveInteractionHandler(static_cast<std::uint32_t>(key.actorId), name, arguments);
        }
        return LuaHandleValue();
    }

    return {};
}

ArmResult CallEntityScope::CallContentRosterArm() const
{
    if (isPlayer && name.rfind(contentRosterPrefix, 0) == 0)
    {
        const std::string_view rosterMethod = name.substr(contentRosterPrefix.size());
        if (rosterMethod == "getHP")
        {
            return static_cast<double>(character->parameters.hp);
        }
        if (rosterMethod == "getMaxHP")
        {
            return static_cast<double>(character->parameters.hpMax);
        }
        if (rosterMethod == "isEngaged")
        {
            return isContentRosterPlayerEngaged(session, impl_->contentAreas);
        }
        std::string_view  recordedName = rosterMethod;
        const std::string enmityMethod =
            AppendMethodPath("enmityContainer", "addBaseEnmity");
        if (rosterMethod == enmityMethod)
        {
            recordedName = "addBaseEnmity";
        }
        if (rosterMethod == "setHP" || rosterMethod == "moveTo" ||
            rosterMethod == "setMod" || rosterMethod == "engage" ||
            rosterMethod == "addExp" || rosterMethod == enmityMethod)
        {
            std::vector<LuaHandleValue> routed;
            routed.emplace_back(static_cast<double>(key.actorId));
            routed.insert(routed.end(), arguments.begin(), arguments.end());
            impl_->Record(LuaHandleKey::Entity(key), recordedName, routed);
            return LuaHandleValue();
        }
    }

    return {};
}

ArmResult CallEntityScope::CallGeneratedContentActorArm() const
{
    if (impl_->generatedContentActors.count(static_cast<std::uint32_t>(key.actorId)) != 0 &&
        (name == "changeState" || name == "setMod" || name == "moveTo"))
    {
        std::vector<LuaHandleValue> routed;
        routed.emplace_back(static_cast<double>(key.actorId));
        routed.insert(routed.end(), arguments.begin(), arguments.end());
        impl_->Record(LuaHandleKey::Zone({ impl_->context.zoneId,
                                           impl_->context.instanceGeneration }),
                      name,
                      routed);
        return LuaHandleValue();
    }

    return {};
}

ArmResult CallEntityScope::CallGeneratedContentAreaArms() const
{
    const auto generatedContent = impl_->generatedContentAreas.find(
        static_cast<std::uint32_t>(key.actorId));
    if (generatedContent != impl_->generatedContentAreas.end())
    {
        const std::uint32_t directorActorId = generatedContent->second.first;
        const std::uint32_t contentAreaId   = generatedContent->second.second;
        const auto          contentArea     = std::find_if(
            impl_->contentAreas.begin(), impl_->contentAreas.end(), [contentAreaId](const MapContentAreaState& area)
            {
                return area.contentAreaId == contentAreaId && !area.isFinished;
            });
        if (name == "getGuildleveInteractionSources")
        {
            if (!arguments.empty() || contentArea == impl_->contentAreas.end() ||
                contentArea->ownerSessionId != session.sessionId || contentArea->guildleveId == 0 || !impl_->context.guildleveDefinition)
            {
                return LuaHandleValue();
            }
            const auto  definition = impl_->context.guildleveDefinition(contentArea->guildleveId);
            const auto* master     = FindSessionDirector(session, contentArea->guildleveDirectorActorId);
            if (!definition || !definition->catalog.placement || definition->contentScript != contentArea->contentScript ||
                !master || !master->isOwned || !master->guildleve || master->guildleve->guildleveId != contentArea->guildleveId ||
                master->guildleve->attemptCount != contentArea->guildleveAttemptCount || master->guildleve->pendingTerminalJournal)
            {
                return LuaHandleValue();
            }
            const auto& placement = *definition->catalog.placement;
            if ((placement.objectiveMode != data::guildleves::ObjectiveMode::Interact &&
                 placement.objectiveMode != data::guildleves::ObjectiveMode::Tutorial &&
                 placement.objectiveMode != data::guildleves::ObjectiveMode::Collect) ||
                !placement.interactionSources)
            {
                return LuaHandleValue();
            }
            std::map<std::int64_t, LuaHandleValue> sources;
            for (const auto& source : *placement.interactionSources)
            {
                sources.emplace(sources.size() + 1, LuaHandleValue::Table({ { "stageIndex", static_cast<double>(source.stageIndex) }, { "actorClassId", static_cast<double>(source.actorClassId) }, { "uniqueId", source.uniqueId }, { "markerIndex", static_cast<double>(source.markerIndex) }, { "itemId", static_cast<double>(source.itemId) }, { "quantity", static_cast<double>(source.quantity) } }));
            }
            std::map<std::int64_t, LuaHandleValue> markers;
            for (const auto& marker : placement.markers)
            {
                markers.emplace(markers.size() + 1, LuaHandleValue::Table({ { "x", marker.x }, { "y", marker.y }, { "z", marker.z }, { "anchorBattleNpcId", static_cast<double>(marker.anchorBattleNpcId) } }));
            }
            return LuaHandleValue::Table({ { "interactionSources", LuaHandleValue::Table({}, std::move(sources)) },
                                           { "markers", LuaHandleValue::Table({}, std::move(markers)) } });
        }
        if (name == "getContentDirector")
        {
            return LuaHandleValue::Reference(LuaHandleKey::Entity({ directorActorId }));
        }
        if (name == "getPlayers" || name == "getMobs" || name == "getAllies")
        {
            std::vector<LuaHandleValue> members;
            if (contentArea != impl_->contentAreas.end())
            {
                if (name == "getPlayers")
                {
                    const bool dead = !session.character.has_value() ||
                                      session.character->actorState ==
                                          protocol::map::kSetActorStateDead ||
                                      session.character->actorState ==
                                          protocol::map::kSetActorStateDead2;
                    if (!dead)
                    {
                        members.push_back(LuaHandleValue::Reference(
                            LuaHandleKey::Entity({ session.character->id }),
                            { "contentRoster" }));
                    }
                    // Admitted party members follow the owner once they stand in the area.
                    for (const MapContentParticipant& participant : contentArea->participants)
                    {
                        const MapSession* member = impl_->context.sessions != nullptr
                                                       ? impl_->context.sessions->GetSession(participant.sessionId)
                                                       : nullptr;
                        if (member == nullptr || !member->character.has_value() ||
                            member->registrationGeneration != participant.registrationGeneration ||
                            !member->contentParticipation.has_value() ||
                            member->contentParticipation->ownerSessionId != session.sessionId ||
                            member->contentParticipation->contentAreaId != contentArea->contentAreaId ||
                            member->character->currentContentInstanceId != ContentScopeIdOf(*contentArea) ||
                            member->character->actorState == protocol::map::kSetActorStateDead ||
                            member->character->actorState == protocol::map::kSetActorStateDead2)
                        {
                            continue;
                        }
                        members.push_back(LuaHandleValue::Reference(
                            LuaHandleKey::Entity({ member->character->id })));
                    }
                }
                else
                {
                    const bool wantHostile = name == "getMobs";
                    for (const MapContentActorState& actor : contentArea->spawnedActors)
                    {
                        const bool dead = actor.isDefeated ||
                                          actor.actorState ==
                                              protocol::map::kSetActorStateDead ||
                                          actor.actorState ==
                                              protocol::map::kSetActorStateDead2;
                        if (!actor.isBattleNpc || dead || actor.isHostile != wantHostile)
                        {
                            continue;
                        }
                        members.push_back(LuaHandleValue::Reference(
                            LuaHandleKey::Entity({ actor.actorId })));
                    }
                }
            }
            return name == "getPlayers"
                       ? LuaHandleValue::Iterator(std::move(members))
                       : [&members]()
            {
                std::map<std::int64_t, LuaHandleValue> indexed;
                std::int64_t                           index = 1;
                for (LuaHandleValue& member : members)
                {
                    indexed.emplace(index++, std::move(member));
                }
                return LuaHandleValue::Table({}, std::move(indexed));
            }();
        }
        if (name == "spawnActor")
        {
            auto&      spawnCount = impl_->contentSpawnCounts[contentAreaId];
            const auto slot       = ContentInstanceSlotFor(impl_->contentAreas, contentAreaId);
            if (contentArea != impl_->contentAreas.end())
            {
                // A later dispatch must not reuse an earlier actor's instance member.
                for (const auto& actor : contentArea->spawnedActors)
                {
                    const auto member = actor.actorId & kContentActorMemberMask;
                    if (member > kContentSpawnActorNumberBase)
                    {
                        const auto ordinal = member - kContentSpawnActorNumberBase;
                        if (actor.actorId == MakeContentSpawnActorId(impl_->context.zoneId, slot, ordinal))
                        {
                            spawnCount = std::max(spawnCount, ordinal);
                        }
                    }
                }
            }
            const std::uint32_t spawnOrdinal = ++spawnCount;
            // Ordinals past the spawn band would wrap into the battle NPC
            // numbers and alias a roster member.
            if (kContentSpawnActorNumberBase + spawnOrdinal > kContentActorMemberMask)
            {
                return LuaHandleValue();
            }
            const std::uint32_t actorId = MakeContentSpawnActorId(
                impl_->context.zoneId,
                ContentInstanceSlotFor(impl_->contentAreas, contentAreaId),
                spawnOrdinal);
            impl_->RememberGeneratedContentActor(actorId, contentAreaId, true);
            std::vector<LuaHandleValue> routed;
            routed.emplace_back(static_cast<double>(contentAreaId));
            // Record generated actors as ActorId references for ContentAreaSpawnActor decoding.
            routed.emplace_back(LuaHandleValue::Reference(
                LuaHandleKey::Entity({ actorId })));
            routed.insert(routed.end(), arguments.begin(), arguments.end());
            impl_->Record(LuaHandleKey::Zone({ impl_->context.zoneId,
                                               impl_->context.instanceGeneration }),
                          name,
                          routed);
            return LuaHandleValue::Reference(LuaHandleKey::Entity({ actorId }));
        }
        if (name == "setBoundaryCircle" || name == "setBoundaryRect" || name == "setBoundaryLine" || name == "clearBoundaries" ||
            ContentTrustHintKindOf(name).has_value())
        {
            const auto area = std::find_if(impl_->contentAreas.begin(), impl_->contentAreas.end(), [&](const auto& value)
                                           {
                                               return value.contentAreaId == contentAreaId && !value.isFinished;
                                           });
            if (area == impl_->contentAreas.end() || area->registrationGeneration == 0)
            {
                return LuaHandleValue();
            }
            std::vector<LuaHandleValue> routed{ static_cast<double>(contentAreaId), static_cast<double>(area->registrationGeneration) };
            routed.insert(routed.end(), arguments.begin(), arguments.end());
            impl_->Record(LuaHandleKey::Zone({ impl_->context.zoneId, impl_->context.instanceGeneration }), name, routed);
            return LuaHandleValue();
        }
        if (name == "contentFinished" || name == "contentFailed")
        {
            const std::array<LuaHandleValue, 1> routed = {
                static_cast<double>(contentAreaId)
            };
            const std::uint64_t sequence = impl_->NextSequence();
            impl_->Record(LuaHandleKey::Zone({ impl_->context.zoneId,
                                               impl_->context.instanceGeneration }),
                          name,
                          routed,
                          sequence);
            impl_->TombstoneGeneratedContentArea(contentAreaId, sequence);
            return LuaHandleValue();
        }
        if (name == "sendGameMessage" ||
            name == "sendGameMessageLocalizedDisplayName" ||
            name == "setQuestPhase")
        {
            // Preserve callback argument order; do not add a synthetic actor prefix.
            impl_->Record(LuaHandleKey::Zone({ impl_->context.zoneId,
                                               impl_->context.instanceGeneration }),
                          name,
                          arguments);
            return LuaHandleValue();
        }
    }

    return {};
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentAreaSpawnActorAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> contentAreaId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    std::optional<std::uint32_t> actorId =
        ReadActorIdArgument(call.arguments, 1);
    std::optional<std::uint32_t> actorClassId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
    std::optional<std::string> uniqueId =
        ReadStringArgument(call.arguments, 3);
    std::optional<CharacterPosition> position =
        ReadPositionArguments(call.arguments, 4);
    if (!contentAreaId.has_value() || !actorId.has_value() || !actorClassId.has_value() || !uniqueId.has_value() || !position.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                 = MapLuaRuntimeActionKind::ContentAreaSpawnActor;
    action.contentAreaId        = *contentAreaId;
    action.hasContentAreaId     = true;
    action.actorId              = *actorId;
    action.contentActorClassId  = *actorClassId;
    action.contentActorUniqueId = std::move(*uniqueId);
    action.contentActorPosition = *position;
    // Argument 8 optionally carries the idle motion pack; absent keeps the actor class default.
    const std::optional<std::uint32_t> contentActorAnimationIdValue =
        ReadOptionalUnsignedArgument<std::uint32_t>(call.arguments, 8, static_cast<std::uint32_t>(0));
    if (!contentActorAnimationIdValue.has_value())
    {
        return std::nullopt;
    }
    action.contentActorAnimationId = *contentActorAnimationIdValue;
    // Argument 9 optionally carries the display name; absent keeps the actor class name.
    action.contentActorDisplayName =
        ReadStringArgument(call.arguments, 9).value_or(std::string());
    return action;
}

std::optional<ContentTrustHintKind> ContentTrustHintKindOf(const std::string_view methodName)
{
    struct Entry
    {
        std::string_view     name;
        ContentTrustHintKind kind;
    };

    static constexpr std::array<Entry, 12> kEntries = { {
        { "setTrustArena", ContentTrustHintKind::SetArena },
        { "setTrustBossRing", ContentTrustHintKind::SetBossRing },
        { "addTrustHazard", ContentTrustHintKind::AddHazard },
        { "addTrustHazardLine", ContentTrustHintKind::AddHazardLine },
        { "clearTrustHazard", ContentTrustHintKind::ClearHazard },
        { "setTrustPriorityTarget", ContentTrustHintKind::SetPriorityTarget },
        { "setTrustRetreat", ContentTrustHintKind::SetRetreat },
        { "clearTrustRetreat", ContentTrustHintKind::ClearRetreat },
        { "setTrustGather", ContentTrustHintKind::SetGather },
        { "setTrustRecover", ContentTrustHintKind::SetRecover },
        { "clearTrustGather", ContentTrustHintKind::ClearGather },
        { "avoidTrustCommand", ContentTrustHintKind::AvoidCommand },
    } };
    const auto                             found    = std::find_if(kEntries.begin(), kEntries.end(), [methodName](const Entry& entry)
                                                                   {
                                        return entry.name == methodName;
                                                                   });
    return found != kEntries.end() ? std::optional<ContentTrustHintKind>(found->kind) : std::nullopt;
}

std::optional<MapLuaRuntimeAction> MakeContentAreaTrustHintAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const auto kind       = ContentTrustHintKindOf(call.name);
    const auto area       = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    const auto generation = ReadUnsignedNumberArgument<std::uint64_t>(call.arguments, 1);
    if (!kind.has_value() || !area.has_value() || !generation.has_value() || *generation == 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                    = MapLuaRuntimeActionKind::ContentAreaTrustHint;
    action.contentAreaId           = *area;
    action.hasContentAreaId        = true;
    action.trustHintKind           = *kind;
    action.trustHintAreaGeneration = *generation;

    const auto readNumbers = [&call](std::initializer_list<double*> targets, const std::size_t first) -> bool
    {
        std::size_t index = first;
        for (double* target : targets)
        {
            const std::optional<double> value = ReadNumberArgument(call.arguments, index++);
            if (!value.has_value() || !std::isfinite(*value))
            {
                return false;
            }
            *target = *value;
        }
        return true;
    };

    bool ok = true;
    switch (*kind)
    {
        case ContentTrustHintKind::SetArena:
            ok = readNumbers({ &action.trustHintX1, &action.trustHintZ1, &action.trustHintRadius }, 2);
            break;
        case ContentTrustHintKind::SetBossRing:
            ok = readNumbers({ &action.trustHintRadius }, 2);
            break;
        case ContentTrustHintKind::AddHazard:
        {
            const auto key      = ReadStringArgument(call.arguments, 2);
            ok                  = key.has_value() && readNumbers({ &action.trustHintX1, &action.trustHintZ1, &action.trustHintRadius, &action.trustHintSeconds }, 3);
            action.trustHintKey = key.value_or(std::string());
            break;
        }
        case ContentTrustHintKind::AddHazardLine:
        {
            const auto key      = ReadStringArgument(call.arguments, 2);
            ok                  = key.has_value() && readNumbers({ &action.trustHintX1, &action.trustHintZ1, &action.trustHintX2, &action.trustHintZ2, &action.trustHintRadius, &action.trustHintSeconds }, 3);
            action.trustHintKey = key.value_or(std::string());
            break;
        }
        case ContentTrustHintKind::ClearHazard:
        {
            const auto key      = ReadStringArgument(call.arguments, 2);
            ok                  = key.has_value();
            action.trustHintKey = key.value_or(std::string());
            break;
        }
        case ContentTrustHintKind::SetPriorityTarget:
        {
            const auto actorId      = ReadActorIdOrNumberArgument(call.arguments, 2);
            const auto enabled      = ReadBooleanArgument(call.arguments, 3);
            ok                      = actorId.has_value() && enabled.has_value();
            action.trustHintId      = actorId.value_or(0U);
            action.trustHintEnabled = enabled.value_or(false);
            break;
        }
        case ContentTrustHintKind::SetRetreat:
            ok = readNumbers({ &action.trustHintRadius, &action.trustHintSeconds }, 2);
            break;
        case ContentTrustHintKind::SetGather:
        case ContentTrustHintKind::SetRecover:
            ok = readNumbers({ &action.trustHintSeconds }, 2);
            break;
        case ContentTrustHintKind::AvoidCommand:
        {
            const auto commandId = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
            ok                   = commandId.has_value();
            action.trustHintId   = commandId.value_or(0U);
            break;
        }
        case ContentTrustHintKind::ClearRetreat:
        case ContentTrustHintKind::ClearGather:
            break;
    }
    // A duration must be positive; the apply path caps how long it can run.
    const bool timed = *kind == ContentTrustHintKind::AddHazard || *kind == ContentTrustHintKind::AddHazardLine ||
                       *kind == ContentTrustHintKind::SetRetreat || *kind == ContentTrustHintKind::SetGather ||
                       *kind == ContentTrustHintKind::SetRecover;
    if (!ok || (timed && !(action.trustHintSeconds > 0.0)))
    {
        return std::nullopt;
    }
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentAreaEngageBattleNpcAction(
    const lua::LuaCallbackTableRecordedCall& call,
    const MobSpawnPoints&                    mobSpawnPoints)
{
    std::optional<std::uint32_t> battleNpcId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    std::optional<std::uint32_t> targetBattleNpcId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    if (!battleNpcId.has_value() || !targetBattleNpcId.has_value())
    {
        return std::nullopt;
    }

    // A script id the catalog lacks engages nothing. Say so, since a silent
    // drop reads as an idle cast in play.
    const MapContentBattleSpawnPoint* spawnPoint =
        mobSpawnPoints.FindByBattleNpcId(*battleNpcId);
    if (spawnPoint == nullptr)
    {
        ShowWarningFmt(
            "engageContentBattleNpc: battle npc {} is not in the spawn catalog", *battleNpcId);
        return std::nullopt;
    }

    if (*targetBattleNpcId != 0 &&
        mobSpawnPoints.FindByBattleNpcId(*targetBattleNpcId) == nullptr)
    {
        ShowWarningFmt(
            "engageContentBattleNpc: target battle npc {} is not in the spawn catalog",
            *targetBattleNpcId);
        return std::nullopt;
    }

    // Both ends stay battle NPC ids; the apply path resolves them against the
    // dispatching session's own roster so an engage never crosses instances.
    MapLuaRuntimeAction action;
    action.kind              = MapLuaRuntimeActionKind::ContentAreaEngageBattleNpc;
    action.battleNpcId       = spawnPoint->battleNpcId;
    action.targetBattleNpcId = *targetBattleNpcId;
    return action;
}

// Roster HP writes route by actor id and clamp to the valid range.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorSetHpAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::uint32_t> hp =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    if (!actorId.has_value() || *actorId == 0 || !hp.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::ContentActorSetHp;
    action.actorId = *actorId;
    action.hpValue = *hp;
    return action;
}

// Roster movement defaults to running and routes by actor id.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorMoveToAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<CharacterPosition> position =
        ReadPositionArguments(call.arguments, 1);
    if (!actorId.has_value() || *actorId == 0 || !position.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                = MapLuaRuntimeActionKind::ContentActorMoveTo;
    action.actorId             = *actorId;
    action.destinationPosition = *position;
    const std::optional<std::uint32_t> actorStateValue =
        ReadOptionalUnsignedArgument<std::uint32_t>(call.arguments, 5, static_cast<std::uint32_t>(2U));
    if (!actorStateValue.has_value())
    {
        return std::nullopt;
    }
    action.actorState = *actorStateValue;
    return action;
}

// The owner actor id comes first, prepended as for clearEnmity, then the position.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorWarpAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<MapLuaRuntimeAction> action = MakeContentActorMoveToAction(call);
    if (action.has_value())
    {
        action->warpPosition = true;
    }
    return action;
}

// The owner actor id comes first, prepended as for clearEnmity, then the flag.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorSetTargetableAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint32_t> actorId    = ReadActorIdOrNumberArgument(call.arguments, 0);
    const std::optional<bool>          targetable = ReadBooleanArgument(call.arguments, 1);
    if (!actorId.has_value() || *actorId == 0 || !targetable.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::ContentActorSetTargetable;
    action.actorId       = *actorId;
    action.modifierValue = *targetable ? 1 : 0;
    return action;
}

// The owner actor id comes first, prepended as for clearEnmity.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorRefreshMapMarkerAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint32_t> actorId = ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!actorId.has_value() || *actorId == 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::ContentActorRefreshMapMarker;
    action.actorId = *actorId;
    return action;
}

// Roster enmity writes route by owner and target actor ids.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorAddBaseEnmityAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    // Recorded form is (holderActorId, targetActorId, amount): the drain
    // prepends the intent owner, and resolver branches strip the script's
    // redundant holder id before recording.
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::uint32_t> targetActorId =
        ReadActorIdOrNumberArgument(call.arguments, 1);
    if (!actorId.has_value() || *actorId == 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::ContentActorAddBaseEnmity;
    action.actorId       = *actorId;
    action.targetActorId = targetActorId.value_or(0);
    const std::optional<std::uint16_t> actionAmountValue =
        ReadOptionalUnsignedArgument<std::uint16_t>(call.arguments, 2, static_cast<std::uint16_t>(30U));
    if (!actionAmountValue.has_value())
    {
        return std::nullopt;
    }
    action.actionAmount = *actionAmountValue;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorEnmityCutAction(
    const lua::LuaCallbackTableRecordedCall& call, const std::uint16_t maxAmount)
{
    const auto holderId = ReadActorIdOrNumberArgument(call.arguments, 0);
    const auto casterId = ReadActorIdOrNumberArgument(call.arguments, 1);
    const auto delta    = ReadNumberArgument(call.arguments, 2);
    if (call.arguments.size() != 3U || !holderId.has_value() || *holderId == 0U ||
        !casterId.has_value() || *casterId == 0U || !delta.has_value() || !(*delta < 0.0) ||
        *delta < -static_cast<double>(maxAmount) || *delta != std::floor(*delta))
    {
        return std::nullopt;
    }
    MapLuaRuntimeAction action;
    action.kind              = MapLuaRuntimeActionKind::ContentActorEnmityCut;
    action.actorId           = *holderId;
    action.targetActorId     = *casterId;
    action.actionEnmityDelta = static_cast<std::int32_t>(*delta);
    return action;
}

// Roster modifiers route to mob state by owner actor id.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorSetModAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::uint32_t> modifierId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    std::optional<std::int32_t> value =
        ReadSignedNumberArgument<std::int32_t>(call.arguments, 2);
    if (!actorId.has_value() || *actorId == 0 || !modifierId.has_value() || !value.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::ContentActorSetMod;
    action.actorId       = *actorId;
    action.modifierId    = *modifierId;
    action.modifierValue = *value;
    return action;
}

// The owner actor id comes first, prepended as for clearEnmity, then the command,
// the ground point, the windup in milliseconds and an optional facing for a
// cone or a line.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorUseSkillAtAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint32_t> actorId   = ReadActorIdOrNumberArgument(call.arguments, 0);
    const std::optional<std::uint32_t> commandId = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    const std::optional<double>        x         = ReadNumberArgument(call.arguments, 2);
    const std::optional<double>        y         = ReadNumberArgument(call.arguments, 3);
    const std::optional<double>        z         = ReadNumberArgument(call.arguments, 4);
    const std::optional<std::uint32_t> windupMs  = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 5);
    if (!actorId.has_value() || *actorId == 0 || !commandId.has_value() || *commandId == 0 ||
        !x.has_value() || !y.has_value() || !z.has_value() || !windupMs.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                 = MapLuaRuntimeActionKind::ContentActorUseSkillAt;
    action.actorId              = *actorId;
    action.skillCommandId       = *commandId;
    action.contentActorPosition = CharacterPosition{ *x, *y, *z, 0.000 };
    action.skillWindupMillis    = *windupMs;
    action.skillFacing          = ReadNumberArgument(call.arguments, 6);
    return action;
}

// The owner actor id comes first, prepended as for clearEnmity, then the command and
// the animation. The text and effect ids are optional and default to zero.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorPlayActionAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint32_t> actorId     = ReadActorIdOrNumberArgument(call.arguments, 0);
    const std::optional<std::uint16_t> commandId   = ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 1);
    const std::optional<std::uint32_t> animationId = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
    // Command 0 is retail's no-op result (motion 0x7C000062), which makes the
    // client apply an actor's queued sub-stat.
    if (!actorId.has_value() || *actorId == 0 || !commandId.has_value() || !animationId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind            = MapLuaRuntimeActionKind::ContentActorPlayAction;
    action.actorId         = *actorId;
    action.actionCommandId = *commandId;
    action.animationId     = *animationId;
    const std::optional<std::uint16_t> textIdValue =
        ReadOptionalUnsignedArgument<std::uint16_t>(call.arguments, 3, static_cast<std::uint16_t>(0));
    if (!textIdValue.has_value())
    {
        return std::nullopt;
    }
    action.textId = *textIdValue;
    const std::optional<std::uint32_t> actionEffectIdValue =
        ReadOptionalUnsignedArgument<std::uint32_t>(call.arguments, 4, static_cast<std::uint32_t>(0));
    if (!actionEffectIdValue.has_value())
    {
        return std::nullopt;
    }
    action.actionEffectId = *actionEffectIdValue;
    return action;
}

// Roster Engage seeds enmity; player Engage changes main state.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorEngageAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::uint32_t> targetActorId =
        ReadActorIdOrNumberArgument(call.arguments, 1);
    if (!actorId.has_value() || *actorId == 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::ContentActorEngage;
    action.actorId       = *actorId;
    action.targetActorId = targetActorId.value_or(0);
    return action;
}

// The owner actor id is the only argument: OrderedRecordedCalls prepends it
// for an Entity-keyed intent that is not the player, as it does for engage.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorClearEnmityAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!actorId.has_value() || *actorId == 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::ContentActorClearEnmity;
    action.actorId = *actorId;
    return action;
}

// The owner actor id comes first, prepended as for clearEnmity; the boolean
// second argument rides in modifierValue.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorSetAttackableAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    const std::optional<bool> attackable = ReadBooleanArgument(call.arguments, 1);
    if (!actorId.has_value() || *actorId == 0 || !attackable.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::ContentActorSetAttackable;
    action.actorId       = *actorId;
    action.modifierValue = *attackable ? 1 : 0;
    action.keepEnmity    = ReadBooleanArgument(call.arguments, 2).value_or(false);
    return action;
}

// The owner actor id comes first, prepended as for clearEnmity, then the mode byte.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorSetSubStatModeAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint32_t> actorId = ReadActorIdOrNumberArgument(call.arguments, 0);
    const std::optional<std::uint8_t>  mode    = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 1);
    if (!actorId.has_value() || *actorId == 0 || !mode.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind        = MapLuaRuntimeActionKind::ContentActorSetSubStatMode;
    action.actorId     = *actorId;
    action.subStatMode = *mode;
    return action;
}

// The owner actor id comes first, prepended as for clearEnmity, then the guard byte.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorSetSubStatGuardAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint32_t> actorId = ReadActorIdOrNumberArgument(call.arguments, 0);
    const std::optional<std::uint8_t>  guard   = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 1);
    if (!actorId.has_value() || *actorId == 0 || !guard.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind         = MapLuaRuntimeActionKind::ContentActorSetSubStatGuard;
    action.actorId      = *actorId;
    action.subStatGuard = *guard;
    return action;
}

// The owner actor id comes first, prepended as for clearEnmity, then the chant byte.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorSetChantAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint32_t> actorId = ReadActorIdOrNumberArgument(call.arguments, 0);
    const std::optional<std::uint8_t>  chant   = ReadUnsignedNumberArgument<std::uint8_t>(call.arguments, 1);
    if (!actorId.has_value() || *actorId == 0 || !chant.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::ContentActorSetChant;
    action.actorId = *actorId;
    action.chantId = *chant;
    return action;
}

// The owner actor id comes first, prepended as for clearEnmity, then the command,
// the motion, the potency in percent of the normal swing and the pick weight.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorAddAutoAttackAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint32_t> actorId     = ReadActorIdOrNumberArgument(call.arguments, 0);
    const std::optional<std::uint16_t> commandId   = ReadUnsignedNumberArgument<std::uint16_t>(call.arguments, 1);
    const std::optional<std::uint32_t> animationId = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
    const std::optional<std::uint32_t> potency     = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 3);
    const std::optional<std::uint32_t> weight      = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 4);
    if (!actorId.has_value() || *actorId == 0 || !commandId.has_value() || *commandId == 0 ||
        !animationId.has_value() || !potency.has_value() || !weight.has_value() || *weight == 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind              = MapLuaRuntimeActionKind::ContentActorAddAutoAttack;
    action.actorId           = *actorId;
    action.actionCommandId   = *commandId;
    action.animationId       = *animationId;
    action.autoAttackPotency = *potency;
    action.autoAttackWeight  = *weight;
    return action;
}

// The owner actor id comes first, prepended as for clearEnmity, then the animation.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorPlayAnimationAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint32_t> actorId     = ReadActorIdOrNumberArgument(call.arguments, 0);
    const std::optional<std::uint32_t> animationId = ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    if (!actorId.has_value() || *actorId == 0 || !animationId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind        = MapLuaRuntimeActionKind::ContentActorPlayAnimation;
    action.actorId     = *actorId;
    action.animationId = *animationId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorClearAutoAttacksAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint32_t> actorId = ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!actorId.has_value() || *actorId == 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::ContentActorClearAutoAttacks;
    action.actorId = *actorId;
    return action;
}

// The owner actor id comes first, prepended as for clearEnmity; the second
// argument names the entity to drop from the owner's enmity table.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentActorRemoveEnmityAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::uint32_t> targetActorId =
        ReadActorIdOrNumberArgument(call.arguments, 1);
    if (!actorId.has_value() || *actorId == 0 || !targetActorId.has_value() || *targetActorId == 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind          = MapLuaRuntimeActionKind::ContentActorRemoveEnmity;
    action.actorId       = *actorId;
    action.targetActorId = *targetActorId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentAreaContentFinishedAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> contentAreaId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    if (!contentAreaId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind             = MapLuaRuntimeActionKind::ContentAreaContentFinished;
    action.contentAreaId    = *contentAreaId;
    action.hasContentAreaId = true;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentAreaContentFailedAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> contentAreaId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    if (!contentAreaId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind             = MapLuaRuntimeActionKind::ContentAreaContentFailed;
    action.contentAreaId    = *contentAreaId;
    action.hasContentAreaId = true;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeContentAreaSpawnBattleNpcAction(
    const lua::LuaCallbackTableRecordedCall& call,
    const MobSpawnPoints&                    mobSpawnPoints)
{
    std::optional<std::uint32_t> battleNpcId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    std::optional<std::uint32_t> contentAreaId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    if (!battleNpcId.has_value() || !contentAreaId.has_value())
    {
        return std::nullopt;
    }

    const MapContentBattleSpawnPoint* spawnPoint =
        mobSpawnPoints.FindByBattleNpcId(*battleNpcId);
    if (spawnPoint == nullptr)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind             = MapLuaRuntimeActionKind::ContentAreaSpawnBattleNpc;
    action.contentAreaId    = *contentAreaId;
    action.hasContentAreaId = true;
    action.battleNpcId      = spawnPoint->battleNpcId;
    action.battleNpcPoolId  = spawnPoint->battleNpcPoolId;
    // The resolver routes the instance-slotted id it handed the script; the
    // no-resolver fallback has no instance and stays on slot 0.
    const std::optional<std::uint32_t> routedActorId =
        ReadActorIdArgument(call.arguments, 2);
    action.actorId              = routedActorId.value_or(MakeContentBattleNpcActorId(
        spawnPoint->zoneId,
        0,
        ContentBattleNpcMemberNumber(*spawnPoint)));
    action.contentActorClassId  = spawnPoint->actorClassId;
    action.contentActorUniqueId = std::string(spawnPoint->uniqueId);
    action.contentActorPosition = spawnPoint->position;

    // The script's optional class override and display name trail the routed
    // actor id, or follow the content area directly without a resolver.
    const std::size_t overrideIndex = routedActorId.has_value() ? 3 : 2;
    if (overrideIndex < call.arguments.size() &&
        call.arguments[overrideIndex].type != lua::LuaCallbackArgumentType::Nil)
    {
        const std::optional<std::uint32_t> classOverride =
            ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, overrideIndex);
        if (!classOverride.has_value() ||
            *classOverride < kSnpcCompanionClassFirst ||
            *classOverride > kSnpcCompanionClassLast)
        {
            ShowWarningFmt(
                "spawnBattleNpcById {} dropped: class override {} is not a companion class",
                spawnPoint->battleNpcId,
                classOverride.value_or(0));
            return std::nullopt;
        }
        action.contentActorClassOverride = *classOverride;
    }
    action.contentActorDisplayName =
        ReadStringArgument(call.arguments, overrideIndex + 1).value_or(std::string());
    // Absent or nil keeps the spawn row's level; a non-number drops the spawn.
    const std::optional<std::uint32_t> level =
        ReadOptionalUnsignedArgument<std::uint32_t>(call.arguments, overrideIndex + 2, 0U);
    if (!level.has_value())
    {
        return std::nullopt;
    }
    action.contentActorLevelOverride =
        *level == 0U ? 0U : static_cast<std::uint16_t>(std::min(*level, kMaxContentActorLevel));
    return action;
}

} // namespace bahamut::map
