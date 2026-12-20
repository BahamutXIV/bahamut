#pragma once

#include "db/blob.h"

#include <cstdint>
#include <memory>
#include <string>
#include <variant>

namespace bahamut::db
{

// A single, type-erased prepared-statement parameter.
using BoundValue = std::variant<
    std::int8_t,
    std::uint8_t,
    std::int16_t,
    std::uint16_t,
    std::int32_t,
    std::uint32_t,
    std::int64_t,
    std::uint64_t,
    bool,
    float,
    double,
    std::string,
    std::shared_ptr<BlobWrapper>>;

} // namespace bahamut::db
