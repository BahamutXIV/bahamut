#pragma once

// Internal to src/map/lua/*.cpp: shared state and helpers of the Lua handle resolver.

#include "lua_handle_resolver.h"

#include "actor/character_state.h"
#include "actor/status_effect.h"
#include "content/content_state.h"
#include "inventory/retainer_storage.h"
#include "lua_binding_arguments.h"
#include "session_lifecycle.h"

#include <array>
#include <chrono>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace bahamut::map
{

using lua::LuaHandleKey;
using lua::LuaHandleTable;
using lua::LuaHandleValue;

using ContentAreaView = std::ranges::join_view<std::span<const std::span<const MapContentAreaState>>>;

inline constexpr std::uint32_t kLuaInstanceHandleActorId       = 0x5ff80003U;
inline constexpr std::uint32_t kSyntheticContentAreaHandleBase = 0xf0000000U;
inline constexpr char          kMethodPathSeparator            = '\x1f';

// Readers over handle values. A mistyped or absent value yields nullopt or nullptr.
[[nodiscard]] LuaHandleValue MakeHandleTable(
    std::initializer_list<std::pair<const std::string, LuaHandleValue>> fields);

[[nodiscard]] const LuaHandleTable* AsHandleTable(const LuaHandleValue& value);

[[nodiscard]] std::optional<double> AsHandleNumber(const LuaHandleValue& value);

[[nodiscard]] std::optional<std::string> AsHandleString(const LuaHandleValue& value);

[[nodiscard]] std::optional<bool> AsHandleBoolean(const LuaHandleValue& value);

[[nodiscard]] const LuaHandleValue* FindHandleValueField(
    const LuaHandleValue& tableValue,
    std::string_view      name);

[[nodiscard]] const LuaHandleValue* FindHandleTableField(
    const LuaHandleTable& table,
    std::string_view      name);

[[nodiscard]] std::optional<std::uint32_t> HandleEntityActorId(
    const LuaHandleValue& value);

// Helpers shared by the resolver translation units.
[[nodiscard]] bool HasNamePrefix(
    std::string_view value,
    std::string_view prefix);

[[nodiscard]] std::uint64_t SessionRegistrationIdentity(const MapSession& session) noexcept;

[[nodiscard]] const CharacterScenarioQuest* FindSessionScenarioQuest(
    const MapSession& session,
    std::uint64_t     characterId,
    std::uint64_t     questId);

[[nodiscard]] const MapLuaStaticActorEntry* FindStaticActorEntry(
    std::span<const MapLuaStaticActorEntry> entries,
    std::uint64_t                           actorId);

[[nodiscard]] const MapDirectorState* FindSessionDirector(
    const MapSession& session,
    std::uint64_t     actorId);

[[nodiscard]] std::string AppendMethodPath(
    std::string_view path,
    std::string_view name);

[[nodiscard]] std::uint32_t ContentInstanceSlotFor(
    const ContentAreaView& contentAreas,
    std::uint32_t          contentAreaId);

[[nodiscard]] const MapContentActorState* FindContentAreaActor(
    const ContentAreaView& contentAreas,
    std::uint64_t          actorId);

[[nodiscard]] bool IsContentRosterPlayerAttacking(const MapSession& session, const ContentAreaView& contentAreas);

[[nodiscard]] std::optional<CharacterPosition> PlayerPosition(
    const MapSession&                       session,
    const std::optional<CharacterPosition>& pending);

[[nodiscard]] LuaHandleValue MakeStatusEffectsHandle();

[[nodiscard]] std::uint32_t NormalizeStatusEffectId(std::uint64_t statusEffectId);

[[nodiscard]] std::uint32_t PackedStatusEffectId(std::uint64_t statusEffectId);

[[nodiscard]] LuaHandleValue MakeArray(std::vector<LuaHandleValue> elements);

[[nodiscard]] std::string PublicMethodName(std::string_view methodPath);

[[nodiscard]] LuaHandleValue MakeLocalVarsArray(const std::map<std::string, double>& variables);

[[nodiscard]] std::optional<std::uint64_t> ExactServerItemId(const LuaHandleValue& value);

[[nodiscard]] bool IsCharacterVarExpired(const CharacterVar& var);

template <typename T>
[[nodiscard]] std::optional<T> AsHandleUnsigned(const LuaHandleValue& value)
{
    const std::optional<double> number = AsHandleNumber(value);
    if (!number.has_value() || *number < 0.0 || !IsIntegerInRange<T>(*number))
    {
        return std::nullopt;
    }
    return static_cast<T>(*number);
}

template <typename T>
[[nodiscard]] std::optional<T> AsHandleSigned(const LuaHandleValue& value)
{
    const std::optional<double> number = AsHandleNumber(value);
    if (!number.has_value() || !IsIntegerInRange<T>(*number))
    {
        return std::nullopt;
    }
    return static_cast<T>(*number);
}

// Optional-argument readers: nil is "not given" and yields the fallback; a
// present value of the wrong type, a fraction or a non-finite number is nullopt.
[[nodiscard]] inline bool IsHandleNil(const LuaHandleValue& value)
{
    return std::holds_alternative<std::monostate>(value.value);
}

template <typename T>
[[nodiscard]] std::optional<T> HandleUnsignedOr(const LuaHandleValue& value, T fallback)
{
    return IsHandleNil(value) ? std::optional<T>(fallback) : AsHandleUnsigned<T>(value);
}

template <typename T>
[[nodiscard]] std::optional<T> HandleSignedOr(const LuaHandleValue& value, T fallback)
{
    return IsHandleNil(value) ? std::optional<T>(fallback) : AsHandleSigned<T>(value);
}

[[nodiscard]] inline std::optional<std::string> HandleStringOr(const LuaHandleValue& value, std::string fallback)
{
    return IsHandleNil(value) ? std::optional<std::string>(std::move(fallback)) : AsHandleString(value);
}

[[nodiscard]] inline std::optional<bool> HandleBooleanOr(const LuaHandleValue& value, bool fallback)
{
    return IsHandleNil(value) ? std::optional<bool>(fallback) : AsHandleBoolean(value);
}

struct MapLuaHandleResolver::Impl
{
    struct GrandCompanyState
    {
        std::uint8_t gcCurrent;
        std::uint8_t gcRankLimsa;
        std::uint8_t gcRankGridania;
        std::uint8_t gcRankUldah;

        std::uint8_t& Rank(std::uint32_t company)
        {
            return company == 1U ? gcRankLimsa : company == 2U ? gcRankGridania
                                                               : gcRankUldah;
        }
    };

    [[nodiscard]] GrandCompanyState GrandCompany(const CharacterCore& character) const
    {
        const auto pending = pendingGrandCompanies.find(character.id);
        return pending != pendingGrandCompanies.end() ? pending->second : GrandCompanyState{ character.gcCurrent, character.gcRankLimsa, character.gcRankGridania, character.gcRankUldah };
    }

    GrandCompanyState& PendingGrandCompany(const CharacterCore& character) const
    {
        // Recorded writes apply after the hook; retain their order for admission and reads.
        return pendingGrandCompanies.try_emplace(character.id, GrandCompany(character)).first->second;
    }

    void ProjectGrandCompany(std::map<std::string, LuaHandleValue>& fields, const CharacterCore& character) const
    {
        const auto state         = GrandCompany(character);
        fields["gcCurrent"]      = static_cast<double>(state.gcCurrent);
        fields["gcRankLimsa"]    = static_cast<double>(state.gcRankLimsa);
        fields["gcRankGridania"] = static_cast<double>(state.gcRankGridania);
        fields["gcRankUldah"]    = static_cast<double>(state.gcRankUldah);
    }

    struct StatusOverlay
    {
        std::optional<std::uint64_t> duration;
        std::optional<std::uint64_t> magnitude;
        std::optional<std::uint64_t> tier;
        std::optional<std::uint64_t> extra;
        // Keep a read-after-write overlay attached to the status instance
        // that produced it; a same-id re-add must not inherit old values.
        std::uint64_t instanceGeneration = 0;
    };

    struct StatusMembershipOverlay
    {
        bool          present        = false;
        std::uint32_t statusEffectId = 0;
        std::uint32_t statusId       = 0;
        std::uint8_t  tier           = 0;
        std::uint64_t magnitude      = 0;
        std::uint32_t duration       = 0;
        std::uint32_t tick           = 0;
        std::uint64_t identity       = 0;
        std::uint64_t sequence       = 0;
    };

    explicit Impl(MapLuaDispatchContext contextIn)
    : context(std::move(contextIn))
    , contentAreaSpans{ context.session.contentAreas, {} }
    , contentAreas(std::span<const std::span<const MapContentAreaState>>(contentAreaSpans))
    {
        if (const auto* shared = context.session.guildleveParticipationView ? context.session.guildleveParticipationView() : nullptr)
        {
            contentAreaSpans[1] = { shared, 1 };
        }
        if (context.session.character.has_value())
        {
            nextQuestAdditionRegistrationGeneration =
                context.session.character->nextScenarioQuestRegistrationGeneration;
        }
    }

    Impl(const Impl&)            = delete;
    Impl& operator=(const Impl&) = delete;
    Impl(Impl&&)                 = delete;
    Impl& operator=(Impl&&)      = delete;

    // Source finishTalkTurn still addresses the removed local actor in this
    // dispatch. These snapshots expose only presentation, never operations.
    mutable std::map<std::uint32_t, CharacterLocalGuildleve> localTerminalPresentations;

    [[nodiscard]] const CharacterLocalGuildleve* LocalPresentation(lua::LuaQuestKey key) const;

    [[nodiscard]] std::uint64_t QuestIdentity(std::uint64_t registrationGeneration) const noexcept
    {
        constexpr std::uint64_t kQuestDomain = 0x5155455354524547ULL;
        return (SessionRegistrationIdentity(context.session) ^ kQuestDomain) *
                   1099511628211ULL ^
               registrationGeneration;
    }

    // The descriptor projects session state the resolver itself cannot change:
    // its inputs are const for the resolver's lifetime, and Lua-side writes go
    // to the overlays consulted alongside it. Building it once per resolver is
    // what makes a hook that calls many player methods affordable.
    void RefreshDescriptor() const;

    MapLuaDispatchContext                                        context;
    std::optional<std::vector<MapLuaStaticActorEntry>>           worldActorsSnapshot;
    std::optional<std::vector<lua::LuaCallbackActorLookupEntry>> playersInWorldSnapshot;
    // Both spans stay read-only for the dispatch; owned areas take lookup precedence.
    std::array<std::span<const MapContentAreaState>, 2>                      contentAreaSpans;
    ContentAreaView                                                          contentAreas;
    mutable std::vector<MapLuaHandleIntent>                                  intents;
    mutable std::vector<MapLuaStatusUpdateIntent>                            statusUpdateIntents;
    mutable std::uint64_t                                                    nextIntentSequence           = 1;
    mutable std::uint64_t                                                    nextStatusMembershipIdentity = 1;
    mutable std::map<std::pair<std::uint64_t, std::uint64_t>, std::uint64_t> statusRemovedAt;
    mutable std::map<std::pair<std::uint64_t, std::uint64_t>, std::uint64_t> statusAddedAt;
    // Clock reading for status expiry, taken once when the dispatch starts.
    const std::uint64_t statusNowMillis = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
    mutable std::map<std::pair<std::uint64_t, std::uint64_t>, StatusMembershipOverlay> statusMembership;
    mutable std::map<std::pair<std::uint64_t, std::uint64_t>, StatusOverlay>           statusOverlays;
    mutable std::optional<CharacterPosition>                                           playerPosition;
    mutable std::optional<std::uint32_t>                                               pendingPlayerMp;
    mutable std::map<std::uint32_t, GrandCompanyState>                                 pendingGrandCompanies;
    mutable std::optional<std::uint32_t>                                               pendingRetainerActorId;
    mutable std::optional<RetainerStorageLoadResult>                                   retainerStorage;
    // The player as this dispatch's saved transfers leave it, and those transfers.
    mutable std::optional<CharacterCore>                                    transferPlayer;
    mutable std::vector<std::shared_ptr<const RetainerTransferTransaction>> savedTransfers;
    mutable bool                                                            transferOutcomeUnknown = false;
    mutable std::shared_ptr<RetainerTransferTransaction>                    unknownTransfer;
    mutable std::map<std::string, std::int32_t>                             characterVars;
    mutable std::map<std::string, std::uint32_t>                            localVars;
    mutable std::set<std::string>                                           characterVarClearedPrefixes;
    mutable std::map<std::uint16_t, std::vector<CharacterInventoryItem>>    itemPackageItems;
    mutable std::set<std::uint16_t>                                         itemPackageItemsSeeded;
    mutable std::map<std::uint64_t, std::uint32_t>                          questPhases;
    mutable std::map<std::uint64_t, std::uint32_t>                          questFlags;
    mutable std::map<std::pair<std::uint64_t, std::uint8_t>, std::uint16_t> questCounters;
    mutable std::set<std::string>                                           questTransitionMarkers;
    mutable std::map<std::uint64_t, std::uint64_t>                          questTombstones;
    // AddQuest lookup entries are visible to later reads in this dispatch;
    // saved state is still applied only after recorded-call conversion.
    mutable std::set<std::uint64_t>                                          questAdditions;
    mutable std::map<std::uint64_t, std::uint64_t>                           questAdditionIdentities;
    mutable std::uint64_t                                                    nextQuestAdditionRegistrationGeneration = 1;
    mutable std::set<std::uint32_t>                                          generatedDirectorActorIds;
    mutable std::map<std::uint32_t, std::string>                             generatedDirectorPaths;
    mutable std::map<std::uint32_t, std::pair<std::uint16_t, std::uint32_t>> generatedGuildleves;
    mutable std::map<std::uint32_t, std::pair<std::uint32_t, std::uint32_t>> generatedContentAreas;
    mutable std::map<std::string, std::pair<std::uint32_t, std::uint32_t>>   generatedContentAreaSignatures;
    mutable std::map<std::uint32_t, std::uint32_t>                           generatedContentActors;
    mutable std::map<std::uint32_t, std::uint64_t>                           generatedContentAreaTombstones;
    mutable std::map<std::uint32_t, std::uint64_t>                           generatedContentAreaGenerations;
    mutable std::map<std::uint32_t, std::uint64_t>                           generatedContentAreaTombstoneGenerations;
    mutable std::map<std::uint32_t, std::uint64_t>                           generatedContentActorGenerations;
    mutable std::map<std::uint32_t, std::uint64_t>                           generatedDirectorGenerations;
    // Provisional content handles need identities independent of their
    // deterministic actor ids so re-registration cannot retain stale handles.
    mutable std::uint64_t                                        nextGeneratedIdentity = 1;
    mutable std::map<std::uint32_t, std::uint64_t>               generatedDirectorIdentities;
    mutable std::map<std::uint32_t, std::uint64_t>               generatedContentAreaIdentities;
    mutable std::map<std::uint32_t, std::uint64_t>               generatedContentActorIdentities;
    mutable std::map<std::uint32_t, std::uint32_t>               contentSpawnCounts;
    mutable bool                                                 descriptorBuilt = false;
    mutable LuaHandleValue                                       playerDescriptor;
    mutable std::map<std::string, lua::LuaCallbackTableFunction> descriptorMethods;

    [[nodiscard]] std::uint64_t NextGeneratedIdentity() const noexcept
    {
        const std::uint64_t identity = nextGeneratedIdentity;
        ++nextGeneratedIdentity;
        return identity;
    }

    [[nodiscard]] bool GeneratedAreaIsCurrent(std::uint32_t areaId) const
    {
        const auto tombstone = generatedContentAreaTombstoneGenerations.find(areaId);
        if (tombstone == generatedContentAreaTombstoneGenerations.end())
        {
            return true;
        }
        const auto current = generatedContentAreaGenerations.find(areaId);
        return current != generatedContentAreaGenerations.end() &&
               current->second != tombstone->second;
    }

    // A CharVar as this call sees it: its pending write, else its persisted
    // value unless a clear earlier in the call covered its prefix. A clear
    // erases pending writes, so one that exists was made after it.
    [[nodiscard]] std::optional<std::int32_t> CurrentCharVar(const std::string& name) const;

    // True when the journal has no slot for a quest it does not already hold.
    [[nodiscard]] bool QuestJournalFull(std::uint64_t questId) const;

    void AddQuestAddition(std::uint64_t questId) const;

    // Removes the quest for the rest of the call. Intents recorded before this
    // point keep their place; later calls see the quest as gone.
    void TombstoneQuest(std::uint64_t questId) const;

    void RemoveQuestAddition(std::uint64_t questId) const;

    void PruneGeneratedDirector(std::uint32_t actorId) const;

    void RememberGeneratedDirector(std::uint32_t actorId, bool forceNew) const
    {
        generatedDirectorActorIds.insert(actorId);
        const auto identity = generatedDirectorIdentities.find(actorId);
        if (forceNew || identity == generatedDirectorIdentities.end())
        {
            generatedDirectorIdentities[actorId] = NextGeneratedIdentity();
        }
    }

    void RememberGeneratedContentArea(
        std::uint32_t handleActorId,
        std::uint32_t directorActorId,
        std::uint32_t areaId,
        bool          forceNew) const;

    void RememberGeneratedContentActor(
        std::uint32_t actorId,
        std::uint32_t areaId,
        bool          forceNew) const;

    [[nodiscard]] bool HasGeneratedIdentity(std::uint32_t actorId) const
    {
        if ((actorId & 0xf0000000U) == kSyntheticContentAreaHandleBase &&
            generatedContentAreaTombstones.count(actorId & 0x0fffffffU) != 0)
        {
            return true;
        }
        return generatedContentAreas.count(actorId) != 0 ||
               generatedContentActors.count(actorId) != 0 ||
               generatedDirectorActorIds.count(actorId) != 0;
    }

    [[nodiscard]] bool IsGeneratedTombstoneBefore(
        LuaHandleKey  key,
        std::uint64_t sequence) const;

    void TombstoneGeneratedContentArea(std::uint32_t areaId, std::uint64_t sequence) const
    {
        const auto found = generatedContentAreaTombstones.find(areaId);
        if (found == generatedContentAreaTombstones.end() || sequence < found->second)
        {
            generatedContentAreaTombstones[areaId] = sequence;
        }
        const auto generation = generatedContentAreaGenerations.find(areaId);
        generatedContentAreaTombstoneGenerations[areaId] =
            generation == generatedContentAreaGenerations.end() ? 0 : generation->second;
    }

    [[nodiscard]] std::optional<std::uint64_t> GeneratedDirectorIdentity(
        std::uint32_t actorId) const;

    std::vector<CharacterInventoryItem>& ProjectedPackage(std::uint16_t packageId) const;

    // The summoned retainer's actor, or the one this dispatch asked the runtime
    // to summon: the handle exists before the recorded spawn applies.
    [[nodiscard]] bool IsRetainerActor(std::uint64_t actorId) const
    {
        const MapSession& session = context.session;
        return (session.sentRetainerSpawn && session.currentSpawnedRetainer.has_value() &&
                session.currentSpawnedRetainer->actorId == actorId) ||
               (pendingRetainerActorId.has_value() && *pendingRetainerActorId == actorId);
    }

    // The summoned retainer's stored packages, read once per dispatch. Null
    // unless the session's character summoned the retainer and still holds it.
    [[nodiscard]] const RetainerStorage* SummonedRetainerStorage() const;

    // Both halves of a trade are bound to what the widget displayed: the
    // script takes this view when it opens the widget and after each change,
    // and a selection names its slot only. "p:<package>:<slot>" and
    // "r:<package>:<slot>" map the player's and the retainer's transferable
    // slots to their server item ids. nil while the retainer is not summoned
    // for this event, or while an inventory reload holds the session.
    [[nodiscard]] LuaHandleValue RetainerTradeSnapshot() const;

    [[nodiscard]] static LuaHandleValue TransferReply(const bool transferred, const bool refresh)
    {
        return LuaHandleValue::Table({ { "transferred", LuaHandleValue(transferred) }, { "refresh", LuaHandleValue(refresh) } });
    }

    // Entrusts to or retrieves from the summoned retainer through one
    // transaction over both owners. arguments: entrust, the item reference the
    // client returned (actorId, unknown, itemPackage, slot; itemPackage is the
    // storage package id), the count, and the server item id the widget
    // displayed in that slot. The reply says whether the transfer Saved
    // and whether the displayed view may have changed. On Saved the working
    // copies of both owners hold the result and the caller applies it into the
    // live session; on Unknown the caller reconciles it.
    [[nodiscard]] LuaHandleValue TransferRetainerItem(std::span<const LuaHandleValue> arguments) const;

    // Deletes a stack of the summoned retainer. arguments: the item reference,
    // the count and the displayed server item id, as for a transfer, which
    // this also matches in its reply.
    [[nodiscard]] LuaHandleValue DiscardRetainerItem(std::span<const LuaHandleValue> arguments) const;

    [[nodiscard]] LuaHandleValue ChangeRetainerItem(RetainerTransferDirection direction, std::span<const LuaHandleValue> arguments) const;

    [[nodiscard]] bool EntityExists(lua::LuaEntityKey key) const;

    [[nodiscard]] std::uint64_t EntityIdentity(lua::LuaEntityKey key) const;

    [[nodiscard]] std::optional<std::uint64_t> HandleIdentity(LuaHandleKey key) const;

    [[nodiscard]] bool ZoneExists(lua::LuaZoneKey key) const;

    [[nodiscard]] bool ValidateTarget(LuaHandleKey key) const;

    [[nodiscard]] bool ValidateValue(
        const LuaHandleValue& value,
        std::uint64_t         sequence = 0) const;

    [[nodiscard]] std::uint64_t NextSequence() const
    {
        return nextIntentSequence++;
    }

    [[nodiscard]] std::pair<std::uint64_t, std::uint64_t> StatusKey(
        std::uint64_t ownerActorId,
        std::uint64_t statusEffectId) const
    {
        return { ownerActorId, NormalizeStatusEffectId(statusEffectId) };
    }

    [[nodiscard]] const StatusMembershipOverlay* ProjectedStatus(
        std::uint64_t ownerActorId,
        std::uint64_t statusEffectId) const
    {
        const auto found = statusMembership.find(StatusKey(ownerActorId, statusEffectId));
        return found == statusMembership.end() ? nullptr : &found->second;
    }

    [[nodiscard]] bool HasProjectedStatus(
        std::uint64_t ownerActorId,
        std::uint64_t statusEffectId) const;

    // A non-player current target (a mob) projects the statuses its dispatch
    // snapshot carried; a removal in this call hides the status from later reads.
    [[nodiscard]] const StatusEffect* FindTargetStatus(
        std::uint64_t ownerActorId,
        std::uint64_t statusEffectId) const;

    // False, with nothing remembered, when a present argument is not a valid
    // whole number.
    [[nodiscard]] bool RememberStatusAdded(
        std::uint64_t                   ownerActorId,
        std::uint64_t                   statusEffectId,
        std::span<const LuaHandleValue> arguments,
        std::uint64_t                   sequence) const;

    void RememberStatusRemoved(
        std::uint64_t ownerActorId,
        std::uint64_t statusEffectId,
        std::uint64_t sequence) const
    {
        const auto key        = StatusKey(ownerActorId, statusEffectId);
        statusMembership[key] = StatusMembershipOverlay{ .sequence = sequence };
        statusRemovedAt[key]  = sequence;
        statusOverlays.erase(key);
    }

    [[nodiscard]] std::uint64_t ExpectedInstanceGeneration(LuaHandleKey key) const;

    void Record(LuaHandleKey key, std::string_view name, std::span<const LuaHandleValue> arguments, std::uint64_t sequence = 0) const;
};

// Result of an arm run lifted out of ResolveEntity, CallEntityMethod or
// CallEntityMethodResults. It is handled once a return statement of the run
// executed, so a handled nullopt stays distinct from falling through to the
// next arm.
template <typename Value>
struct ArmResultOf
{
    bool                 handled = false;
    std::optional<Value> value;

    ArmResultOf() = default;

    template <typename T>
        requires(!std::same_as<std::remove_cvref_t<T>, ArmResultOf> &&
                 std::is_convertible_v<T, std::optional<Value>>)
    ArmResultOf(T&& result)
    : handled(true)
    , value(std::forward<T>(result))
    {
    }

    explicit operator bool() const noexcept
    {
        return handled;
    }
};

using ArmResult        = ArmResultOf<LuaHandleValue>;
using ResultsArmResult = ArmResultOf<std::vector<LuaHandleValue>>;

// The locals ResolveEntity shares with the arm runs lifted out of it. The arm
// bodies keep their original identifiers.
struct ResolveEntityScope
{
    struct AddMethod
    {
        std::map<std::string, LuaHandleValue>& fields;

        void operator()(std::string_view name) const
        {
            fields.emplace(std::string(name), LuaHandleValue::Method(std::string(name)));
        }
    };

    const std::shared_ptr<MapLuaHandleResolver::Impl>& impl_;
    lua::LuaEntityKey                                  key;
    const MapSession&                                  session;
    std::map<std::string, LuaHandleValue>&             fields;
    AddMethod                                          method{ fields };
    std::uint32_t                                      requestedActorId = static_cast<std::uint32_t>(key.actorId);

    void                    AddMappedNpcZoneMethod() const;
    [[nodiscard]] ArmResult ResolveGeneratedContent() const;
    [[nodiscard]] ArmResult ResolveCurrentTargetActor() const;
    [[nodiscard]] ArmResult ResolveContentActor() const;
    [[nodiscard]] ArmResult ResolveGeneratedDirector() const;
    [[nodiscard]] ArmResult ResolveRegisteredDirector() const;
    [[nodiscard]] ArmResult ResolveStaticActor() const;
    [[nodiscard]] ArmResult ResolveWorldHandles() const;
    [[nodiscard]] ArmResult ResolveWorldPlayer() const;
    [[nodiscard]] ArmResult ResolveRetainerActor() const;
    [[nodiscard]] ArmResult ResolvePlayerArms() const;
};

// The locals CallEntityMethod shares with the arm runs lifted out of it.
struct CallEntityScope
{
    const std::shared_ptr<MapLuaHandleResolver::Impl>& impl_;
    const MapLuaHandleResolver&                        resolver;
    lua::LuaEntityKey                                  key;
    std::string_view                                   name;
    std::span<const LuaHandleValue>                    arguments;
    const MapSession&                                  session;
    bool                                               isPlayer;
    const CharacterCore*                               character;

    static constexpr std::string_view contentRosterPrefix = "contentRoster\x1f";

    // The facade's ResolveEntity, under the name the arm bodies call.
    [[nodiscard]] std::optional<LuaHandleValue> ResolveEntity(lua::LuaEntityKey target) const
    {
        return resolver.ResolveEntity(target);
    }

    [[nodiscard]] std::optional<LuaHandleValue> ResolveStatus(lua::LuaStatusKey target) const
    {
        return resolver.ResolveStatus(target);
    }

    [[nodiscard]] std::optional<LuaHandleValue> CallEntityMethod(
        lua::LuaEntityKey               target,
        std::string_view                method,
        std::span<const LuaHandleValue> methodArguments) const
    {
        return resolver.CallEntityMethod(target, method, methodArguments);
    }

    [[nodiscard]] ArmResult CallNpcActorArms() const;
    [[nodiscard]] ArmResult CallGuildleveInteractionArm() const;
    [[nodiscard]] ArmResult CallEnmityArms() const;
    [[nodiscard]] ArmResult CallContentRosterArm() const;
    [[nodiscard]] ArmResult CallRegisteredDirectorArms() const;
    [[nodiscard]] ArmResult CallActorQueryArms() const;
    [[nodiscard]] ArmResult CallGeneratedContentActorArm() const;
    [[nodiscard]] ArmResult CallGeneratedContentAreaArms() const;
    [[nodiscard]] ArmResult CallGeneratedDirectorArms() const;
    [[nodiscard]] ArmResult CallStatusEffectsReadArm() const;
    [[nodiscard]] ArmResult CallStatusEffectArms() const;
    [[nodiscard]] ArmResult CallItemPackageArms() const;
    [[nodiscard]] ArmResult CallWorldManagerArm() const;
    [[nodiscard]] ArmResult CallQuestQueryArms() const;
    [[nodiscard]] ArmResult CallQuestArms() const;
    [[nodiscard]] ArmResult CallWorldPlayerVarArm() const;
    [[nodiscard]] ArmResult CallContentGateArm() const;
    [[nodiscard]] ArmResult CallWorldPlayerArms() const;
    [[nodiscard]] ArmResult CallRetainerPackageArm() const;
    [[nodiscard]] ArmResult CallRetainerBazaarArms() const;
    [[nodiscard]] ArmResult CallRetainerSpawnArm() const;
    [[nodiscard]] ArmResult CallCraftingArms() const;
    [[nodiscard]] ArmResult CallGuildleveRewardArm() const;
    [[nodiscard]] ArmResult CallGuildleveJournalArms() const;
    [[nodiscard]] ArmResult CallPlayerPreGuardArms() const;
    [[nodiscard]] ArmResult CallBehestArm() const;
    [[nodiscard]] ArmResult CallPlayerDolTradeArms() const;
    [[nodiscard]] ArmResult CallPlayerCharVarArm() const;
    [[nodiscard]] ArmResult CallPartyRosterArm() const;
    [[nodiscard]] ArmResult CallPlayerStateArms() const;
    [[nodiscard]] ArmResult CallPlayerEventArms() const;
    [[nodiscard]] ArmResult CallPlayerServiceArms() const;
    [[nodiscard]] ArmResult CallPlayerTargetArms() const;
    [[nodiscard]] ArmResult CallPlayerStatArms() const;
    [[nodiscard]] ArmResult CallPlayerCleanupArms() const;
};

// The locals CallEntityMethodResults shares with the arm runs lifted out of it.
struct CallResultsScope
{
    const std::shared_ptr<MapLuaHandleResolver::Impl>& impl_;
    const MapLuaHandleResolver&                        resolver;
    lua::LuaEntityKey                                  key;
    std::string_view                                   name;
    std::span<const LuaHandleValue>                    arguments;

    // The facade's CallEntityMethod, under the name the arm bodies call.
    [[nodiscard]] std::optional<LuaHandleValue> CallEntityMethod(
        lua::LuaEntityKey               target,
        std::string_view                method,
        std::span<const LuaHandleValue> methodArguments) const
    {
        return resolver.CallEntityMethod(target, method, methodArguments);
    }

    [[nodiscard]] ResultsArmResult                           CallWorldZoneLookupArm() const;
    [[nodiscard]] ResultsArmResult                           CallLocalGuildlevePublisherArm() const;
    [[nodiscard]] ResultsArmResult                           CallPartyEntrantsArm() const;
    [[nodiscard]] ResultsArmResult                           CallSynthesisArm() const;
    [[nodiscard]] std::optional<std::vector<LuaHandleValue>> CallApplyInventoryOperations() const;
};

} // namespace bahamut::map
