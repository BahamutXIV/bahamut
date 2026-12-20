#include "guildleves.h"
#include "director/director_spawn.h"

#include <algorithm>
#include <array>
#include <exception>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <string>

namespace bahamut::map
{
namespace
{

template <typename Narrow>
[[nodiscard]] std::optional<Narrow> readUnsigned(
    const db::ResultSet& rset,
    const std::string&   key)
{
    const std::uint64_t wide = rset.Get<std::uint64_t>(key);
    if (wide > std::numeric_limits<Narrow>::max())
    {
        return std::nullopt;
    }
    return static_cast<Narrow>(wide);
}

[[nodiscard]] std::optional<std::int8_t> readInt8(
    const db::ResultSet& rset,
    const std::string&   key)
{
    const std::int64_t wide = rset.Get<std::int64_t>(key);
    if (wide < std::numeric_limits<std::int8_t>::min() ||
        wide > std::numeric_limits<std::int8_t>::max())
    {
        return std::nullopt;
    }
    return static_cast<std::int8_t>(wide);
}

[[nodiscard]] std::optional<MapLuaGuildleveEntry> makeGuildleveEntry(
    const db::ResultSet& rset)
{
    constexpr std::array kRequiredColumns = {
        "id", "class_type", "location", "level", "aetheryte", "plate_id", "border_id", "objective", "party_recommended", "target_location", "authority", "time_limit", "skill", "favor_count", "aim_num1", "aim_num2", "aim_num3", "aim_num4", "item1", "item2", "item3", "item4", "mob1", "mob2", "mob3", "mob4", "faction_credit_required"
    };
    for (const char* column : kRequiredColumns)
    {
        if (rset.IsNull(column))
        {
            return std::nullopt;
        }
    }

    const std::optional<std::uint16_t> factionCreditRequired =
        readUnsigned<std::uint16_t>(rset, "faction_credit_required");
    const std::optional<std::uint16_t> level =
        readUnsigned<std::uint16_t>(rset, "level");
    const std::optional<std::uint8_t> timeLimit =
        readUnsigned<std::uint8_t>(rset, "time_limit");
    const std::optional<std::uint8_t> favorCount =
        readUnsigned<std::uint8_t>(rset, "favor_count");
    const std::optional<std::int8_t> aim1 = readInt8(rset, "aim_num1");
    const std::optional<std::int8_t> aim2 = readInt8(rset, "aim_num2");
    const std::optional<std::int8_t> aim3 = readInt8(rset, "aim_num3");
    const std::optional<std::int8_t> aim4 = readInt8(rset, "aim_num4");
    if (!factionCreditRequired.has_value() || !level.has_value() || !timeLimit.has_value() ||
        !favorCount.has_value() || !aim1.has_value() || !aim2.has_value() ||
        !aim3.has_value() || !aim4.has_value())
    {
        return std::nullopt;
    }
    // The retail director initializer needs a location for the leve's aetheryte;
    // reject the catalog at load rather than strand an accepted leve later.
    if (!GuildleveAetheryteLocation(rset.Get<std::uint32_t>("aetheryte")).has_value())
    {
        return std::nullopt;
    }

    MapLuaGuildleveEntry entry;
    entry.guildleveId           = rset.Get<std::uint32_t>("id");
    entry.classType             = rset.Get<std::uint32_t>("class_type");
    entry.location              = rset.Get<std::uint32_t>("location");
    entry.level                 = *level;
    entry.aetheryte             = rset.Get<std::uint32_t>("aetheryte");
    entry.plateId               = rset.Get<std::uint32_t>("plate_id");
    entry.borderId              = rset.Get<std::uint32_t>("border_id");
    entry.objective             = rset.Get<std::uint32_t>("objective");
    entry.partyRecommended      = rset.Get<std::uint32_t>("party_recommended");
    entry.targetLocation        = rset.Get<std::uint32_t>("target_location");
    entry.authority             = rset.Get<std::uint32_t>("authority");
    entry.timeLimit             = *timeLimit;
    entry.skill                 = rset.Get<std::uint32_t>("skill");
    entry.favorCount            = *favorCount;
    entry.aim1                  = *aim1;
    entry.aim2                  = *aim2;
    entry.aim3                  = *aim3;
    entry.aim4                  = *aim4;
    entry.item1                 = rset.Get<std::uint32_t>("item1");
    entry.item2                 = rset.Get<std::uint32_t>("item2");
    entry.item3                 = rset.Get<std::uint32_t>("item3");
    entry.item4                 = rset.Get<std::uint32_t>("item4");
    entry.mob1                  = rset.Get<std::uint32_t>("mob1");
    entry.mob2                  = rset.Get<std::uint32_t>("mob2");
    entry.mob3                  = rset.Get<std::uint32_t>("mob3");
    entry.mob4                  = rset.Get<std::uint32_t>("mob4");
    entry.factionCreditRequired = *factionCreditRequired;
    return entry;
}

constexpr std::array kLocalColumns = {
    "id",
    "plate_id",
    "border_id",
    "recommended_class",
    "issuing_location",
    "guildleve_location",
    "delivery_display_name",
    "unk1",
    "unk2",
    "unk3",
    "unk4",
    "objective_item_id1",
    "objective_quantity1",
    "number_of_attempts1",
    "recommended_level1",
    "reward_item_id1",
    "reward_quantity1",
    "objective_item_id2",
    "objective_quantity2",
    "number_of_attempts2",
    "recommended_level2",
    "reward_item_id2",
    "reward_quantity2",
    "objective_item_id3",
    "objective_quantity3",
    "number_of_attempts3",
    "recommended_level3",
    "reward_item_id3",
    "reward_quantity3",
    "objective_item_id4",
    "objective_quantity4",
    "number_of_attempts4",
    "recommended_level4",
    "reward_item_id4",
    "reward_quantity4"
};

} // namespace

bool GuildlevesResult::Succeeded() const
{
    return error == GuildlevesError::None && dbStatus.Succeeded();
}

GuildlevesResult QueryGuildleves::GetGuildleves()
{
    std::unique_ptr<db::ResultSet> rset =
        db::PreparedStmt(std::string(kGetGuildlevesSql));
    if (rset == nullptr)
    {
        return {
            GuildlevesError::QueryFailed,
            { db::DbError::QueryFailed, "guildleve query failed" },
            {}
        };
    }

    GuildlevesResult result;
    for (std::size_t rowIndex = 0; rset->Next(); ++rowIndex)
    {
        std::optional<MapLuaGuildleveEntry> entry = makeGuildleveEntry(*rset);
        if (!entry.has_value())
        {
            const std::string idText = rset->IsNull("id")
                                           ? std::string("unavailable")
                                           : std::to_string(rset->Get<std::uint32_t>("id"));
            return {
                GuildlevesError::InvalidRow,
                { db::DbError::QueryFailed,
                  "guildleve query returned an invalid row (index " +
                      std::to_string(rowIndex) + ", id " + idText + ")" },
                {}
            };
        }
        result.entries.push_back(*entry);
    }
    return result;
}

bool LocalGuildlevesResult::Succeeded() const
{
    return error == GuildlevesError::None && dbStatus.Succeeded();
}

LocalGuildlevesResult QueryGuildleves::GetLocalGuildleves(
    std::span<const MapLuaGuildleveEntry> generalCatalog)
{
    const auto invalid = [](const std::string& reason)
    {
        return LocalGuildlevesResult{ GuildlevesError::InvalidRow,
                                      { db::DbError::QueryFailed, "local guildleve catalog: " + reason },
                                      {} };
    };
    try
    {
        std::set<std::uint32_t> identities;
        for (const auto& entry : generalCatalog)
        {
            if (!identities.insert(entry.guildleveId).second)
            {
                return invalid("duplicate general identity");
            }
        }
        auto rset = db::PreparedStmt(std::string(kGetLocalGuildlevesSql));
        if (!rset)
        {
            return { GuildlevesError::QueryFailed,
                     { db::DbError::QueryFailed, "local guildleve query failed" },
                     {} };
        }
        LocalGuildlevesResult result;
        while (rset->Next())
        {
            std::array<std::uint32_t, kLocalColumns.size()> values{};
            for (std::size_t columnIndex = 0; columnIndex < kLocalColumns.size(); ++columnIndex)
            {
                const std::string column = kLocalColumns[columnIndex];
                if (rset->IsNull(column))
                {
                    return invalid("missing variant or metadata column " + column);
                }
                const auto value = readUnsigned<std::uint32_t>(*rset, column);
                if (!value)
                {
                    return invalid("source value outside uint32 projection: " + column);
                }
                values[columnIndex] = *value;
            }
            if (values[0] == 0 || !identities.insert(values[0]).second)
            {
                return invalid("duplicate identity across catalogs");
            }
            if (values[3] == 0)
            {
                return invalid("local row has no recommended class");
            }
            MapLuaLocalGuildleveEntry entry;
            entry.guildleveId         = values[0];
            entry.plateId             = values[1];
            entry.borderId            = values[2];
            entry.recommendedClass    = values[3];
            entry.issuingLocation     = values[4];
            entry.guildleveLocation   = values[5];
            entry.deliveryDisplayName = values[6];
            for (std::size_t unknown = 0; unknown < entry.unknown.size(); ++unknown)
            {
                entry.unknown[unknown] = values[7 + unknown];
            }
            for (std::size_t variant = 0; variant < entry.variants.size(); ++variant)
            {
                const std::size_t column = 11 + variant * 6;
                entry.variants[variant]  = { static_cast<std::uint8_t>(variant + 1),
                                             values[column],
                                             values[column + 1],
                                             values[column + 2],
                                             values[column + 3],
                                             values[column + 4],
                                             values[column + 5] };
            }
            result.entries.push_back(entry);
        }
        // An unseeded table would otherwise disable every local offer silently.
        if (result.entries.empty())
        {
            return invalid("passive_guildleve_craft has no rows");
        }
        return result;
    }
    catch (const std::exception& error)
    {
        return invalid(error.what());
    }
}

} // namespace bahamut::map
