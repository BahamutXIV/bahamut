#pragma once

#include "mob/party_loot.h"
#include "weekly_reset.h"

#include <cstdint>

namespace bahamut::map
{

inline constexpr char kLocalGuildleveAppraisalMultKey[]    = "LOCAL_GUILDLEVE_APPRAISAL_MULT";
inline constexpr char kGuildleveResetUtcOffsetMinutesKey[] = "GUILDLEVE_RESET_UTC_OFFSET_MINUTES";
inline constexpr char kWeeklyResetUtcOffsetMinutesKey[]    = "WEEKLY_RESET_UTC_OFFSET_MINUTES";
inline constexpr char kTeleportAnimaRequiredKey[]          = "TELEPORT_ANIMA_REQUIRED";
inline constexpr char kAirshipRequireLevel50Key[]          = "AIRSHIP_REQUIRE_LEVEL_50";
inline constexpr char kCalamityModeKey[]                   = "CALAMITY_MODE";
inline constexpr char kArrivalWeatherDalamudKey[]          = "ARRIVAL_WEATHER_DALAMUD";
inline constexpr char kUnendingJourneyUnlockedKey[]        = "UNENDING_JOURNEY_UNLOCKED";
inline constexpr char kArrivalDalamudMoonKey[]             = "ARRIVAL_DALAMUD_MOON";
inline constexpr char kAllSaintsWakeKey[]                  = "ALL_SAINTS_WAKE";
inline constexpr char kBaseSpeedKey[]                      = "BASE_SPEED";
inline constexpr char kMountSpeedKey[]                     = "MOUNT_SPEED";
inline constexpr char kAuditGmCmdKey[]                     = "AUDIT_GM_CMD";
inline constexpr char kMobHpMultKey[]                      = "MOB_HP_MULT";
inline constexpr char kMobMpMultKey[]                      = "MOB_MP_MULT";
inline constexpr char kMobStatsMultKey[]                   = "MOB_STATS_MULT";
inline constexpr char kMobTpGainMultKey[]                  = "MOB_TP_GAIN_MULT";
inline constexpr char kPlayerHpMultKey[]                   = "PLAYER_HP_MULT";
inline constexpr char kPlayerMpMultKey[]                   = "PLAYER_MP_MULT";
inline constexpr char kPlayerStatsMultKey[]                = "PLAYER_STATS_MULT";
inline constexpr char kPlayerTpGainMultKey[]               = "PLAYER_TP_GAIN_MULT";
inline constexpr char kNmHpMultKey[]                       = "NM_HP_MULT";
inline constexpr char kNmMpMultKey[]                       = "NM_MP_MULT";
inline constexpr char kNmStatsMultKey[]                    = "NM_STATS_MULT";
inline constexpr char kNmTpGainMultKey[]                   = "NM_TP_GAIN_MULT";
inline constexpr char kExpRateKey[]                        = "EXP_RATE";
inline constexpr char kPartyLootResponseSecondsKey[]       = "PARTY_LOOT_RESPONSE_SECONDS";
inline constexpr char kGearWearEnabledKey[]                = "GEAR_WEAR_ENABLED";
inline constexpr char kGearWearMobKillLossKey[]            = "GEAR_WEAR_MOB_KILL_LOSS_PERCENT";
inline constexpr char kSpiritbondEnabledKey[]              = "SPIRITBOND_ENABLED";
inline constexpr char kForceCastOverrideMsKey[]            = "FORCE_CAST_OVERRIDE_MS";
inline constexpr char kForceCastMultKey[]                  = "FORCE_CAST_MULT";
inline constexpr char kWhmMagicDamageMultKey[]             = "WHM_MAGIC_DAMAGE_MULT";
inline constexpr char kBlmMagicDamageMultKey[]             = "BLM_MAGIC_DAMAGE_MULT";
inline constexpr char kWhmHealingMultKey[]                 = "WHM_HEALING_MULT";
inline constexpr char kMobMagicDamageMultKey[]             = "MOB_MAGIC_DAMAGE_MULT";
inline constexpr char kNmMagicDamageMultKey[]              = "NM_MAGIC_DAMAGE_MULT";
inline constexpr char kMobHealingMultKey[]                 = "MOB_HEALING_MULT";
inline constexpr char kNmHealingMultKey[]                  = "NM_HEALING_MULT";

enum class AllSaintsWakeMode
{
    Auto,
    On,
    Off
};

[[nodiscard]] AllSaintsWakeMode LoadAllSaintsWakeModeFromProcessSettings();
[[nodiscard]] const char*       AllSaintsWakeModeName(AllSaintsWakeMode mode) noexcept;

struct MapSettings
{
    // Independent player bases in the common 0-255 settings/GM scale.
    double baseSpeed  = 50.0;
    double mountSpeed = 90.0;
    // Fixed offset from UTC, converted once at startup. No hot reload.
    std::int32_t guildleveResetUtcOffsetSeconds = 0;
    // Offset of the Tuesday 02:00 weekly boundary. No hot reload.
    std::int32_t weeklyResetUtcOffsetSeconds = kDefaultWeeklyResetUtcOffsetSeconds;
    // Future successful crafts only; stored increments never rescale on refresh.
    double localGuildleveAppraisalMult = 1.0;
    bool   teleportAnimaRequired       = true;
    // Frees five camps and sends the matching special-event work.
    bool calamityMode = false;
    // Arrival weather is clear or the Dalamud sky observed in retail 1.23b captures.
    bool arrivalWeatherDalamud = false;
    // False sends clear-all; true sends retail Dalamud level 0.
    bool arrivalDalamudMoon = false;
    // GM command audit threshold. Zero disables logging.
    std::uint8_t auditGmCmd = 0U;
    // Battle System Adjustments. Retail baseline is 1.0 for every knob.
    // HP/MP/Stats/TP feed the battle and spawn paths; Lua reads the
    // auto-attack knobs itself.
    double mobHpMult        = 1.0;
    double mobMpMult        = 1.0;
    double mobStatsMult     = 1.0;
    double mobTpGainMult    = 1.0;
    double playerHpMult     = 1.0;
    double playerMpMult     = 1.0;
    double playerStatsMult  = 1.0;
    double playerTpGainMult = 1.0;
    double nmHpMult         = 1.0;
    double nmMpMult         = 1.0;
    double nmStatsMult      = 1.0;
    double nmTpGainMult     = 1.0;
    // Scales battle experience awards. 1.0 is the retail baseline.
    double expRate = 1.0;
    // Applies only to newly admitted shared drops.
    std::uint32_t partyLootResponseSeconds = kPartyLootResponseSeconds;
    // Gear wear is disabled and spiritbond is enabled by default.
    bool   gearWearEnabled            = false;
    double gearWearMobKillLossPercent = 1.0;
    bool   spiritbondEnabled          = true;
    // Force-cast modification (recovered client boundary: direct override if
    // nonzero, else multiplier if nonzero, no additive stage).
    std::uint32_t forceCastOverrideMs = 0U;
    double        forceCastMult       = 1.0;
    // Job and mob magic/healing output multipliers. 1.0 is the retail
    // baseline; negative values read as 1.0.
    double whmMagicDamageMult = 1.0;
    double blmMagicDamageMult = 1.0;
    double whmHealingMult     = 1.0;
    double mobMagicDamageMult = 1.0;
    double nmMagicDamageMult  = 1.0;
    double mobHealingMult     = 1.0;
    double nmHealingMult      = 1.0;
    // New-admission quotes only; admitted completion and exits never use this gate.
    bool              airshipRequireLevel50 = false;
    AllSaintsWakeMode allSaintsWake         = AllSaintsWakeMode::Auto;
    // True replays every Unending Journey row instead of completed quests only.
    bool unendingJourneyUnlocked = false;
};

// Reads the "main." domain (gameplay rules) and the "map." domain (arrival
// presentation and GM command auditing), retaining built-in defaults for
// missing keys.
[[nodiscard]] MapSettings LoadMapSettingsFromProcessSettings();

// The process snapshot retains struct defaults until startup sets it.
void                             SetActiveMapSettings(const MapSettings& settings);
[[nodiscard]] const MapSettings& ActiveMapSettings();

// The special-event work the client is told and Lua reads.
[[nodiscard]] std::uint16_t ActiveSpecialEventWork();

// Refreshes process settings and reapplies the live logger pattern.
void RefreshProcessSettingsViews();

} // namespace bahamut::map
