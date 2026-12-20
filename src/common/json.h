#pragma once

// Bahamut-owned wrapper over the vendored nlohmann::json single header
// (ext/nlohmann, v3.11.3). Consumer code includes this header and uses
// bahamut::common::Json instead of depending on the third party directly,
// per the third-party-dependency wrapper rule in docs/style-guide.md.

#include <nlohmann/json.hpp>

namespace bahamut::common
{

using Json = nlohmann::json;

}
