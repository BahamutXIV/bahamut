# Precompiled third-party headers for the large first-party targets.
#
# The set holds only standard-library and vendored dependency headers, which
# change with a toolchain or dependency update, so editing a project header
# never invalidates a precompiled header. Keep project headers out of it.
#
# CMAKE_DISABLE_PRECOMPILE_HEADERS=ON turns every target's header off. The CI
# and Docker presets set it because their compiler caches do not cache
# precompiled-header compiles; a build without them also proves that each
# source includes what it uses.

set(BAHAMUT_PRECOMPILED_HEADERS
    <algorithm>
    <array>
    <chrono>
    <cstddef>
    <cstdint>
    <filesystem>
    <functional>
    <iostream>
    <map>
    <memory>
    <optional>
    <span>
    <string>
    <string_view>
    <unordered_map>
    <utility>
    <variant>
    <vector>
    <fmt/format.h>
    <fmt/printf.h>
    <spdlog/common.h>
    <alpaca/alpaca.h>
    <sol/sol.hpp>
)

# Extra headers, such as the test framework, follow the target name.
function(bahamut_precompile_headers target)
    target_precompile_headers(${target} PRIVATE ${BAHAMUT_PRECOMPILED_HEADERS} ${ARGN})
endfunction()
