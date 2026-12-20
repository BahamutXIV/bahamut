#pragma once

#include "class_id.h"
#include "item_persistence.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace bahamut::map
{

enum class ResourceMedicineState
{
    Pending,
    Saving,
    Unknown,
    Saved,
    Refused,
    Conflict
};

struct MedicineStatusRows
{
    std::optional<CharacterStatusEffect> medicated;
    std::optional<CharacterStatusEffect> protect;
    // Only read when a Protect use replaces a held Protect II.
    std::optional<CharacterStatusEffect> protect2;
    std::optional<CharacterStatusEffect> attribute;
};

struct TonicRecipientRows
{
    std::uint32_t                        characterId = 0U;
    std::int16_t                         hp          = 0;
    std::int16_t                         mp          = 0;
    ClassId                              mainSkill   = kNoClassId;
    std::uint16_t                        actorState  = 0U;
    std::optional<CharacterStatusEffect> weakness;
    std::optional<CharacterStatusEffect> brinkOfDeath;
};

struct TonicRecipientOutcome
{
    TonicRecipientRows                after;
    std::optional<TonicRecipientRows> savedBefore;
};

struct FriendlyStatusEffectOutcome
{
    std::uint32_t                        characterId = 0U;
    CharacterStatusEffect                after;
    std::optional<CharacterStatusEffect> savedBefore;
    bool                                 savedBeforePrepared = false;
    // The recipient's Protect II row, which a Protect use deletes.
    std::optional<CharacterStatusEffect> savedBeforeFamily;
};

struct CleanseStatusBefore
{
    std::uint32_t                        statusId = 0U;
    std::optional<CharacterStatusEffect> savedBefore;
};

struct CleanseRecipientOutcome
{
    std::uint32_t                    characterId = 0U;
    std::vector<CleanseStatusBefore> selected;
    bool                             savedBeforePrepared = false;
};

enum class ResourceMedicinePurpose
{
    Medicated,
    Harmful,
    FriendlyShell,
    Cleanse,
};

struct ResourceMedicineTransaction
{
    ResourceMedicinePurpose                    purpose = ResourceMedicinePurpose::Medicated;
    ResourceMedicineState                      state   = ResourceMedicineState::Pending;
    CharacterCore                              before;
    CharacterCore                              after;
    CharacterStatusEffect                      medicated;
    std::optional<CharacterStatusEffect>       protect;
    std::optional<CharacterStatusEffect>       attribute;
    std::optional<TonicRecipientOutcome>       tonic;
    std::optional<FriendlyStatusEffectOutcome> friendlyStatusEffect;
    std::optional<CleanseRecipientOutcome>     cleanse;
    MedicineStatusRows                         savedStatusBefore;
    MedicineStatusRows                         savedStatusAfter;
    bool                                       savedStatusBeforePrepared = false;
    std::vector<InventoryRawBeforeItem>        rawBefore;
    std::vector<InventoryRawBeforeItem>        rawAfter;
    bool                                       rawBeforePrepared = false;
    bool                                       rawAfterPrepared  = false;
    std::vector<ItemChange>                    changes;
};

struct ResourceMedicineRepositoryResult
{
    InventorySaveResult          resultCode = InventorySaveResult::Unknown;
    CharacterRepositoryError     error      = CharacterRepositoryError::None;
    std::optional<CharacterCore> character;
};

[[nodiscard]] ResourceMedicineRepositoryResult SaveResourceMedicineInventory(ResourceMedicineTransaction& transaction);
[[nodiscard]] ResourceMedicineRepositoryResult ReadResourceMedicineOutcomeFenced(ResourceMedicineTransaction& transaction);

enum class AttributeMedicineExpiryState
{
    Pending,
    Saving,
    Unknown,
    Removed,
    Conflict
};

struct AttributeMedicineExpiryTransaction
{
    std::uint32_t                characterId = 0U;
    CharacterStatusEffect        before;
    AttributeMedicineExpiryState state = AttributeMedicineExpiryState::Pending;
};

struct AttributeMedicineExpiryResult
{
    InventorySaveResult      resultCode = InventorySaveResult::Unknown;
    CharacterRepositoryError error      = CharacterRepositoryError::None;
};

[[nodiscard]] AttributeMedicineExpiryResult SaveAttributeMedicineExpiry(
    AttributeMedicineExpiryTransaction& transaction, std::uint64_t nowMillis);
[[nodiscard]] AttributeMedicineExpiryResult ReadAttributeMedicineExpiryOutcome(
    AttributeMedicineExpiryTransaction& transaction);

} // namespace bahamut::map
