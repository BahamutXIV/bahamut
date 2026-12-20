#pragma once

#include "class_id.h"
#include "packets/support/chara_info.h"

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace bahamut::lobby
{

[[nodiscard]] std::optional<std::string_view> GetClassNameForId(ClassId id);

[[nodiscard]] std::vector<std::uint32_t> GetLevelOneDefaultActionIdsForClass(std::uint32_t id);

[[nodiscard]] std::optional<protocol::lobby::CharaInfo> ApplyInitialCharacterCreateState(
    protocol::lobby::CharaInfo charaInfo);

} // namespace bahamut::lobby
