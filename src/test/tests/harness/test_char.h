#pragma once

#include "actor/character_state.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::test
{

class TestChar final
{
public:
    [[nodiscard]] static TestChar Create(bahamut::map::CharacterCore character);

    TestChar(const TestChar&)            = delete;
    TestChar& operator=(const TestChar&) = delete;

    TestChar(TestChar&& other) noexcept;
    TestChar& operator=(TestChar&& other) noexcept;

    ~TestChar();

    [[nodiscard]] std::string_view                   Error() const noexcept;
    [[nodiscard]] std::uint32_t                      CharacterId() const noexcept;
    [[nodiscard]] const bahamut::map::CharacterCore& Character() const noexcept;

    // Cleanup is idempotent and may be called to observe a cleanup failure.
    [[nodiscard]] bool Cleanup() noexcept;

    // Runtime-created instances can outlive their inventory link after use.
    void TrackServerItemIdForCleanup(std::uint64_t serverItemId);

private:
    explicit TestChar(bahamut::map::CharacterCore character);

    bool Seed() noexcept;
    bool Validate() noexcept;
    bool HasExistingRows() noexcept;
    bool InsertCore() noexcept;
    bool InsertClassRows() noexcept;
    bool InsertAttributeAllocation() noexcept;
    bool InsertAppearance() noexcept;
    bool InsertStateRows() noexcept;
    bool InsertInventoryRows() noexcept;
    bool SetError(std::string message) noexcept;

    bahamut::map::CharacterCore character_;
    std::uint32_t               characterId_      = 0;
    std::uint32_t               userId_           = 0;
    std::uint32_t               serverId_         = 0;
    bool                        seeded_           = false;
    bool                        existingIdentity_ = false;
    std::string                 error_;
    std::vector<std::uint64_t>  insertedServerItemIds_;
};

} // namespace bahamut::test
