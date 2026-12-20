#pragma once

#include <array>
#include <cstddef>
#include <type_traits>

namespace bahamut::db::detail
{

template <typename T>
struct AlwaysFalse : std::false_type
{
};

template <typename T>
inline constexpr bool always_false_v = AlwaysFalse<T>::value;

template <typename T>
struct IsStdArray : std::false_type
{
};

template <typename T, std::size_t N>
struct IsStdArray<std::array<T, N>> : std::true_type
{
};

template <typename T>
inline constexpr bool is_std_array_v = IsStdArray<T>::value;

template <typename T>
struct IsStandardTrivial : std::bool_constant<std::is_standard_layout_v<T> && std::is_trivial_v<T>>
{
};

template <typename T>
inline constexpr bool is_standard_trivial_v = IsStandardTrivial<T>::value;

// A blob is any non-fundamental type shaped like raw bytes: a C array, a
// std::array, or another standard-layout trivial struct. Bound and extracted
// as a byte copy rather than through a typed column accessor.
template <typename T>
inline constexpr bool is_blob_v = (is_std_array_v<T> || std::is_array_v<T> || is_standard_trivial_v<T>) && !std::is_fundamental_v<T>;

template <typename T, bool = std::is_enum_v<T>>
struct EnumDecayImpl
{
    using Type = std::decay_t<T>;
};

template <typename T>
struct EnumDecayImpl<T, true>
{
    using Type = std::underlying_type_t<T>;
};

template <typename T>
using enum_decay_t = typename EnumDecayImpl<T>::Type;

} // namespace bahamut::db::detail
