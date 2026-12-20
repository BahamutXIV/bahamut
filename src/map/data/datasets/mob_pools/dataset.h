#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map::data::pools
{

// One authored modifier row. A mob modifier uses the SetMobMod vocabulary;
// every other row is a normal modifier kept in the mob's modifier store.
struct Modifier
{
    std::uint16_t id{ 0 };
    std::int32_t  value{ 0 };
    bool          isMobModifier{ false };
};

struct Pool
{
    std::string                  name;
    std::uint32_t                id{ 0 };
    std::uint32_t                actorClassId{ 0 };
    std::optional<std::uint32_t> mobRaceId{};
    std::uint32_t                currentJob{ 0 };
    std::uint32_t                combatDelay{ 0 };
    double                       combatDmgMult{ 1 };
    std::uint8_t                 aggroType{ 0 };
    std::uint32_t                immunity{ 0 };
    std::uint32_t                spellListId{ 0 };
    std::uint32_t                skillListId{ 0 };
    std::string                  clientClassPath{};
    std::optional<std::uint32_t> hpOverride{};
    std::optional<std::uint32_t> mpOverride{};
    std::optional<std::uint32_t> strengthOverride{};
    std::optional<std::uint32_t> vitalityOverride{};
    std::optional<std::uint32_t> dexterityOverride{};
    std::optional<std::uint32_t> intelligenceOverride{};
    std::optional<std::uint32_t> mindOverride{};
    std::optional<std::uint32_t> pietyOverride{};
    std::optional<std::uint32_t> attackOverride{};
    std::optional<std::uint32_t> accuracyOverride{};
    std::optional<std::uint32_t> defenseOverride{};
    std::optional<std::uint32_t> evasionOverride{};
    bool                         isHostile{ true };
    bool                         isNotorious{ false };
    bool                         hpPerMille{ false };
    std::optional<float>         potencial{};
    std::uint8_t                 detectionType{ 0 };
    std::uint16_t                detectionRange{ 0 };
    std::vector<Modifier>        modifiers{};
};

struct Dataset
{
    using Records = std::map<std::string, Pool>;
    static Records Decode(std::string_view text);
};

} // namespace bahamut::map::data::pools
