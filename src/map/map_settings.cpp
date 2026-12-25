#include "map_settings.h"
#include "log/log.h"
#include "log/logging_settings.h"
#include "protocol/game/s2c/0x0196_set_special_event_work.h"
#include "settings.h"

#include <cmath>
#include <stdexcept>
#include <string>
#include <string_view>

namespace bahamut::map
{
namespace
{

[[nodiscard]] std::string mapKey(std::string_view key)
{
    return "map." + std::string(key);
}

[[nodiscard]] std::string mainKey(std::string_view key)
{
    return "main." + std::string(key);
}

[[nodiscard]] MapSettings& activeSlot()
{
    static MapSettings active;
    return active;
}

} // namespace

AllSaintsWakeMode LoadAllSaintsWakeModeFromProcessSettings()
{
    const auto found = bahamut::settings::settingsMap.find(mainKey(kAllSaintsWakeKey));
    if (found == bahamut::settings::settingsMap.end())
    {
        return AllSaintsWakeMode::Auto;
    }
    const auto* value = std::get_if<std::string>(&found->second);
    if (value != nullptr)
    {
        if (*value == "auto")
        {
            return AllSaintsWakeMode::Auto;
        }
        if (*value == "on")
        {
            return AllSaintsWakeMode::On;
        }
        if (*value == "off")
        {
            return AllSaintsWakeMode::Off;
        }
    }
    throw std::runtime_error("main.ALL_SAINTS_WAKE must be auto, on, or off");
}

const char* AllSaintsWakeModeName(const AllSaintsWakeMode mode) noexcept
{
    switch (mode)
    {
        case AllSaintsWakeMode::Auto:
            return "auto";
        case AllSaintsWakeMode::On:
            return "on";
        case AllSaintsWakeMode::Off:
            return "off";
    }
    return "off";
}

MapSettings LoadMapSettingsFromProcessSettings()
{
    MapSettings settings;
    settings.allSaintsWake  = LoadAllSaintsWakeModeFromProcessSettings();
    const auto speedSetting = [](std::string_view key, double fallback)
    {
        const auto found = bahamut::settings::settingsMap.find(mainKey(key));
        if (found == bahamut::settings::settingsMap.end())
        {
            return fallback;
        }
        const auto* value = std::get_if<double>(&found->second);
        if (value == nullptr || !std::isfinite(*value) || *value < 0.0 || *value > 255.0)
        {
            ShowErrorFmt("main.{} must be a finite number from 0 through 255; using {}", key, fallback);
            return fallback;
        }
        return *value;
    };
    settings.baseSpeed    = speedSetting(kBaseSpeedKey, 50.0);
    settings.mountSpeed   = speedSetting(kMountSpeedKey, 90.0);
    const auto lootWindow = bahamut::settings::settingsMap.find(mainKey(kPartyLootResponseSecondsKey));
    if (lootWindow != bahamut::settings::settingsMap.end())
    {
        const auto* seconds = std::get_if<double>(&lootWindow->second);
        if (!seconds || !std::isfinite(*seconds) || std::floor(*seconds) != *seconds || *seconds < 1.0 || *seconds > 4294967295.0)
        {
            throw std::runtime_error("main.PARTY_LOOT_RESPONSE_SECONDS must be a positive uint32 integer");
        }
        settings.partyLootResponseSeconds = static_cast<std::uint32_t>(*seconds);
    }
    const auto phase = bahamut::settings::settingsMap.find(mainKey(kGuildleveResetUtcOffsetMinutesKey));
    if (phase != bahamut::settings::settingsMap.end())
    {
        const double* minutes = std::get_if<double>(&phase->second);
        if (minutes == nullptr || !std::isfinite(*minutes) || std::floor(*minutes) != *minutes ||
            *minutes < -720 || *minutes > 840)
        {
            throw std::runtime_error("main.GUILDLEVE_RESET_UTC_OFFSET_MINUTES must be a finite integer from -720 through 840");
        }
        settings.guildleveResetUtcOffsetSeconds = static_cast<std::int32_t>(*minutes) * 60;
    }

    const auto weekly = bahamut::settings::settingsMap.find(mainKey(kWeeklyResetUtcOffsetMinutesKey));
    if (weekly != bahamut::settings::settingsMap.end())
    {
        const double* minutes = std::get_if<double>(&weekly->second);
        if (minutes == nullptr || !std::isfinite(*minutes) || std::floor(*minutes) != *minutes ||
            *minutes < -720 || *minutes > 840)
        {
            throw std::runtime_error("main.WEEKLY_RESET_UTC_OFFSET_MINUTES must be a finite integer from -720 through 840");
        }
        settings.weeklyResetUtcOffsetSeconds = static_cast<std::int32_t>(*minutes) * 60;
    }

    const auto appraisal = bahamut::settings::settingsMap.find(mainKey(kLocalGuildleveAppraisalMultKey));
    if (appraisal != bahamut::settings::settingsMap.end())
    {
        const double* multiplier = std::get_if<double>(&appraisal->second);
        if (multiplier == nullptr || !std::isfinite(*multiplier) || *multiplier < 0)
        {
            throw std::runtime_error("main.LOCAL_GUILDLEVE_APPRAISAL_MULT must be a finite nonnegative number");
        }
        settings.localGuildleveAppraisalMult = *multiplier;
    }

    if (bahamut::settings::Contains(mainKey(kTeleportAnimaRequiredKey)))
    {
        settings.teleportAnimaRequired = bahamut::settings::Get<bool>(mainKey(kTeleportAnimaRequiredKey));
    }
    if (bahamut::settings::Contains(mainKey(kAirshipRequireLevel50Key)))
    {
        settings.airshipRequireLevel50 = bahamut::settings::Get<bool>(mainKey(kAirshipRequireLevel50Key));
    }
    if (bahamut::settings::Contains(mainKey(kCalamityModeKey)))
    {
        settings.calamityMode = bahamut::settings::Get<bool>(mainKey(kCalamityModeKey));
    }
    if (bahamut::settings::Contains(mainKey(kUnendingJourneyUnlockedKey)))
    {
        settings.unendingJourneyUnlocked = bahamut::settings::Get<bool>(mainKey(kUnendingJourneyUnlockedKey));
    }
    if (bahamut::settings::Contains(mapKey(kArrivalWeatherDalamudKey)))
    {
        settings.arrivalWeatherDalamud = bahamut::settings::Get<bool>(mapKey(kArrivalWeatherDalamudKey));
    }
    if (bahamut::settings::Contains(mapKey(kArrivalDalamudMoonKey)))
    {
        settings.arrivalDalamudMoon = bahamut::settings::Get<bool>(mapKey(kArrivalDalamudMoonKey));
    }
    if (bahamut::settings::Contains(mapKey(kAuditGmCmdKey)))
    {
        settings.auditGmCmd = bahamut::settings::Get<std::uint8_t>(mapKey(kAuditGmCmdKey));
    }
    if (bahamut::settings::Contains(mainKey(kMobHpMultKey)))
    {
        settings.mobHpMult = bahamut::settings::Get<double>(mainKey(kMobHpMultKey));
    }
    if (bahamut::settings::Contains(mainKey(kMobMpMultKey)))
    {
        settings.mobMpMult = bahamut::settings::Get<double>(mainKey(kMobMpMultKey));
    }
    if (bahamut::settings::Contains(mainKey(kMobStatsMultKey)))
    {
        settings.mobStatsMult = bahamut::settings::Get<double>(mainKey(kMobStatsMultKey));
    }
    if (bahamut::settings::Contains(mainKey(kMobTpGainMultKey)))
    {
        settings.mobTpGainMult = bahamut::settings::Get<double>(mainKey(kMobTpGainMultKey));
    }
    if (bahamut::settings::Contains(mainKey(kPlayerHpMultKey)))
    {
        settings.playerHpMult = bahamut::settings::Get<double>(mainKey(kPlayerHpMultKey));
    }
    if (bahamut::settings::Contains(mainKey(kPlayerMpMultKey)))
    {
        settings.playerMpMult = bahamut::settings::Get<double>(mainKey(kPlayerMpMultKey));
    }
    if (bahamut::settings::Contains(mainKey(kPlayerStatsMultKey)))
    {
        settings.playerStatsMult = bahamut::settings::Get<double>(mainKey(kPlayerStatsMultKey));
    }
    if (bahamut::settings::Contains(mainKey(kPlayerTpGainMultKey)))
    {
        settings.playerTpGainMult = bahamut::settings::Get<double>(mainKey(kPlayerTpGainMultKey));
    }
    if (bahamut::settings::Contains(mainKey(kNmHpMultKey)))
    {
        settings.nmHpMult = bahamut::settings::Get<double>(mainKey(kNmHpMultKey));
    }
    if (bahamut::settings::Contains(mainKey(kNmMpMultKey)))
    {
        settings.nmMpMult = bahamut::settings::Get<double>(mainKey(kNmMpMultKey));
    }
    if (bahamut::settings::Contains(mainKey(kNmStatsMultKey)))
    {
        settings.nmStatsMult = bahamut::settings::Get<double>(mainKey(kNmStatsMultKey));
    }
    if (bahamut::settings::Contains(mainKey(kNmTpGainMultKey)))
    {
        settings.nmTpGainMult = bahamut::settings::Get<double>(mainKey(kNmTpGainMultKey));
    }
    if (bahamut::settings::Contains(mainKey(kExpRateKey)))
    {
        settings.expRate = bahamut::settings::Get<double>(mainKey(kExpRateKey));
    }
    if (bahamut::settings::Contains(mainKey(kGearWearEnabledKey)))
    {
        settings.gearWearEnabled = bahamut::settings::Get<bool>(mainKey(kGearWearEnabledKey));
    }
    if (bahamut::settings::Contains(mainKey(kGearWearMobKillLossKey)))
    {
        settings.gearWearMobKillLossPercent =
            bahamut::settings::Get<double>(mainKey(kGearWearMobKillLossKey));
    }
    if (bahamut::settings::Contains(mainKey(kSpiritbondEnabledKey)))
    {
        settings.spiritbondEnabled = bahamut::settings::Get<bool>(mainKey(kSpiritbondEnabledKey));
    }
    if (bahamut::settings::Contains(mainKey(kForceCastOverrideMsKey)))
    {
        settings.forceCastOverrideMs = bahamut::settings::Get<std::uint32_t>(
            mainKey(kForceCastOverrideMsKey));
    }
    if (bahamut::settings::Contains(mainKey(kForceCastMultKey)))
    {
        settings.forceCastMult = bahamut::settings::Get<double>(mainKey(kForceCastMultKey));
    }
    if (bahamut::settings::Contains(mainKey(kWhmMagicDamageMultKey)))
    {
        settings.whmMagicDamageMult = bahamut::settings::Get<double>(mainKey(kWhmMagicDamageMultKey));
    }
    if (bahamut::settings::Contains(mainKey(kBlmMagicDamageMultKey)))
    {
        settings.blmMagicDamageMult = bahamut::settings::Get<double>(mainKey(kBlmMagicDamageMultKey));
    }
    if (bahamut::settings::Contains(mainKey(kWhmHealingMultKey)))
    {
        settings.whmHealingMult = bahamut::settings::Get<double>(mainKey(kWhmHealingMultKey));
    }
    if (bahamut::settings::Contains(mainKey(kMobMagicDamageMultKey)))
    {
        settings.mobMagicDamageMult = bahamut::settings::Get<double>(mainKey(kMobMagicDamageMultKey));
    }
    if (bahamut::settings::Contains(mainKey(kNmMagicDamageMultKey)))
    {
        settings.nmMagicDamageMult = bahamut::settings::Get<double>(mainKey(kNmMagicDamageMultKey));
    }
    if (bahamut::settings::Contains(mainKey(kMobHealingMultKey)))
    {
        settings.mobHealingMult = bahamut::settings::Get<double>(mainKey(kMobHealingMultKey));
    }
    if (bahamut::settings::Contains(mainKey(kNmHealingMultKey)))
    {
        settings.nmHealingMult = bahamut::settings::Get<double>(mainKey(kNmHealingMultKey));
    }

    return settings;
}

void SetActiveMapSettings(const MapSettings& settings)
{
    activeSlot() = settings;
}

const MapSettings& ActiveMapSettings()
{
    return activeSlot();
}

std::uint16_t ActiveSpecialEventWork()
{
    return ActiveMapSettings().calamityMode ? protocol::map::kSetSpecialEventWorkCalamity
                                            : protocol::map::kSetSpecialEventWorkBombFestival;
}

void RefreshProcessSettingsViews()
{
    bahamut::common::SetActiveLogSettings(bahamut::common::LoadLogSettingsFromProcessSettings());
    bahamut::common::SetPattern(bahamut::common::ActiveLogSettings().pattern);
    MapSettings refreshed                    = LoadMapSettingsFromProcessSettings();
    refreshed.guildleveResetUtcOffsetSeconds = ActiveMapSettings().guildleveResetUtcOffsetSeconds;
    refreshed.weeklyResetUtcOffsetSeconds    = ActiveMapSettings().weeklyResetUtcOffsetSeconds;
    SetActiveMapSettings(refreshed);
}

} // namespace bahamut::map
