#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

struct MapLuaGuildleveEntry;
struct MapLuaItemEntry;
class AetheryteSpawnRegistry;

namespace data
{

struct ActorClass;

}
} // namespace bahamut::map

namespace bahamut::map::data::guildleves
{

enum class ObjectiveMode
{
    KillAll,
    KillForItems,
    KillAndCollect,
    Collect,
    Interact,
    Tutorial,
    GatherItems,
    GatherPoints
};

struct Marker
{
    std::uint8_t  index                           = 0;
    std::uint32_t zoneId                          = 0;
    double        x                               = 0;
    double        y                               = 0;
    double        z                               = 0;
    double        radius                          = 0;
    std::uint32_t anchorBattleNpcId               = 0;
    bool          operator==(const Marker&) const = default;
};

struct GatheringSource
{
    std::uint32_t               catalogPointId = 0;
    std::uint32_t               actorClassId   = 0;
    std::uint8_t                aimSlot        = 0;
    double                      x              = 0;
    double                      y              = 0;
    double                      z              = 0;
    double                      radius         = 0;
    std::array<std::uint8_t, 5> gradeByDifficulty{};
    bool                        operator==(const GatheringSource&) const = default;
};

struct InteractionSource
{
    std::uint16_t stageIndex   = 0;
    std::uint32_t actorClassId = 0;
    std::string   uniqueId;
    std::uint8_t  markerIndex                                = 0;
    std::uint8_t  aimSlot                                    = 255;
    std::uint32_t itemId                                     = 0;
    std::uint32_t quantity                                   = 0;
    bool          operator==(const InteractionSource&) const = default;
};

struct MixedItemDrop
{
    std::uint16_t stageIndex                             = 0;
    std::uint32_t battleNpcId                            = 0;
    std::uint8_t  aimSlot                                = 0;
    std::uint32_t itemId                                 = 0;
    std::uint32_t quantity                               = 0;
    bool          operator==(const MixedItemDrop&) const = default;
};

struct RoutePoint
{
    double x                                   = 0;
    double y                                   = 0;
    double z                                   = 0;
    bool   operator==(const RoutePoint&) const = default;
};

// One aim mob that runs a route once its defeat count and then its HP condition hold, then releases a stage.
struct RunnerRule
{
    std::uint32_t               battleNpcId = 0;
    std::uint16_t               fleeAt      = 0;
    std::optional<std::uint8_t> hpAtMost;
    // An absent multiplier walks at the ordinary mob speed.
    double                  speedMultiplier = 1.0;
    std::vector<RoutePoint> path;
    std::uint16_t           stage                               = 0;
    std::uint8_t            marker                              = 0;
    bool                    operator==(const RunnerRule&) const = default;
};

struct RevealPair
{
    std::vector<std::uint32_t> decoys;
    std::vector<std::uint32_t> revealed;
    bool                       operator==(const RevealPair&) const = default;
};

struct RevealRules
{
    std::uint8_t            realPairs = 0;
    std::vector<RevealPair> pairs;
    bool                    operator==(const RevealRules&) const = default;
};

struct HuntDrop
{
    std::uint8_t  aimSlot                           = 0;
    std::uint8_t  chancePercent                     = 100;
    std::uint16_t minimum                           = 1;
    std::uint16_t maximum                           = 1;
    bool          operator==(const HuntDrop&) const = default;
};

enum class AddTrigger
{
    Health,
    Kills,
    Aims,
    Aim,
    Point
};

// Hostiles spawned when a trigger holds and none of the rule's actors is live. Later fires of a
// repeating rule spawn the ambient repeat IDs.
struct AddRule
{
    std::vector<std::uint32_t> ids;
    std::vector<std::uint32_t> repeatIds;
    AddTrigger                 trigger  = AddTrigger::Health;
    std::uint32_t              watch    = 0;
    std::uint8_t               hpAtMost = 0;
    std::uint8_t               aimSlot  = 0;
    std::uint16_t              atLeast  = 0;
    std::uint16_t              cooldown = 0;
    // The point whose pass and cleared spawns call an `on: point` rule.
    std::uint8_t point           = 0;
    bool         onDeath         = false;
    bool         holdsCompletion = false;
    // The aim that gains one once this rule's spawns fall. Its target is the count of such rules.
    std::optional<std::uint8_t> creditAim{};
    bool                        operator==(const AddRule&) const = default;
};

// A friendly fighter spawned with the roster.
struct AllyRule
{
    std::uint32_t battleNpcId                       = 0;
    bool          failOnDeath                       = false;
    bool          operator==(const AllyRule&) const = default;
};

// A place the player examines or reaches. A pass rolls its chance, credits its aim or spawns its
// IDs. A miss spawns its traps and the point returns once they fall.
struct PointRule
{
    double                      x         = 0;
    double                      y         = 0;
    double                      z         = 0;
    bool                        proximity = false;
    double                      radius    = 0;
    std::uint8_t                chance    = 100;
    std::optional<std::uint8_t> credit{};
    std::vector<std::uint32_t>  ids;
    std::vector<std::uint32_t>  trapIds;
    std::optional<std::uint8_t> after{};
    bool                        needsSupply                        = false;
    bool                        protect                            = false;
    bool                        operator==(const PointRule&) const = default;
};

// Ambient hostiles whose defeats grant charges the points or the content command spend.
struct SupplyRules
{
    std::vector<std::uint32_t>   ids;
    std::uint8_t                 maximum = 1;
    std::optional<std::uint32_t> command{};
    bool                         operator==(const SupplyRules&) const = default;
};

struct SurviveWave
{
    std::uint16_t                           at = 0;
    std::vector<std::vector<std::uint32_t>> choices;
    bool                                    operator==(const SurviveWave&) const = default;
};

// A defense held inside a radius: the clock runs only while the owner stands inside it.
struct SurviveRules
{
    std::uint16_t              seconds = 0;
    double                     radius  = 0;
    double                     x       = 0;
    double                     y       = 0;
    double                     z       = 0;
    std::vector<SurviveWave>   waves;
    std::vector<std::uint32_t> finalIds;
    bool                       operator==(const SurviveRules&) const = default;
};

// Faction leve identity and credit economy.
// Credits live in the character ledger, not on the leve row.
struct FactionRules
{
    std::uint8_t                 id           = 0;
    std::uint16_t                creditReward = 10;
    std::optional<std::uint16_t> creditCost{};
    bool                         operator==(const FactionRules&) const = default;
};

struct BonusChestTier
{
    std::uint32_t weight            = 0;
    std::uint32_t gilNumerator      = 0;
    std::uint32_t gilDenominator    = 1;
    std::uint32_t itemChancePercent = 0;
};

struct BonusChestPool
{
    std::uint16_t              minimumLevel = 1;
    std::vector<std::uint32_t> items;
    std::vector<std::uint32_t> factionItems;
    std::uint32_t              factionCommonCount = 0;
};

struct BonusChestItem
{
    std::uint32_t item     = 0;
    std::uint32_t quantity = 1;
};

// Per-leve gil range and optional item candidates. They replace the tier gil for any chest tier.
struct BonusChestGilOverride
{
    std::uint32_t               guildleveId = 0;
    std::uint32_t               gilMin      = 0;
    std::uint32_t               gilMax      = 0;
    std::vector<BonusChestItem> items;
};

struct BonusChestPoolEntry
{
    std::uint32_t item        = 0;
    std::uint16_t minQuantity = 1;
    std::uint16_t maxQuantity = 1;
    std::uint16_t weight      = 1;
};

// Weighted item table of one faction leve's chest. Item 0 stands for the level-band pool.
struct BonusChestFactionPool
{
    std::uint32_t                    guildleveId = 0;
    std::vector<BonusChestPoolEntry> entries;
};

// Captured chest position of one leve. It replaces the placement beside the finishing player.
struct BonusChestPosition
{
    std::uint32_t guildleveId = 0;
    double        x           = 0;
    double        y           = 0;
    double        z           = 0;
    double        rotation    = 0;
};

struct BonusChestRules
{
    std::uint32_t                             actorClassId         = 0;
    std::uint32_t                             lifetimeSeconds      = 0;
    std::uint32_t                             openedLifetimeMillis = 0;
    double                                    anchorOffset         = 0;
    std::uint32_t                             spawnChancePercent   = 0;
    std::uint32_t                             factionCommonWeight  = 0;
    std::vector<std::uint32_t>                classTypes;
    std::vector<std::array<std::uint32_t, 2>> factionIdRanges;
    std::vector<BonusChestTier>               tiers;
    BonusChestTier                            factionTier;
    std::vector<BonusChestPool>               pools;
    std::vector<BonusChestGilOverride>        gilOverrides;
    std::vector<BonusChestFactionPool>        factionPools;
    // Chance added per party member beyond the first, up to the cap.
    std::uint32_t                   partyBonusPercent    = 0;
    std::uint32_t                   partyBonusMaxPercent = 0;
    std::vector<BonusChestPosition> positions;
};

[[nodiscard]] BonusChestRules           DecodeBonusChestRules(std::string_view text);
[[nodiscard]] const BonusChestRules&    LoadBonusChestRules();
[[nodiscard]] const BonusChestPosition* FindBonusChestPosition(const BonusChestRules& rules, std::uint32_t guildleveId);
// Spawn chance of an ordinary chest for a run with `partySize` players, owner included.
[[nodiscard]] std::uint32_t BonusChestSpawnChance(const BonusChestRules& rules, std::size_t partySize);

// The gil and optional item a chest holds.
struct BonusChestRoll
{
    std::uint32_t gil      = 0;
    bool          hasItem  = false;
    std::uint32_t item     = 0;
    std::uint32_t quantity = 1;
};

// Draws a chest's contents. `draw(n)` returns a uniform integer in [0, n) and is called in a fixed order: the
// gil range (override with min < max), the item-chance gate, then the item selection.
[[nodiscard]] BonusChestRoll RollBonusChestRewards(
    const BonusChestRules&                             rules,
    std::uint32_t                                      guildleveId,
    std::uint32_t                                      level,
    bool                                               faction,
    const BonusChestTier&                              tier,
    const std::function<std::uint64_t(std::uint64_t)>& draw);

// Null when the leve has no entry.
[[nodiscard]] const BonusChestGilOverride* FindBonusChestGilOverride(const BonusChestRules& rules, std::uint32_t guildleveId);
[[nodiscard]] const BonusChestFactionPool* FindBonusChestFactionPool(const BonusChestRules& rules, std::uint32_t guildleveId);

using AimGroups = std::array<std::vector<std::uint32_t>, 4>;

// Definition data retains authored order and optional presence.
struct Placement
{
    std::uint32_t                                 guildleveId = 0;
    std::string                                   contentAreaName;
    ObjectiveMode                                 objectiveMode = ObjectiveMode::KillAll;
    std::optional<std::uint16_t>                  encounterLevel;
    std::optional<std::uint32_t>                  campOverride;
    std::optional<std::vector<std::uint32_t>>     targetActorClasses;
    std::optional<AimGroups>                      targetActorClassesByAim;
    std::optional<std::vector<std::uint32_t>>     killObjectiveCodes;
    std::optional<AimGroups>                      targetBattleNpcIdsByAim;
    std::optional<std::vector<GatheringSource>>   gatheringSources;
    std::optional<std::vector<InteractionSource>> interactionSources;
    std::optional<std::vector<MixedItemDrop>>     mixedItemDrops;
    std::array<Marker, 3>                         markers{};
    // Optional director blocks come last so positional initializers of the earlier members stay valid.
    bool                                                   aimIncludesEarlier = false;
    std::optional<std::vector<std::vector<std::uint32_t>>> stages{};
    std::optional<RunnerRule>                              runner{};
    std::optional<RevealRules>                             reveal{};
    std::optional<std::vector<HuntDrop>>                   drops{};
    std::optional<FactionRules>                            faction{};
    std::optional<std::vector<std::uint8_t>>               stageMarkers{};
    std::optional<std::vector<RunnerRule>>                 runners{};
    std::optional<std::vector<AddRule>>                    adds{};
    std::optional<std::vector<AllyRule>>                   allies{};
    std::optional<std::vector<PointRule>>                  points{};
    std::optional<SupplyRules>                             supply{};
    std::optional<SurviveRules>                            survive{};
    // An item aim the clear credits once every other aim is complete.
    std::optional<std::uint8_t> clearCreditAim{};
    // True keeps the leve out of every offer and refuses its start; claims of earlier attempts still resolve.
    bool heldBack                           = false;
    bool operator==(const Placement&) const = default;
};

struct Record
{
    std::string file;
    Placement   placement;
};

struct Snapshot
{
    std::vector<Placement> placements;
};

struct ValidationContext
{
    std::span<const MapLuaGuildleveEntry>      catalog;
    std::span<const MapLuaItemEntry>           items;
    const std::map<std::uint32_t, ActorClass>& actorClasses;
    const AetheryteSpawnRegistry&              aetherytes;
};

// Credits a fresh accept takes: the explicit value, else the catalog value from level 50 up and 0 below.
[[nodiscard]] std::uint16_t FactionCreditCost(const FactionRules& faction, const MapLuaGuildleveEntry& catalog);

// Credits a first completion of a regional leve of a faction's authority pays that faction.
inline constexpr std::uint16_t kRegionalFactionCredit = 10;

// The faction and credits a first claimed completion pays: a faction leve's own reward, the regional
// calibration value for a regional leve matched to a faction by objective or authority, and zero otherwise.
[[nodiscard]] FactionRules FactionCreditAward(const MapLuaGuildleveEntry& catalog);

// One leve's reward amounts. An absent completion or faction bonus amount is computed by
// the completion formula.
struct RewardRow
{
    std::uint32_t                guildleveId  = 0;
    std::uint32_t                levequestGil = 0;
    std::optional<std::uint32_t> completionGil;
    std::uint32_t                difficultyBonusGil = 0;
    std::optional<std::uint32_t> factionBonusGil;
};

struct RewardTable
{
    std::vector<RewardRow> rows;
};

[[nodiscard]] RewardTable        DecodeRewardTable(std::string_view text);
[[nodiscard]] const RewardTable& LoadRewardTable();
[[nodiscard]] const RewardRow*   FindRewardRow(const RewardTable& table, std::uint32_t guildleveId);
// Checks every row against the loaded catalog and throws on a mismatch.
void ValidateRewardTable(const RewardTable& table, const ValidationContext& context);
// Sets the counts that add rules credit. Runs once, after the placement is validated and attached.
void ApplyAimCredits(MapLuaGuildleveEntry& catalog);

// Who a completion pays: the owner or a linked member earns every part, a helper the
// completion gil and EXP only.
enum class RewardShare
{
    Full,
    Helper
};

// Reward bonus per linked member.
inline constexpr double kLeveLinkRewardBonus = 0.05;

struct RewardBreakdown
{
    std::uint32_t levequestGil       = 0;
    std::uint32_t completionGil      = 0;
    std::uint32_t difficultyBonusGil = 0;
    std::uint32_t factionBonusGil    = 0;
    std::uint32_t exp                = 0;
    // Saturates at the 32-bit limit.
    [[nodiscard]] std::uint32_t TotalGil() const;
};

// The gil the offer card and the accept quote show: the row's levequest gil, else the level-band formula.
[[nodiscard]] std::uint32_t OfferGil(const MapLuaGuildleveEntry& catalog, const RewardRow* row);
// What a completed run pays. `stars` is 1 to 5, `elapsedSeconds` 0 when unknown, and `linked`
// counts the members linked to the run.
[[nodiscard]] RewardBreakdown CompletionReward(
    const MapLuaGuildleveEntry& catalog,
    const RewardRow*            row,
    std::uint8_t                stars,
    std::uint32_t               elapsedSeconds,
    RewardShare                 share,
    std::uint32_t               linked);

// Mob levels added per star above the first, and the fixed bonus of a faction leve.
inline constexpr std::uint16_t kMobLevelsPerStar     = 3;
inline constexpr std::uint16_t kFactionMobLevelBonus = 3;
// True for a faction leve, whose difficulty stays at one star.
[[nodiscard]] bool HasFixedDifficulty(const MapLuaGuildleveEntry& catalog);
// Levels a spawned enemy gains at native difficulty 0 to 4.
[[nodiscard]] std::uint16_t MobLevelBonus(const MapLuaGuildleveEntry& catalog, std::uint32_t difficulty);
// Faction battlefields scale enemies from a baseline of two players.
inline constexpr std::uint32_t kPartyScalingBaseline      = 2;
inline constexpr std::uint32_t kPartyScalingHpMpPercent   = 8;
inline constexpr std::uint32_t kPartyScalingAttackPercent = 3;
// Percent of an enemy's HP and MP, and of its attack, for `players` in the run, or 100 for leves
// that do not scale.
[[nodiscard]] std::pair<std::uint32_t, std::uint32_t> PartyScalingPercent(std::uint32_t guildleveId, std::uint32_t players);

// Checks the chest lists against the loaded catalog and items and throws on a mismatch.
void ValidateBonusChestRules(const BonusChestRules& rules, const ValidationContext& context);

// True when the id is a reveal decoy: a hostile that belongs to no aim.
[[nodiscard]] bool IsRevealDecoy(const Placement& placement, std::uint32_t battleNpcId);
// True for a hostile that belongs to no aim: a reveal decoy or an ambient add.
[[nodiscard]] bool IsAmbientHostile(const Placement& placement, std::uint32_t battleNpcId);
// True when the placement releases or reveals roster members after the start.
[[nodiscard]] bool DefersRoster(const Placement& placement);
// True when an add rule holds the completion until its actors are defeated.
[[nodiscard]] bool HoldsCompletion(const Placement& placement);
// True when the aim lists only allies. The content script credits it.
[[nodiscard]] bool IsAllyAim(const Placement& placement, std::size_t aim);
// True when points credit the aim. The content script credits it.
[[nodiscard]] bool IsPointAim(const Placement& placement, std::size_t aim);

// Roster IDs each aim's own list stands for. A cumulative aim also counts the
// earlier aims' mobs, so its own share is the difference.
[[nodiscard]] std::array<std::uint16_t, 4> DirectTargets(const Placement& placement, const std::array<std::uint8_t, 4>& targets);
// Journal aim counts from the dead mobs of each aim's own list.
[[nodiscard]] std::array<std::uint8_t, 4> JournalProgress(const Placement& placement, const std::array<std::uint8_t, 4>& targets, const std::array<std::uint8_t, 4>& deadByOwnAim);

// One spawned roster member as the clear accounting sees it.
struct RosterMember
{
    std::uint8_t aim  = 0;
    bool         dead = false;
};

struct RosterEvaluation
{
    bool                        valid = false;
    std::array<std::uint8_t, 4> progress{};
    bool                        complete = false;
};

// Journal progress for the spawned members of a clear roster. A plain roster
// must be fully present; a staged or revealed one may still be partly unspawned.
// Invalid when an aim holds more members than its own share or progress would
// fall below the journal.
[[nodiscard]] RosterEvaluation EvaluateRoster(
    const Placement&                   placement,
    const std::array<std::uint8_t, 4>& targets,
    const std::array<std::uint8_t, 4>& journalCurrent,
    std::span<const RosterMember>      members);
// Repeatable per-kill seed, so a retried kill rolls the same result.
[[nodiscard]] std::uint64_t HuntDropSeed(std::uint32_t startTime, std::uint32_t guildleveId, std::uint32_t attemptCount, std::uint32_t battleNpcId);
// Items one kill yields. `need` is the aim's missing count and `remaining` the
// mobs of the aim still to die after this one; the roll is raised just enough
// that those mobs can finish the aim even if each yields only the maximum.
[[nodiscard]] std::uint32_t RollHuntDrop(const HuntDrop& rule, std::uint64_t seed, std::uint32_t need, std::uint64_t remaining);

[[nodiscard]] Placement                       Decode(std::string_view text);
[[nodiscard]] std::shared_ptr<const Snapshot> Freeze(
    std::vector<Record>      records,
    const ValidationContext& context);

} // namespace bahamut::map::data::guildleves
