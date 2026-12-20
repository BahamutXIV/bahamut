#pragma once

#include "common/json.h"

#include <optional>
#include <string>
#include <string_view>

namespace bahamut::auth::json
{

// Parses a request body into a flat object: strings and scalars only.
[[nodiscard]] std::optional<common::Json> ParseFlatObject(std::string_view body);

// Returns the member only when it is present and a string.
[[nodiscard]] const std::string* FindStringField(const common::Json& object, std::string_view key);

// Returns the quoted, escaped JSON string literal.
[[nodiscard]] std::string EncodeJsonString(std::string_view value);

} // namespace bahamut::auth::json
