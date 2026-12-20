#pragma once

#include "ipp.h"

#include <cstdint>
#include <vector>

namespace bahamut::ipc
{

// An Ipp-addressed message: a peer identity plus an opaque payload.
struct IppMessage
{
    Ipp                       ipp;
    std::vector<std::uint8_t> payload;
};

} // namespace bahamut::ipc
