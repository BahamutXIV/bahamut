#pragma once

#include <string_view>

namespace bahamut::auth
{

// Verified when a login names no account, so an unknown username runs the same
// Argon2id work (m=65536, t=3, p=1) as a wrong password. Its random plaintext
// was discarded at generation.
inline constexpr std::string_view kDummyArgon2idPhc =
    "$argon2id$v=19$m=65536,t=3,p=1$/guxqeW8DGPUgLBkoHYjKw$Pz61vwjDmf+6grtnXuyWNbZG5jSgp8qsnOhDmoYA3LY";

} // namespace bahamut::auth
