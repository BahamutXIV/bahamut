#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace bahamut::map
{

// Hire and release of retainers. Lua passes dialog results; these operations
// validate natively and write the retainers and chara_retainers rows in one
// transaction. Every value below is CALIBRATION.

inline constexpr std::size_t kMaxRetainersPerCharacter = 2;
inline constexpr std::size_t kMaxRetainerNameLength    = 31;

// The retainer manager populace classes, one per starting city. Each city owns
// 75 consecutive OrdinaryRetainer actor classes starting at firstCandidate.
inline constexpr std::uint32_t kRetainerManagerLimsa      = 1000166;
inline constexpr std::uint32_t kRetainerManagerUldah      = 1000865;
inline constexpr std::uint32_t kRetainerManagerGridania   = 1001184;
inline constexpr std::uint32_t kRetainerCandidatesPerCity = 75;

struct RetainerManagerCity
{
    std::uint32_t managerClassId = 0;
    std::uint32_t firstCandidate = 0;
    // PROVISIONAL: the city's zone id stands in for the client place name.
    std::uint16_t placeName = 0;
};

// nullopt for a class that is not a retainer manager.
[[nodiscard]] std::optional<RetainerManagerCity> FindRetainerManagerCity(std::uint32_t managerClassId);

enum class RetainerNameError
{
    None,
    Empty,
    TooLong,
    NotLetters
};

struct RetainerNameCheck
{
    RetainerNameError error = RetainerNameError::None;
    // The trimmed name when error is None.
    std::string name;
};

// Trims ASCII whitespace, then requires 1 to 31 ASCII letters.
[[nodiscard]] RetainerNameCheck CheckRetainerName(std::string_view raw);

enum class RetainerRosterResultCode
{
    NotSaved,
    Saved,
    // the save was sent without a confirmed reply; the stored rows decide.
    Unknown
};

[[nodiscard]] std::string_view ToString(RetainerRosterResultCode resultCode) noexcept;

enum class RetainerHireError
{
    None,
    InvalidRequest,
    UnknownManager,
    CandidateOutOfRange,
    InvalidName,
    LimitReached,
    NameTaken,
    RepositoryFailed
};

[[nodiscard]] std::string_view ToString(RetainerHireError error) noexcept;

struct RetainerHireRequest
{
    std::uint32_t characterId      = 0;
    std::uint32_t managerClassId   = 0;
    std::uint32_t candidateClassId = 0;
    std::string   name;
};

struct RetainerHireResult
{
    RetainerHireError        error      = RetainerHireError::None;
    RetainerNameError        nameError  = RetainerNameError::None;
    RetainerRosterResultCode resultCode = RetainerRosterResultCode::NotSaved;
    // Set only when Saved.
    std::uint32_t retainerId = 0;
    std::string   name;

    [[nodiscard]] bool Saved() const
    {
        return error == RetainerHireError::None && resultCode == RetainerRosterResultCode::Saved;
    }
};

// Validates, then inserts retainers and chara_retainers in one transaction
// that rechecks the count and the name under lock.
[[nodiscard]] RetainerHireResult HireRetainer(const RetainerHireRequest& request);

// Advisory read for the first-talk refusal: true below the cap, false at it,
// nullopt on a repository failure. The hire transaction rechecks the count under
// the character row lock, so a stale answer cannot over-hire.
[[nodiscard]] std::optional<bool> CanHireRetainer(std::uint32_t characterId);

enum class RetainerReleaseError
{
    None,
    InvalidRequest,
    NotOwned,
    NotEmpty,
    RepositoryFailed
};

[[nodiscard]] std::string_view ToString(RetainerReleaseError error) noexcept;

struct RetainerReleaseResult
{
    RetainerReleaseError     error      = RetainerReleaseError::None;
    RetainerRosterResultCode resultCode = RetainerRosterResultCode::NotSaved;

    [[nodiscard]] bool Saved() const
    {
        return error == RetainerReleaseError::None && resultCode == RetainerRosterResultCode::Saved;
    }
};

// Refused while any retainer package holds an item or gil. Otherwise deletes the
// caller's chara_retainers link in one transaction, and with it the retainer_inventory
// and retainers rows when no other character is linked to the retainer.
[[nodiscard]] RetainerReleaseResult ReleaseRetainer(std::uint32_t characterId, std::uint32_t retainerId);

// The stored bazaar modeling choice of a retainer the character is linked to.
// nullopt on a repository failure or a missing link.
[[nodiscard]] std::optional<bool> GetRetainerBazaarModeling(std::uint32_t characterId, std::uint32_t retainerId);

// False on a repository failure. A retainer the character is not linked to is left unchanged.
[[nodiscard]] bool SetRetainerBazaarModeling(std::uint32_t characterId, std::uint32_t retainerId, bool enabled);

} // namespace bahamut::map
