#include "lua_handle_resolver_internal.h"

#include "faction_credits.h"
#include "guildleve_journal.h"
#include "guildleve_publisher_data.h"
#include "guildleve_schedule.h"
#include "map_settings.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <exception>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace bahamut::map
{

namespace
{

[[nodiscard]] std::pair<std::uint32_t, std::uint32_t> guildleveSecondReward(const GuildlevePublisherReward& reward)
{
    // The two display slots show gil followed by the first non-gil reward.
    const auto item     = reward.item1 != 0 && reward.item1 != kGilItemId && reward.quantity1 > 0 ? reward.item1 : reward.item2;
    const auto quantity = reward.item1 != 0 && reward.item1 != kGilItemId && reward.quantity1 > 0 ? reward.quantity1 : reward.quantity2;
    return item != 0 && item != kGilItemId && quantity > 0 ? std::pair{ item, quantity } : std::pair{ 0U, 0U };
}

[[nodiscard]] bool isGuildleveHistory(const CharacterRegionalGuildleve& row)
{
    using State = CharacterRegionalGuildleve::AttemptState;
    return row.state == State::Failed || (row.state == State::Completed && row.rewardClaimed);
}

} // namespace

ArmResult CallEntityScope::CallGuildleveRewardArm() const
{
    if (isPlayer && (name == "joinLeaderGuildleve" || name == "linkLeaderGuildleve" || name == "getPendingGuildleveRewards" || name == "getGuildleveReward" || name == "claimGuildleveReward" || name == "openGuildleveBonusChest" ||
                     name == "getLocalGuildleveDeliveries" || name == "claimLocalGuildleveReward" || name == "abandonLocalGuildleve" ||
                     name == "unlockAchievementCategory" || name == "claimAchievementReward"))
    {
        if (impl_->context.guildleveRewardHandler)
        {
            std::optional<CharacterLocalGuildleve> prior;
            if ((name == "claimLocalGuildleveReward" || name == "abandonLocalGuildleve") && arguments.size() == 4)
            {
                if (const auto id = AsHandleUnsigned<std::uint32_t>(arguments[0]))
                {
                    if (const auto row = impl_->LocalPresentation({ key.actorId, *id }))
                    {
                        prior = *row;
                    }
                }
            }
            auto result = impl_->context.guildleveRewardHandler(static_cast<std::uint32_t>(key.actorId), name, arguments);
            if (prior && result && AsHandleBoolean(*result) == true)
            {
                impl_->localTerminalPresentations[prior->questId] = *prior;
            }
            return result;
        }
        return name == "claimGuildleveReward" ? LuaHandleValue(false) : LuaHandleValue();
    }

    return {};
}

ArmResult CallEntityScope::CallGuildleveJournalArms() const
{
    if (isPlayer && name == "getLocalGuildleveCraftResults")
    {
        if (arguments.size() != 1 || !impl_->context.localGuildlevePublisherDefinitions || session.localGuildleveSaving || session.synthesisReloadPending)
        {
            return LuaHandleValue();
        }
        const auto id = AsHandleUnsigned<std::uint32_t>(arguments[0]);
        if (!id || !*id)
        {
            return LuaHandleValue();
        }
        const auto definitions = impl_->context.localGuildlevePublisherDefinitions();
        const auto snapshot    = ReadLocalGuildleveCraftSnapshot(character->id, *id, definitions);
        if (!snapshot.applied || !snapshot.journal.attempt)
        {
            return LuaHandleValue();
        }
        const auto source = std::find_if(definitions.begin(), definitions.end(), [&](const auto& entry)
                                         {
                                             return entry.guildleveId == *id;
                                         });
        if (source == definitions.end())
        {
            return LuaHandleValue();
        }
        const auto                             objectiveQuantity = source->variants[snapshot.journal.attempt->variant - 1].objectiveQuantity;
        std::uint64_t                          produced          = 0;
        std::uint32_t                          successes         = 0;
        bool                                   pending           = false;
        std::map<std::int64_t, LuaHandleValue> receipts;
        for (const auto& receipt : snapshot.receipts)
        {
            if (receipt.guildleveId != *id || receipt.variant != snapshot.journal.attempt->variant || receipt.generation != snapshot.journal.attempt->generation)
            {
                continue;
            }
            pending = pending || receipt.outcome == LocalGuildleveCraftReceipt::Outcome::Reserved;
            if (receipt.outcome == LocalGuildleveCraftReceipt::Outcome::Succeeded)
            {
                ++successes;
                produced += *receipt.outputQuantity;
            }
            std::map<std::string, LuaHandleValue> fields = {
                { "sequence", static_cast<double>(receipt.sequence) }, { "recipeId", static_cast<double>(receipt.recipeId) }, { "outcome", static_cast<double>(receipt.outcome) }
            };
            if (receipt.outputQuantity)
            {
                fields.emplace("outputQuantity", static_cast<double>(*receipt.outputQuantity));
                fields.emplace("finalQuality", *receipt.finalQuality);
            }
            receipts.emplace(static_cast<std::int64_t>(receipts.size() + 1), LuaHandleValue::Table(std::move(fields)));
        }
        return MakeHandleTable({ { "guildleveId", static_cast<double>(*id) }, { "variant", static_cast<double>(snapshot.journal.attempt->variant) }, { "generation", std::to_string(snapshot.journal.attempt->generation) }, { "state", static_cast<double>(snapshot.journal.attempt->state) }, { "attemptsRemaining", static_cast<double>(snapshot.journal.attempt->attemptsRemaining) }, { "successfulCrafts", static_cast<double>(successes) }, { "producedQuantity", std::to_string(produced) }, { "reservationPending", pending }, { "objectiveCreditHeld", false }, { "appraisalHeld", !snapshot.appraisalReady }, { "appraisalRating", static_cast<double>(snapshot.appraisalRating) }, { "appraisalIncrement", static_cast<double>(snapshot.appraisalIncrement) }, { "commissionId", static_cast<double>(snapshot.commissionId) }, { "plannedRewardQuantity", static_cast<double>(snapshot.plannedRewardQuantity) }, { "objectiveQuantity", static_cast<double>(objectiveQuantity) }, { "objectiveComplete", produced >= objectiveQuantity && snapshot.journal.attempt->state == CharacterLocalGuildleveAttempt::State::Completed }, { "receipts", LuaHandleValue::Table({}, std::move(receipts)) } });
    }
    if (isPlayer && name == "getLocalGuildleveAttempt")
    {
        if (arguments.size() != 1 || !impl_->context.localGuildlevePublisherDefinitions)
        {
            return LuaHandleValue();
        }
        const auto id = AsHandleUnsigned<std::uint32_t>(arguments[0]);
        if (!id || *id == 0)
        {
            return LuaHandleValue();
        }
        const auto definitions = impl_->context.localGuildlevePublisherDefinitions();
        const auto source      = std::find_if(definitions.begin(), definitions.end(), [&](const auto& entry)
                                              {
                                             return entry.guildleveId == *id;
                                              });
        if (source == definitions.end() || source->recommendedClass == 1)
        {
            return LuaHandleValue();
        }
        const auto& rows = character->localGuildleves;
        const auto  row  = std::find_if(rows.begin(), rows.end(), [&](const auto& entry)
                                        {
                                          return entry.questId == *id;
                                        });
        if (row == rows.end() || std::count_if(rows.begin(), rows.end(), [&](const auto& entry)
                                               {
                                                   return entry.questId == *id;
                                               }) != 1)
        {
            return LuaHandleValue();
        }
        if (!row->attempt)
        {
            return MakeHandleTable({ { "guildleveId", static_cast<double>(*id) }, { "slot", static_cast<double>(row->slot) }, { "reconciliationHold", true } });
        }
        const auto& attempt = *row->attempt;
        if (attempt.variant < 1 || attempt.variant > 4 || attempt.generation == 0 || row->slot >= 8)
        {
            return LuaHandleValue();
        }
        const auto& variant = source->variants[attempt.variant - 1];
        if (variant.variant != attempt.variant || attempt.attemptsRemaining > variant.numberOfAttempts ||
            (attempt.state == CharacterLocalGuildleveAttempt::State::Accepted && attempt.attemptsRemaining != variant.numberOfAttempts))
        {
            return LuaHandleValue();
        }
        return MakeHandleTable({ { "guildleveId", static_cast<double>(*id) }, { "slot", static_cast<double>(row->slot) }, { "variant", static_cast<double>(attempt.variant) }, { "generation", std::to_string(attempt.generation) }, { "state", static_cast<double>(attempt.state) }, { "attemptsRemaining", static_cast<double>(attempt.attemptsRemaining) }, { "recommendedClass", static_cast<double>(source->recommendedClass) }, { "objectiveItemId", static_cast<double>(variant.objectiveItemId) }, { "objectiveQuantity", static_cast<double>(variant.objectiveQuantity) }, { "numberOfAttempts", static_cast<double>(variant.numberOfAttempts) }, { "reconciliationHold", false } });
    }
    if (isPlayer && name == "acceptLocalGuildlevePublisherOffer")
    {
        const auto* owner = FindStaticActorEntry(impl_->context.worldActors, session.currentEventOwner);
        if (!owner)
        {
            owner = FindStaticActorEntry(impl_->context.staticActors, session.currentEventOwner);
        }
        const auto* publisher = owner ? FindLocalGuildlevePublisher(owner->actorClassId) : nullptr;
        if (!owner || !publisher || !owner->classPath.ends_with("/PopulacePassiveGLPublisher") ||
            impl_->context.zoneId != publisher->zoneId || !owner->privateAreaName.empty() || session.localGuildleveSaving ||
            !impl_->context.localGuildlevePublisherDefinitions || arguments.size() != 7)
        {
            return LuaHandleValue();
        }
        const auto definitions = impl_->context.localGuildlevePublisherDefinitions();
        // An incomplete catalog or disabled runtime supplies no eligible definitions.
        if (definitions.empty())
        {
            return LuaHandleValue();
        }
        const auto pack           = AsHandleUnsigned<std::uint16_t>(arguments[0]);
        const auto position       = AsHandleUnsigned<std::uint8_t>(arguments[1]);
        const auto id             = AsHandleUnsigned<std::uint32_t>(arguments[2]);
        const auto confirmed      = AsHandleBoolean(arguments[5]);
        const auto retry          = AsHandleBoolean(arguments[6]);
        auto       readGeneration = [&](std::size_t index) -> std::optional<std::uint64_t>
        {
            const auto text = AsHandleString(arguments[index]);
            if (!text || text->empty())
            {
                return std::nullopt;
            }
            std::uint64_t value  = 0;
            const auto    parsed = std::from_chars(text->data(), text->data() + text->size(), value);
            return parsed.ec == std::errc{} && parsed.ptr == text->data() + text->size() && *text == std::to_string(value)
                       ? std::optional<std::uint64_t>{ value }
                       : std::nullopt;
        };
        const auto offerGeneration    = readGeneration(3);
        const auto expectedGeneration = readGeneration(4);
        if (!pack || !position || !id || !offerGeneration || !expectedGeneration || confirmed != true || !retry)
        {
            return LuaHandleValue();
        }
        const auto definition = std::find_if(definitions.begin(), definitions.end(), [&](const auto& entry)
                                             {
                                                 return entry.guildleveId == *id;
                                             });
        const auto classLevel = definition != definitions.end() && definition->recommendedClass <= std::numeric_limits<std::uint8_t>::max()
                                    ? character->classLevels.GetLevelForClassId(ClassIdFromValue(static_cast<std::uint8_t>(definition->recommendedClass))).value_or(0)
                                    : 0;
        // A publisher cannot issue a commission for a class the player does not hold.
        if (definition == definitions.end() || *position < 1 || *position > 4 || classLevel == 0 ||
            definition->variants[*position - 1].recommendedLevel > static_cast<std::uint32_t>(classLevel) + 5)
        {
            return LuaHandleValue();
        }

        struct SavingScope
        {
            const MapSession& owner;

            ~SavingScope()
            {
                owner.localGuildleveSaving = false;
            }
        };

        auto& savingSession                = impl_->context.session;
        savingSession.localGuildleveSaving = true;
        SavingScope scope{ savingSession };
        const auto  accepted = AcceptLocalGuildlevePublisherOffer(character->id, owner->actorClassId, *pack, *position, *id, *offerGeneration, *expectedGeneration, *retry, definitions);
        if (!accepted.saveResult.Succeeded() || !accepted.applied || !accepted.journal.attempt)
        {
            return LuaHandleValue();
        }
        const auto&                         attempt = *accepted.journal.attempt;
        const std::array<LuaHandleValue, 5> values  = { static_cast<double>(accepted.journal.slot), static_cast<double>(accepted.journal.questId), static_cast<double>(attempt.variant), std::to_string(attempt.generation), static_cast<double>(attempt.attemptsRemaining) };
        impl_->Record(LuaHandleKey::Entity(key), "publishSavedLocalGuildleve", values);
        return MakeHandleTable({ { "allowance", static_cast<double>(accepted.allowance) }, { "charged", accepted.charged }, { "variant", static_cast<double>(attempt.variant) }, { "generation", std::to_string(attempt.generation) } });
    }
    if (isPlayer && name == "visitLocalGuildlevePublisher")
    {
        const auto* owner = FindStaticActorEntry(impl_->context.worldActors, session.currentEventOwner);
        if (!owner)
        {
            owner = FindStaticActorEntry(impl_->context.staticActors, session.currentEventOwner);
        }
        const auto* publisher = owner ? FindLocalGuildlevePublisher(owner->actorClassId) : nullptr;
        if (!owner || !publisher || !owner->classPath.ends_with("/PopulacePassiveGLPublisher") ||
            impl_->context.zoneId != publisher->zoneId || !owner->privateAreaName.empty() ||
            !impl_->context.localGuildlevePublisherDefinitions || arguments.size() > 1)
        {
            return LuaHandleValue();
        }
        const auto selectedClass = arguments.empty() ? std::optional<std::uint32_t>{ ClassIdValue(character->parameters.mainSkill) } : AsHandleUnsigned<std::uint32_t>(arguments[0]);
        if (!selectedClass)
        {
            return LuaHandleValue();
        }
        const auto definitions = impl_->context.localGuildlevePublisherDefinitions();
        if (!arguments.empty() && !definitions.empty() && std::none_of(definitions.begin(), definitions.end(), [&](const auto& entry)
                                                                       {
                                                                           return entry.recommendedClass == *selectedClass;
                                                                       }))
        {
            return LuaHandleValue();
        }
        const auto level = *selectedClass <= std::numeric_limits<std::uint8_t>::max()
                               ? character->classLevels.GetLevelForClassId(ClassIdFromValue(static_cast<std::uint8_t>(*selectedClass))).value_or(0)
                               : std::uint16_t{ 0 };
        // An unheld selected class refuses before touching offers or allowances.
        if (!definitions.empty() && !arguments.empty() && level == 0)
        {
            return MakeHandleTable({ { "enabled", true }, { "refused", true } });
        }
        const auto snapshot = OpenLocalGuildlevePublisher(character->id, owner->actorClassId, *selectedClass, level, definitions, static_cast<std::int64_t>(std::time(nullptr)), ActiveMapSettings().guildleveResetUtcOffsetSeconds);
        if (!snapshot.visit.saveResult.Succeeded())
        {
            return LuaHandleValue();
        }
        if (!snapshot.enabled)
        {
            return MakeHandleTable({ { "enabled", false } });
        }
        std::map<std::int64_t, LuaHandleValue> packs;
        for (const auto& pack : snapshot.packs)
        {
            std::map<std::int64_t, LuaHandleValue> offers;
            for (std::size_t slot = 0; slot < pack.offers.size(); ++slot)
            {
                const auto& offer      = pack.offers[slot];
                const auto  definition = std::find_if(definitions.begin(), definitions.end(), [&](const auto& entry)
                                                      {
                                                         return entry.guildleveId == offer.guildleveId;
                                                      });
                if (offer.guildleveId == 0 || definition == definitions.end())
                {
                    offers.emplace(slot + 1, LuaHandleValue());
                    continue;
                }
                const auto& variant = definition->variants[slot];
                offers.emplace(slot + 1, MakeHandleTable({ { "guildleveId", static_cast<double>(offer.guildleveId) }, { "variant", static_cast<double>(offer.variant) }, { "generation", std::to_string(offer.generation) }, { "accepted", offer.accepted }, { "objectiveItemId", static_cast<double>(variant.objectiveItemId) }, { "objectiveQuantity", static_cast<double>(variant.objectiveQuantity) }, { "rewardItemId", static_cast<double>(variant.rewardItemId) }, { "rewardQuantity", static_cast<double>(variant.rewardQuantity) } }));
            }
            packs.emplace(pack.packId, MakeHandleTable({ { "classId", static_cast<double>(pack.classId) }, { "rank", static_cast<double>(pack.rank) }, { "offers", LuaHandleValue::Table({}, std::move(offers)) } }));
        }
        // Bands use recommended-level lower bounds 1/20/40. Keep native exact-level packs intact.
        constexpr std::array<std::uint32_t, 4>                        bounds = { 1, 20, 40, 256 };
        std::map<std::pair<std::uint32_t, std::uint8_t>, std::size_t> offerGroupSizes;
        std::size_t                                                   dwell = 1;
        for (const auto& definition : definitions)
        {
            if (definition.recommendedClass == *selectedClass && definition.issuingLocation == publisher->issuingLocation)
            {
                for (const auto& variant : definition.variants)
                {
                    dwell = std::max(dwell, ++offerGroupSizes[{ variant.recommendedLevel, variant.variant }]);
                }
            }
        }
        // Hold a visible offer row through its longest offer period so every persisted candidate remains reachable.
        const auto                             cycle = static_cast<std::uint64_t>(std::max<std::int64_t>(snapshot.visit.nextBoundaryUtc - kGuildleveBoundarySeconds, 0) / kGuildleveBoundarySeconds);
        std::map<std::int64_t, LuaHandleValue> bands;
        for (std::size_t band = 0; band < 3; ++band)
        {
            std::map<std::int64_t, LuaHandleValue> cards;
            for (std::size_t slot = 0; slot < 4; ++slot)
            {
                std::vector<const LocalGuildlevePublisherPack*> candidates;
                for (const auto& pack : snapshot.packs)
                {
                    if (pack.rank >= bounds[band] && pack.rank < bounds[band + 1] && pack.offers[slot].guildleveId != 0)
                    {
                        candidates.push_back(&pack);
                    }
                }
                const auto hasRetry = [&](const auto* pack)
                {
                    return std::any_of(character->localGuildleves.begin(), character->localGuildleves.end(), [&](const auto& row)
                                       {
                                           return row.questId == pack->offers[slot].guildleveId && row.attempt &&
                                                  row.attempt->variant == slot + 1 && row.attempt->state == CharacterLocalGuildleveAttempt::State::Failed;
                                       });
                };
                // Pin one paid Retry offer row; rotate all remaining candidates, including other Retries.
                std::stable_partition(candidates.begin(), candidates.end(), hasRetry);
                const bool pinRetry = !candidates.empty() && hasRetry(candidates.front());
                for (std::size_t offerRow = 0; offerRow < std::min<std::size_t>(2, candidates.size()); ++offerRow)
                {
                    const auto  index = pinRetry ? (offerRow == 0 ? 0 : 1 + (cycle / dwell) % (candidates.size() - 1))
                                                 : ((cycle / dwell) * 2 + offerRow) % candidates.size();
                    const auto& pack  = *candidates[index];
                    const auto& offer = pack.offers[slot];
                    const auto  held  = std::find_if(character->localGuildleves.begin(), character->localGuildleves.end(), [&](const auto& row)
                                                     {
                                                       return row.questId == offer.guildleveId;
                                                     });
                    const bool  retry = held != character->localGuildleves.end() && held->attempt &&
                                        held->attempt->variant == offer.variant && held->attempt->state == CharacterLocalGuildleveAttempt::State::Failed;
                    // Zero allowance, a full journal or an already-held leve refuses fresh issuance.
                    const bool refused = snapshot.visit.allowance == 0 ||
                                         (held != character->localGuildleves.end() ? !retry : character->localGuildleves.size() >= 8);
                    cards.emplace(slot + offerRow * 4 + 1, MakeHandleTable({ { "packId", static_cast<double>(pack.packId) }, { "position", static_cast<double>(offer.variant) }, { "guildleveId", static_cast<double>(offer.guildleveId) }, { "generation", std::to_string(offer.generation) }, { "attemptGeneration", retry ? std::to_string(held->attempt->generation) : "0" }, { "retry", retry }, { "refused", refused } }));
                }
            }
            bands.emplace(band + 1, LuaHandleValue::Table({}, std::move(cards)));
        }
        return MakeHandleTable({ { "enabled", true }, { "allowance", static_cast<double>(snapshot.visit.allowance) }, { "nextBoundaryUtc", static_cast<double>(snapshot.visit.nextBoundaryUtc) }, { "packs", LuaHandleValue::Table({}, std::move(packs)) }, { "bands", LuaHandleValue::Table({}, std::move(bands)) } });
    }
    if (isPlayer && name == "getFactionCredits")
    {
        const auto faction = arguments.size() == 1 ? AsHandleUnsigned<std::uint8_t>(arguments[0]) : std::nullopt;
        if (!faction || *faction < 1 || *faction > kFactionCount)
        {
            return LuaHandleValue();
        }
        const auto balances = ReadFactionCredits(character->id);
        return balances ? LuaHandleValue(static_cast<double>((*balances)[*faction - 1])) : LuaHandleValue();
    }
    if (isPlayer && name == "getGuildleveAllowance")
    {
        const auto allowance = ReadGuildleveAllowance(character->id, static_cast<std::int64_t>(std::time(nullptr)), ActiveMapSettings().guildleveResetUtcOffsetSeconds);
        return allowance ? LuaHandleValue(static_cast<double>(*allowance)) : LuaHandleValue();
    }
    if (isPlayer && name == "hasClaimedGuildleve")
    {
        const auto guildleveId = arguments.size() == 1 ? AsHandleUnsigned<std::uint16_t>(arguments[0]) : std::nullopt;
        if (!guildleveId || *guildleveId == 0)
        {
            return LuaHandleValue();
        }
        // Attempt counts start at 1, so attempt 0 leaves every claimed completion in the count.
        const auto first = IsFirstClaimedCompletion(character->id, *guildleveId, 0);
        return first ? LuaHandleValue(!*first) : LuaHandleValue();
    }
    if (isPlayer && (name == "getGuildleveHistoryBonus" || name == "acceptGuildleveHistoryBonus"))
    {
        const auto* owner = FindStaticActorEntry(impl_->context.worldActors, session.currentEventOwner);
        if (owner == nullptr)
        {
            owner = FindStaticActorEntry(impl_->context.staticActors, session.currentEventOwner);
        }
        const auto guildleveId = name == "acceptGuildleveHistoryBonus" && arguments.size() == 1 ? AsHandleUnsigned<std::uint16_t>(arguments[0]) : std::nullopt;
        if ((name == "getGuildleveHistoryBonus" ? !arguments.empty() : !guildleveId || *guildleveId == 0) || owner == nullptr ||
            !owner->classPath.ends_with("/PopulaceGuildlevePublisher") || !impl_->context.guildlevePublisherDefinitions)
        {
            return LuaHandleValue();
        }
        const auto                 definitions = impl_->context.guildlevePublisherDefinitions();
        std::vector<std::uint16_t> candidateIds;
        for (const auto& pack : kGuildlevePublisherPacks)
        {
            if (pack.publisherId == owner->actorClassId && pack.menu <= GuildlevePublisherMenu::Fisher)
            {
                candidateIds.insert(candidateIds.end(), pack.guildleveIds.begin(), pack.guildleveIds.begin() + std::min<std::size_t>(pack.count, pack.guildleveIds.size()));
            }
        }
        const auto  offerLevel = static_cast<std::uint16_t>(std::max<std::uint16_t>(character->parameters.mainSkillLevel, 1) + 5);
        const auto& levels     = character->classLevels;
        const auto  highest    = std::max({ levels.pug, levels.gla, levels.mrd, levels.arc, levels.lnc, levels.thm, levels.cnj, levels.crp, levels.bsm, levels.arm, levels.gsm, levels.ltw, levels.wvr, levels.alc, levels.cul, levels.min, levels.btn, levels.fsh });
        if (name == "acceptGuildleveHistoryBonus")
        {
            const auto accepted = AcceptGuildleveHistoryBonus(character->id, *guildleveId, candidateIds, definitions, offerLevel, highest, static_cast<std::int64_t>(std::time(nullptr)), ActiveMapSettings().guildleveResetUtcOffsetSeconds);
            if (accepted.accepted.refusal != GuildlevePublisherRefusal::None)
            {
                return MakeHandleTable({ { "refusal", std::string(accepted.accepted.refusal == GuildlevePublisherRefusal::NoAllowance ? "noAllowance" : "journalFull") } });
            }
            if (!accepted.accepted.saveResult.Succeeded() || !accepted.accepted.applied)
            {
                return LuaHandleValue();
            }
            // Only this saved native operation can emit the journal cache. The cleared slots go
            // first because the bonus leve may reuse one of them.
            std::vector<LuaHandleValue> slots;
            for (const auto slot : accepted.clearedSlots)
            {
                slots.emplace_back(static_cast<double>(slot));
            }
            if (!slots.empty())
            {
                impl_->Record(LuaHandleKey::Entity(key), "publishClearedGuildleves", slots);
            }
            const auto&                          saved   = accepted.accepted.journal;
            const std::array<LuaHandleValue, 10> journal = {
                static_cast<double>(saved.slot), static_cast<double>(saved.guildleveId), static_cast<double>(saved.attemptCount), static_cast<double>(saved.aimTargets[0]), static_cast<double>(saved.aimTargets[1]), static_cast<double>(saved.aimTargets[2]), static_cast<double>(saved.aimTargets[3]), static_cast<double>(saved.rewardGil), static_cast<double>(saved.rewardExp), static_cast<double>(saved.historyBonus)
            };
            impl_->Record(LuaHandleKey::Entity(key), "publishSavedGuildleve", journal);
            return MakeHandleTable({ { "allowance", static_cast<double>(accepted.accepted.allowance) } });
        }
        std::vector<std::uint16_t> historyIds;
        std::vector<std::uint16_t> heldIds;
        for (const auto& row : character->regionalGuildleves)
        {
            (isGuildleveHistory(row) ? historyIds : heldIds).push_back(row.guildleveId);
        }
        const auto  selected = SelectGuildleveHistoryBonus(historyIds, heldIds, candidateIds, definitions, offerLevel, highest);
        const auto  found    = selected ? std::find_if(definitions.begin(), definitions.end(), [&](const auto& row)
                                                       {
                                                       return row.guildleveId == selected->guildleveId;
                                                       })
                                        : definitions.end();
        const auto* reward   = selected ? FindGuildlevePublisherReward(selected->guildleveId) : nullptr;
        if (found == definitions.end() || reward == nullptr || !found->freshQuote)
        {
            return LuaHandleValue();
        }
        const auto [item, quantity] = guildleveSecondReward(*reward);
        const auto claimed          = IsFirstClaimedCompletion(character->id, selected->guildleveId, 0);
        return MakeHandleTable({ { "guildleveId", static_cast<double>(selected->guildleveId) }, { "bonus", static_cast<double>(selected->bonusPercent) }, { "rewardItem1", static_cast<double>(kGilItemId) }, { "rewardQuantity1", static_cast<double>(found->freshQuote->gil) }, { "rewardItem2", static_cast<double>(item) }, { "rewardQuantity2", static_cast<double>(quantity) }, { "faction", static_cast<double>(reward->faction != 0 ? reward->faction : found->faction) }, { "previouslyCompleted", claimed.has_value() && !*claimed } });
    }
    if (isPlayer && (name == "returnRegionalGuildleve" || name == "breakRegionalGuildleve"))
    {
        const bool journalBreak = name == "breakRegionalGuildleve";
        const auto guildleveId  = arguments.size() == 1 ? AsHandleUnsigned<std::uint16_t>(arguments[0]) : std::nullopt;
        if (!guildleveId || *guildleveId == 0)
        {
            return LuaHandleValue();
        }
        if (journalBreak)
        {
            if (session.currentEventOwner != (kCharacterGuildleveQuestPrefix | 24241U))
            {
                return LuaHandleValue();
            }
        }
        else
        {
            const auto* owner = FindStaticActorEntry(impl_->context.worldActors, session.currentEventOwner);
            if (owner == nullptr)
            {
                owner = FindStaticActorEntry(impl_->context.staticActors, session.currentEventOwner);
            }
            if (owner == nullptr || !owner->classPath.ends_with("/PopulaceGuildlevePublisher"))
            {
                return LuaHandleValue();
            }
        }
        // A director still tearing down this leve's area needs its journal row.
        if (std::any_of(session.directors.begin(), session.directors.end(), [&](const MapDirectorState& director)
                        {
                            return director.guildleve.has_value() && director.guildleve->guildleveId == *guildleveId;
                        }))
        {
            return LuaHandleValue();
        }
        const auto returned = ReturnRegionalGuildleve(character->id, *guildleveId, journalBreak);
        if (!returned.saveResult.Succeeded())
        {
            return LuaHandleValue();
        }
        // Only this saved native operation can emit the journal cache.
        std::vector<LuaHandleValue> slots;
        for (const auto slot : returned.clearedSlots)
        {
            slots.emplace_back(static_cast<double>(slot));
        }
        if (!slots.empty())
        {
            impl_->Record(LuaHandleKey::Entity(key), "publishClearedGuildleves", slots);
        }
        return LuaHandleValue(!slots.empty());
    }
    if (isPlayer && name == "retryRegionalGuildleve")
    {
        const auto guildleveId = arguments.size() == 1 ? AsHandleUnsigned<std::uint16_t>(arguments[0]) : std::nullopt;
        if (!guildleveId || *guildleveId == 0 || session.currentEventOwner != (kCharacterGuildleveQuestPrefix | 24241U) ||
            !impl_->context.guildlevePublisherDefinitions || session.guildleveTerminalSaving || session.guildleveRewardSaving)
        {
            return LuaHandleValue();
        }
        // A director still tearing down this leve's area needs its journal row.
        if (std::any_of(session.directors.begin(), session.directors.end(), [&](const MapDirectorState& director)
                        {
                            return director.guildleve.has_value() && director.guildleve->guildleveId == *guildleveId;
                        }))
        {
            return LuaHandleValue();
        }
        const auto held = std::find_if(character->regionalGuildleves.begin(), character->regionalGuildleves.end(), [&](const auto& row)
                                       {
                                           return row.guildleveId == *guildleveId && row.state == CharacterRegionalGuildleve::AttemptState::Failed;
                                       });
        if (held == character->regionalGuildleves.end())
        {
            return LuaHandleValue();
        }
        auto definitions = impl_->context.guildlevePublisherDefinitions();
        std::erase_if(definitions, [&](const auto& definition)
                      {
                          return definition.level > static_cast<std::uint32_t>(std::max<std::uint16_t>(character->parameters.mainSkillLevel, 1)) + 5;
                      });
        const auto accepted = RetryRegionalGuildleve(character->id, *guildleveId, held->attemptCount, definitions, static_cast<std::int64_t>(std::time(nullptr)), ActiveMapSettings().guildleveResetUtcOffsetSeconds);
        if (accepted.refusal == GuildlevePublisherRefusal::NoAllowance)
        {
            return MakeHandleTable({ { "refusal", std::string("noAllowance") } });
        }
        if (!accepted.saveResult.Succeeded() || !accepted.applied)
        {
            return LuaHandleValue();
        }
        // A Retry restarts the attempt with no history bonus.
        const std::array<LuaHandleValue, 10> journal = {
            static_cast<double>(accepted.journal.slot), static_cast<double>(accepted.journal.guildleveId), static_cast<double>(accepted.journal.attemptCount), static_cast<double>(accepted.journal.aimTargets[0]), static_cast<double>(accepted.journal.aimTargets[1]), static_cast<double>(accepted.journal.aimTargets[2]), static_cast<double>(accepted.journal.aimTargets[3]), static_cast<double>(accepted.journal.rewardGil), static_cast<double>(accepted.journal.rewardExp), 0.0
        };
        impl_->Record(LuaHandleKey::Entity(key), "publishSavedGuildleve", journal);
        return MakeHandleTable({ { "allowance", static_cast<double>(accepted.allowance) }, { "charged", accepted.charged } });
    }
    if (isPlayer && name == "getLocalGuildleveJournalDetail")
    {
        const auto id = arguments.size() == 1 ? AsHandleUnsigned<std::uint32_t>(arguments[0]) : std::nullopt;
        if (!id || *id == 0)
        {
            return LuaHandleValue();
        }
        const auto row = std::find_if(character->localGuildleves.begin(), character->localGuildleves.end(), [&](const auto& entry)
                                      {
                                          return entry.questId == *id && entry.slot < 8 && entry.attempt && entry.attempt->variant >= 1 && entry.attempt->variant <= 4;
                                      });
        if (row == character->localGuildleves.end())
        {
            return LuaHandleValue();
        }
        // Only a Failed entry offers Retry, and only while an allowance remains.
        const auto retryAllowance = row->attempt->state == CharacterLocalGuildleveAttempt::State::Failed
                                        ? ReadGuildleveAllowance(character->id, static_cast<std::int64_t>(std::time(nullptr)), ActiveMapSettings().guildleveResetUtcOffsetSeconds).value_or(0)
                                        : std::uint16_t{ 0 };
        return MakeHandleTable({ { "variant", static_cast<double>(row->attempt->variant) }, { "retryAllowance", static_cast<double>(retryAllowance) } });
    }
    if (isPlayer && name == "retryLocalGuildleve")
    {
        const auto id = arguments.size() == 1 ? AsHandleUnsigned<std::uint32_t>(arguments[0]) : std::nullopt;
        if (!id || *id == 0 || session.currentEventOwner != (kCharacterGuildleveQuestPrefix | 24241U) ||
            !impl_->context.localGuildlevePublisherDefinitions || session.localGuildleveSaving || session.synthesisReloadPending ||
            session.synthesisTransaction || character->currentPrivateArea)
        {
            return LuaHandleValue();
        }
        const auto definitions = impl_->context.localGuildlevePublisherDefinitions();
        const auto definition  = std::find_if(definitions.begin(), definitions.end(), [&](const auto& entry)
                                              {
                                                 return entry.guildleveId == *id;
                                              });
        const auto held        = std::find_if(character->localGuildleves.begin(), character->localGuildleves.end(), [&](const auto& entry)
                                              {
                                           return entry.questId == *id;
                                              });
        if (definition == definitions.end() || held == character->localGuildleves.end() || !held->attempt ||
            held->attempt->state != CharacterLocalGuildleveAttempt::State::Failed || held->attempt->variant < 1 || held->attempt->variant > 4 ||
            definition->recommendedClass == 0 || definition->recommendedClass > std::numeric_limits<std::uint8_t>::max())
        {
            return LuaHandleValue();
        }
        const auto classLevel = character->classLevels.GetLevelForClassId(ClassIdFromValue(static_cast<std::uint8_t>(definition->recommendedClass))).value_or(0);
        // A held class and the publisher's level gate apply to a journal Retry too.
        if (classLevel == 0 || definition->variants[held->attempt->variant - 1].recommendedLevel > static_cast<std::uint32_t>(classLevel) + 5)
        {
            return LuaHandleValue();
        }

        struct SavingScope
        {
            const MapSession& owner;

            ~SavingScope()
            {
                owner.localGuildleveSaving = false;
            }
        };

        auto& savingSession                = impl_->context.session;
        savingSession.localGuildleveSaving = true;
        SavingScope scope{ savingSession };
        const auto  accepted = RetryLocalGuildleveAttempt(character->id, *id, held->attempt->variant, held->attempt->generation, definitions, static_cast<std::int64_t>(std::time(nullptr)), ActiveMapSettings().guildleveResetUtcOffsetSeconds);
        if (accepted.noAllowance)
        {
            return MakeHandleTable({ { "refusal", std::string("noAllowance") } });
        }
        if (!accepted.saveResult.Succeeded() || !accepted.applied || !accepted.journal.attempt)
        {
            return LuaHandleValue();
        }
        const auto&                         attempt = *accepted.journal.attempt;
        const std::array<LuaHandleValue, 5> values  = { static_cast<double>(accepted.journal.slot), static_cast<double>(accepted.journal.questId), static_cast<double>(attempt.variant), std::to_string(attempt.generation), static_cast<double>(attempt.attemptsRemaining) };
        impl_->Record(LuaHandleKey::Entity(key), "publishSavedLocalGuildleve", values);
        return MakeHandleTable({ { "allowance", static_cast<double>(accepted.allowance) }, { "charged", accepted.charged } });
    }
    if (isPlayer && (name == "visitGuildlevePublisher" || name == "acceptGuildlevePublisherOffer"))
    {
        const auto* owner = FindStaticActorEntry(impl_->context.worldActors, session.currentEventOwner);
        if (owner == nullptr)
        {
            owner = FindStaticActorEntry(impl_->context.staticActors, session.currentEventOwner);
        }
        if (owner == nullptr || !owner->classPath.ends_with("/PopulaceGuildlevePublisher") ||
            !impl_->context.guildlevePublisherDefinitions)
        {
            return LuaHandleValue();
        }
        auto definitions = impl_->context.guildlevePublisherDefinitions();
        // A visit filters offers by level itself and reads credit balances for any class level.
        if (name == "acceptGuildlevePublisherOffer")
        {
            std::erase_if(definitions, [&](const auto& definition)
                          {
                              return definition.level > static_cast<std::uint32_t>(std::max<std::uint16_t>(character->parameters.mainSkillLevel, 1)) + 5;
                          });
            if (arguments.size() != 6)
            {
                return LuaHandleValue();
            }
            const auto    pack       = AsHandleUnsigned<std::uint16_t>(arguments[0]);
            const auto    position   = AsHandleUnsigned<std::uint8_t>(arguments[1]);
            const auto    id         = AsHandleUnsigned<std::uint16_t>(arguments[2]);
            const auto    text       = AsHandleString(arguments[3]);
            const auto    confirmed  = AsHandleBoolean(arguments[4]);
            const auto    retry      = AsHandleBoolean(arguments[5]);
            std::uint64_t generation = 0;
            if (!pack || !position || !id || !text || text->empty() || confirmed != true || !retry)
            {
                return LuaHandleValue();
            }
            const auto parsed = std::from_chars(text->data(), text->data() + text->size(), generation);
            if (parsed.ec != std::errc{} || parsed.ptr != text->data() + text->size() || generation == 0 ||
                *text != std::to_string(generation))
            {
                return LuaHandleValue();
            }
            const auto accepted = AcceptGuildlevePublisherOffer(character->id, owner->actorClassId, *pack, *position, *id, generation, *retry, definitions);
            if (accepted.refusal != GuildlevePublisherRefusal::None)
            {
                const char* refusal = "journalFull";
                if (accepted.refusal == GuildlevePublisherRefusal::NoAllowance)
                {
                    refusal = "noAllowance";
                }
                else if (accepted.refusal == GuildlevePublisherRefusal::NoCredits)
                {
                    refusal = "noCredits";
                }
                return MakeHandleTable({ { "refusal", std::string(refusal) } });
            }
            if (!accepted.saveResult.Succeeded() || !accepted.applied)
            {
                return LuaHandleValue();
            }
            // A reconfirmed accepted leve keeps the history bonus its saved row carries.
            std::uint8_t bonus = 0;
            if (!accepted.charged)
            {
                const auto held = std::find_if(character->regionalGuildleves.begin(), character->regionalGuildleves.end(), [&](const auto& row)
                                               {
                                                   return row.slot == accepted.journal.slot && row.guildleveId == accepted.journal.guildleveId && row.attemptCount == accepted.journal.attemptCount;
                                               });
                bonus           = held != character->regionalGuildleves.end() ? held->historyBonus : 0;
            }
            // Only this saved native operation can emit the journal cache.
            const std::array<LuaHandleValue, 10> journal = {
                static_cast<double>(accepted.journal.slot), static_cast<double>(accepted.journal.guildleveId), static_cast<double>(accepted.journal.attemptCount), static_cast<double>(accepted.journal.aimTargets[0]), static_cast<double>(accepted.journal.aimTargets[1]), static_cast<double>(accepted.journal.aimTargets[2]), static_cast<double>(accepted.journal.aimTargets[3]), static_cast<double>(accepted.journal.rewardGil), static_cast<double>(accepted.journal.rewardExp), static_cast<double>(bonus)
            };
            impl_->Record(LuaHandleKey::Entity(key), "publishSavedGuildleve", journal);
            return MakeHandleTable({ { "allowance", static_cast<double>(accepted.allowance) }, { "charged", accepted.charged }, { "creditsSpent", static_cast<double>(accepted.creditsSpent) } });
        }
        if (!arguments.empty())
        {
            return LuaHandleValue();
        }
        const auto snapshot = OpenGuildlevePublisher(character->id, owner->actorClassId, character->parameters.mainSkillLevel, definitions, static_cast<std::int64_t>(std::time(nullptr)), ActiveMapSettings().guildleveResetUtcOffsetSeconds);
        if (!snapshot.visit.saveResult.Succeeded())
        {
            return LuaHandleValue();
        }
        // Index 0 is the battlecraft range the client pack choice shows.
        // Indexes 1 to 3 are the field classes
        // and 5 to 7 the factions 1 to 3.
        std::map<std::int64_t, LuaHandleValue> packs;
        std::array<std::uint16_t, 8>           firstPacks{};
        std::array<std::uint16_t, 8>           lastPacks{};
        std::uint16_t                          tutorialPack = 0;
        for (const auto& pack : snapshot.packs)
        {
            const auto* packRow = FindGuildlevePublisherPack(owner->actorClassId, pack.packId);
            if (packRow == nullptr)
            {
                return LuaHandleValue();
            }
            const auto menu  = static_cast<std::size_t>(packRow->menu);
            const bool range = packRow->menu != GuildlevePublisherMenu::Tutorial;
            if (range && firstPacks[menu] == 0)
            {
                firstPacks[menu] = pack.packId;
            }
            std::map<std::int64_t, LuaHandleValue> offers;
            for (std::size_t slot = 0; slot < pack.offers.size(); ++slot)
            {
                const auto& offer  = pack.offers[slot];
                const auto* reward = FindGuildlevePublisherReward(offer.guildleveId);
                if (offer.guildleveId == 0 || reward == nullptr)
                {
                    offers.emplace(slot + 1, LuaHandleValue());
                    continue;
                }
                const auto definition = std::find_if(definitions.begin(), definitions.end(), [&](const auto& row)
                                                     {
                                                         return row.guildleveId == offer.guildleveId;
                                                     });
                if (definition == definitions.end())
                {
                    return LuaHandleValue();
                }
                const auto [item, quantity] = guildleveSecondReward(*reward);
                offers.emplace(slot + 1, MakeHandleTable({ { "guildleveId", static_cast<double>(offer.guildleveId) }, { "generation", std::to_string(offer.generation) }, { "attemptState", static_cast<double>(offer.attemptState) }, { "previouslyCompleted", offer.previouslyCompleted }, { "faction", static_cast<double>(reward->faction != 0 ? reward->faction : definition->faction) }, { "rewardItem1", static_cast<double>(kGilItemId) }, { "rewardQuantity1", static_cast<double>(offer.gil) }, { "rewardItem2", static_cast<double>(item != 0 && item != kGilItemId && quantity > 0 ? item : 0) }, { "rewardQuantity2", static_cast<double>(item != 0 && item != kGilItemId && quantity > 0 ? quantity : 0) }, { "creditCost", static_cast<double>(offer.creditCost) }, { "level", static_cast<double>(definition->level) } }));
                if (range)
                {
                    lastPacks[menu] = pack.packId;
                }
                else
                {
                    tutorialPack = pack.packId;
                }
            }
            packs.emplace(pack.packId, LuaHandleValue::Table({}, std::move(offers)));
        }
        std::map<std::int64_t, LuaHandleValue> fieldRanges;
        for (std::size_t menu = 1; menu <= 3; ++menu)
        {
            fieldRanges.emplace(menu, LuaHandleValue::Table({ { "firstPack", static_cast<double>(firstPacks[menu]) }, { "lastPack", static_cast<double>(lastPacks[menu]) } }));
        }
        std::map<std::int64_t, LuaHandleValue> factionRanges;
        std::map<std::int64_t, LuaHandleValue> credits;
        for (std::size_t faction = 1; faction <= kFactionCount; ++faction)
        {
            const auto menu = static_cast<std::size_t>(GuildlevePublisherMenu::FactionBrokenBlade) + faction - 1;
            factionRanges.emplace(faction, LuaHandleValue::Table({ { "firstPack", static_cast<double>(firstPacks[menu]) }, { "lastPack", static_cast<double>(lastPacks[menu]) } }));
            credits.emplace(faction, LuaHandleValue(static_cast<double>(snapshot.credits[faction - 1])));
        }
        return LuaHandleValue::Table({ { "allowance", static_cast<double>(snapshot.visit.allowance) },
                                       { "nextBoundaryUtc", static_cast<double>(snapshot.visit.nextBoundaryUtc) },
                                       { "firstPack", static_cast<double>(firstPacks[0]) },
                                       { "lastPack", static_cast<double>(lastPacks[0]) },
                                       { "fieldcraft", LuaHandleValue::Table({}, std::move(fieldRanges)) },
                                       { "faction", LuaHandleValue::Table({}, std::move(factionRanges)) },
                                       { "credits", LuaHandleValue::Table({}, std::move(credits)) },
                                       { "tutorialPack", static_cast<double>(tutorialPack) },
                                       { "packs", LuaHandleValue::Table({}, std::move(packs)) } });
    }
    if (isPlayer && name == "getRegionalGuildleveJournalDetail")
    {
        const auto slot = arguments.size() == 1 ? AsHandleUnsigned<std::uint8_t>(arguments[0]) : std::nullopt;
        if (!slot || *slot >= 8)
        {
            return LuaHandleValue();
        }
        const auto row = std::find_if(character->regionalGuildleves.begin(), character->regionalGuildleves.end(), [&](const auto& entry)
                                      {
                                          return entry.slot == *slot && entry.guildleveId != 0;
                                      });
        if (row == character->regionalGuildleves.end())
        {
            return LuaHandleValue();
        }
        const auto* reward          = FindGuildlevePublisherReward(row->guildleveId);
        const auto [item, quantity] = reward != nullptr ? guildleveSecondReward(*reward) : std::pair{ 0U, 0U };
        // Only a Failed entry offers Retry, and only while an allowance remains.
        const auto retryAllowance = row->state == CharacterRegionalGuildleve::AttemptState::Failed
                                        ? ReadGuildleveAllowance(character->id, static_cast<std::int64_t>(std::time(nullptr)), ActiveMapSettings().guildleveResetUtcOffsetSeconds).value_or(0)
                                        : std::uint16_t{ 0 };
        // The journal row holds the quote the claim pays.
        return MakeHandleTable({ { "retryAllowance", static_cast<double>(retryAllowance) },
                                 { "rewardItem1", static_cast<double>(kGilItemId) },
                                 { "rewardQuantity1", static_cast<double>(row->rewardGil) },
                                 { "rewardItem2", static_cast<double>(item) },
                                 { "rewardQuantity2", static_cast<double>(quantity) } });
    }
    if (isPlayer && name == "getGuildleveHistoryIds")
    {
        if (!arguments.empty())
        {
            return LuaHandleValue();
        }
        std::map<std::uint16_t, std::uint16_t> bySlot;
        for (const auto& row : character->regionalGuildleves)
        {
            if (row.slot < 8 && row.guildleveId != 0 && isGuildleveHistory(row))
            {
                bySlot.emplace(row.slot, row.guildleveId);
            }
        }
        std::map<std::int64_t, LuaHandleValue> ids;
        for (const auto& entry : bySlot)
        {
            ids.emplace(static_cast<std::int64_t>(ids.size() + 1), static_cast<double>(entry.second));
        }
        return LuaHandleValue::Table({}, std::move(ids));
    }
    if (name == "getGuildleveDirector")
    {
        const auto director = std::find_if(
            session.directors.begin(),
            session.directors.end(),
            [](const MapDirectorState& candidate)
            {
                return candidate.isOwned && candidate.guildleve.has_value();
            });
        return director == session.directors.end()
                   ? std::optional<LuaHandleValue>(LuaHandleValue())
                   : std::optional<LuaHandleValue>(LuaHandleValue::Reference(
                         LuaHandleKey::Entity({ director->actorId })));
    }

    return {};
}

ResultsArmResult CallResultsScope::CallLocalGuildlevePublisherArm() const
{
    if (name == "visitLocalGuildlevePublisher" || name == "acceptLocalGuildlevePublisherOffer")
    {
        try
        {
            const auto result = CallEntityMethod(key, name, arguments);
            return result ? std::optional<std::vector<LuaHandleValue>>{ std::vector<LuaHandleValue>{ *result } } : std::nullopt;
        }
        catch (const std::exception& error)
        {
            // LuaJIT discards what() when a C++ exception crosses its native callback boundary.
            return std::vector<LuaHandleValue>{ LuaHandleValue(), std::string(name) + ": " + error.what() };
        }
    }

    return {};
}

} // namespace bahamut::map
