#pragma once

#include "db/blob.h"
#include "db/bound_value.h"
#include "db/traits.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace bahamut::db::detail
{

// Lowers a single C++ argument into a type-erased BoundValue, appending it to
// the parameter list.
template <typename T>
void lowerBoundValue(std::vector<BoundValue>& params, T&& value);

// Lowers a full argument pack into a parameter list, preserving left-to-right
// order.
template <typename... Args>
std::vector<BoundValue> lowerBoundValues(Args&&... args);

//
// Out-of-line template definitions
//

template <typename T>
void lowerBoundValue(std::vector<BoundValue>& params, T&& value)
{
    using U = enum_decay_t<std::remove_cvref_t<T>>;

    if constexpr (std::is_same_v<U, std::int32_t>)
    {
        params.emplace_back(std::in_place_type<std::int32_t>, static_cast<std::int32_t>(value));
    }
    else if constexpr (std::is_same_v<U, std::uint32_t>)
    {
        params.emplace_back(std::in_place_type<std::uint32_t>, static_cast<std::uint32_t>(value));
    }
    // The long long spellings are distinct types from int64_t/uint64_t on
    // LP64 targets (glibc types them as long), so ULL-literal arithmetic at
    // call sites needs its own match; on MSVC they are the same type and the
    // extra comparison is redundant but harmless.
    else if constexpr (std::is_same_v<U, std::int64_t> || std::is_same_v<U, long long>)
    {
        params.emplace_back(std::in_place_type<std::int64_t>, static_cast<std::int64_t>(value));
    }
    else if constexpr (std::is_same_v<U, std::uint64_t> || std::is_same_v<U, unsigned long long>)
    {
        params.emplace_back(std::in_place_type<std::uint64_t>, static_cast<std::uint64_t>(value));
    }
    else if constexpr (std::is_same_v<U, std::int16_t>)
    {
        params.emplace_back(std::in_place_type<std::int16_t>, static_cast<std::int16_t>(value));
    }
    else if constexpr (std::is_same_v<U, std::uint16_t>)
    {
        params.emplace_back(std::in_place_type<std::uint16_t>, static_cast<std::uint16_t>(value));
    }
    else if constexpr (std::is_same_v<U, std::int8_t>)
    {
        params.emplace_back(std::in_place_type<std::int8_t>, static_cast<std::int8_t>(value));
    }
    else if constexpr (std::is_same_v<U, std::uint8_t>)
    {
        params.emplace_back(std::in_place_type<std::uint8_t>, static_cast<std::uint8_t>(value));
    }
    else if constexpr (std::is_same_v<U, bool>)
    {
        params.emplace_back(std::in_place_type<bool>, static_cast<bool>(value));
    }
    else if constexpr (std::is_same_v<U, double>)
    {
        params.emplace_back(std::in_place_type<double>, static_cast<double>(value));
    }
    else if constexpr (std::is_same_v<U, float>)
    {
        params.emplace_back(std::in_place_type<float>, static_cast<float>(value));
    }
    else if constexpr (std::is_same_v<U, std::string>)
    {
        params.emplace_back(std::in_place_type<std::string>, value);
    }
    else if constexpr (std::is_same_v<U, const char*> || std::is_same_v<U, char*>)
    {
        params.emplace_back(std::in_place_type<std::string>, value);
    }
    else if constexpr (std::is_same_v<U, std::size_t>)
    {
        params.emplace_back(std::in_place_type<std::uint64_t>, static_cast<std::uint64_t>(value));
    }
    else if constexpr (is_blob_v<U>)
    {
        params.emplace_back(std::in_place_type<std::shared_ptr<BlobWrapper>>, BlobWrapper::create(value));
    }
    else
    {
        static_assert(always_false_v<T>, "Unsupported type in binder");
    }
}

template <typename... Args>
std::vector<BoundValue> lowerBoundValues(Args&&... args)
{
    std::vector<BoundValue> params;
    params.reserve(sizeof...(Args));
    (lowerBoundValue(params, std::forward<Args>(args)), ...);
    return params;
}

} // namespace bahamut::db::detail
