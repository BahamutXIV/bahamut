#include "yaml_parser.h"

#include <algorithm>
#include <unordered_set>

namespace bahamut::yaml
{
namespace
{

void Verify(const Node& node, unsigned depth)
{
    if (depth > 64)
    {
        throw std::runtime_error("YAML nesting exceeds 64 levels");
    }
    if (node.IsMap())
    {
        std::unordered_set<std::string> keys;
        for (const auto& entry : node)
        {
            const auto key = entry.first.as<std::string>();
            if (!keys.insert(key).second)
            {
                throw std::runtime_error("duplicate YAML key: " + key);
            }
            Verify(entry.second, depth + 1);
        }
    }
    else if (node.IsSequence())
    {
        for (const auto& entry : node)
        {
            Verify(entry, depth + 1);
        }
    }
}

} // namespace

Node Read(std::string_view text)
{
    auto documents = YAML::LoadAll(std::string(text));
    if (documents.size() != 1)
    {
        throw std::runtime_error("expected one YAML document");
    }
    Verify(documents.front(), 0);
    return documents.front();
}

void Fields(const Node& node, std::initializer_list<std::string_view> names)
{
    if (!node.IsMap())
    {
        throw std::runtime_error("expected YAML mapping");
    }
    for (const auto& entry : node)
    {
        const auto key = entry.first.as<std::string>();
        if (std::find(names.begin(), names.end(), key) == names.end())
        {
            throw std::runtime_error("unknown YAML field: " + key);
        }
    }
}

} // namespace bahamut::yaml
