#pragma once

#include <yaml-cpp/yaml.h>

#include <initializer_list>
#include <stdexcept>
#include <string>
#include <string_view>

namespace bahamut::yaml
{

using Node = YAML::Node;

[[nodiscard]] Node Read(std::string_view text);
void               Fields(const Node& node, std::initializer_list<std::string_view> names);

template <typename T>
[[nodiscard]] T Required(const Node& node, const char* name)
{
    const Node value = node[name];
    if (!value || value.IsNull())
    {
        throw std::runtime_error(std::string("missing YAML field: ") + name);
    }
    return value.as<T>();
}

template <typename T>
[[nodiscard]] T Value(const Node& node, const char* name, T fallback = {})
{
    const Node value = node[name];
    return !value || value.IsNull() ? fallback : value.as<T>();
}

} // namespace bahamut::yaml
