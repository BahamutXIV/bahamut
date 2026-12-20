#pragma once

#include "yaml_parser.h"

#include <charconv>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace bahamut::map::data::activity_yaml
{

// Row interface of activity_catalog_rows.h over one YAML mapping.
class YamlRow
{
public:
    YamlRow(const yaml::Node& node, std::string location)
    : node_(node)
    , location_(std::move(location))
    {
    }

    [[noreturn]] void InvalidField(const char* column) const
    {
        throw std::runtime_error(location_ + "." + column + " is invalid");
    }

    bool isNull(const std::string& column) const
    {
        const yaml::Node value   = node_[column];
        const bool       missing = !value.IsDefined() || value.IsNull();
        if (missing && column != "sweet_spot" && column != "required_quest_id" && column != "min_phase")
        {
            InvalidField(column.c_str());
        }
        return missing;
    }

    // Plain true or false only; a missing or null key reads as false when optional.
    bool Bool(const char* column, const bool optional = false) const
    {
        const yaml::Node value = node_[column];
        if (optional && (!value.IsDefined() || value.IsNull()))
        {
            return false;
        }
        if (!value.IsDefined() || !value.IsScalar() || value.Tag() != "?" || (value.Scalar() != "true" && value.Scalar() != "false"))
        {
            InvalidField(column);
        }
        return value.Scalar() == "true";
    }

    // Integers are read as int64 so the shared range checks decide.
    template <typename T>
    T get(const std::string& column) const
    {
        if constexpr (!std::is_same_v<T, std::string>)
        {
            if (column == "hidden" || column == "requires_truth")
            {
                return static_cast<T>(Bool(column.c_str()));
            }
        }
        const yaml::Node value = node_[column];
        if (!value.IsDefined() || !value.IsScalar())
        {
            InvalidField(column.c_str());
        }
        // Strings are quoted and numbers plain, as the Lua path typed them.
        if (value.Tag() != (std::is_same_v<T, std::string> ? "!" : "?"))
        {
            InvalidField(column.c_str());
        }
        const std::string& text = value.Scalar();
        if constexpr (std::is_same_v<T, std::string>)
        {
            return text;
        }
        else if constexpr (std::is_integral_v<T>)
        {
            T parsed{};
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), parsed);
            if (error != std::errc{} || end != text.data() + text.size())
            {
                InvalidField(column.c_str());
            }
            return parsed;
        }
        else
        {
            double wide{};
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), wide);
            if (error != std::errc{} || end != text.data() + text.size() || !std::isfinite(wide))
            {
                InvalidField(column.c_str());
            }
            const T narrowed = static_cast<T>(wide);
            if (!std::isfinite(narrowed))
            {
                InvalidField(column.c_str());
            }
            return narrowed;
        }
    }

private:
    yaml::Node  node_;
    std::string location_;
};

// Reads one top-level sequence of records through the shared native row rules.
template <typename Record, typename Maker, typename Key>
std::vector<Record> ReadRows(const yaml::Node& root, const char* array, std::initializer_list<std::string_view> fields, Maker maker, Key key, const char* keyFields)
{
    const yaml::Node rows = root[array];
    if (!rows.IsDefined() || !rows.IsSequence())
    {
        throw std::runtime_error(std::string(array) + " must be a sequence");
    }
    std::vector<Record> result;
    result.reserve(rows.size());
    std::set<decltype(key(Record{}))> keys;
    for (std::size_t index = 0; index < rows.size(); ++index)
    {
        const std::string location = std::string(array) + "[" + std::to_string(index + 1) + "]";
        const yaml::Node  row      = rows[index];
        if (!row.IsMap())
        {
            throw std::runtime_error(location + " must be a record");
        }
        try
        {
            yaml::Fields(row, fields);
        }
        catch (const std::exception& error)
        {
            throw std::runtime_error(location + ": " + error.what());
        }
        auto record = maker(YamlRow(row, location));
        if (!record)
        {
            throw std::runtime_error(location + " failed native record validation");
        }
        if (!keys.insert(key(*record)).second)
        {
            throw std::runtime_error(location + "." + keyFields + " duplicates a normalized key");
        }
        result.push_back(std::move(*record));
    }
    return result;
}

} // namespace bahamut::map::data::activity_yaml
