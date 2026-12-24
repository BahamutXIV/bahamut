#pragma once

#include <compare>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

enum class QuestFlagGraphic : std::uint8_t
{
    None  = 0,
    Map   = 1,
    Plate = 2,
    // Wire value 3 draws a push trigger's "!" but hides a Populace talk
    // actor, so talk rows take Map. Exits without an icon take None.
    Hide = 3
};

[[nodiscard]] QuestFlagGraphic QuestFlagGraphicFromByte(std::uint8_t value);

struct QuestEnpc
{
    std::uint32_t actorClassId   = 0;
    std::uint8_t  questFlagType  = 0;
    bool          isSpawned      = false;
    bool          isTalkEnabled  = false;
    bool          isEmoteEnabled = false;
    bool          isPushEnabled  = false;
    // Names one alias of a shared registry class; empty covers every alias.
    std::string uniqueId;

    [[nodiscard]] bool IsChanged(const QuestEnpc& other) const;
};

struct QuestEnpcKey
{
    std::uint32_t actorClassId = 0;
    std::string   uniqueId;

    auto operator<=>(const QuestEnpcKey&) const = default;
};

[[nodiscard]] QuestEnpcKey KeyOf(const QuestEnpc& enpc);

enum class AddEnpcOutcomeKind : std::uint8_t
{
    Unchanged,
    Updated,
    New
};

struct AddEnpcOutcome
{
    AddEnpcOutcomeKind kind = AddEnpcOutcomeKind::Unchanged;
    QuestEnpc          snapshot{};
};

class QuestState
{
public:
    AddEnpcOutcome                 AddEnpc(const QuestEnpc& enpc);
    [[nodiscard]] const QuestEnpc* GetEnpc(std::uint32_t actorClassId, std::string_view uniqueId = {}) const;
    [[nodiscard]] bool             HasEnpc(std::uint32_t actorClassId, std::string_view uniqueId = {}) const;
    // The row that projects onto one live actor: its alias row, else the class-wide row.
    [[nodiscard]] const QuestEnpc* FindEnpcForActor(std::uint32_t actorClassId, std::string_view actorUniqueId) const;

    void                                 BeginSequenceSwap();
    [[nodiscard]] std::vector<QuestEnpc> DrainStaleEnpcs();

    void               MarkRecentlyPushed(std::uint32_t actorClassId, std::string_view uniqueId = {});
    [[nodiscard]] bool WasRecentlyPushed(std::uint32_t actorClassId, std::string_view uniqueId = {}) const;

    [[nodiscard]] bool Dirty() const
    {
        return dirty;
    }

    void MarkDirty()
    {
        dirty = true;
    }

    void ClearDirty()
    {
        dirty = false;
    }

    [[nodiscard]] const std::map<QuestEnpcKey, QuestEnpc>& Current() const
    {
        return current;
    }

    [[nodiscard]] const std::map<QuestEnpcKey, QuestEnpc>& Old() const
    {
        return old;
    }

private:
    std::map<QuestEnpcKey, QuestEnpc> current;
    std::map<QuestEnpcKey, QuestEnpc> old;
    std::set<QuestEnpcKey>            recentlyPushed;
    bool                              dirty = false;
};

struct Quest
{
    std::uint32_t actorId = 0;
    std::uint32_t questId = 0;
    std::string   name;
    std::uint32_t sequence = 0;
    QuestState    state{};
};

inline constexpr std::uint32_t kQuestActorIdPrefix = 0xA0F00000U;
inline constexpr std::uint32_t kQuestIdMask        = 0x000FFFFFU;
// Matches the 16 questScenario entries of the client journal.
inline constexpr std::uint16_t kScenarioQuestSlotCount = 16;

[[nodiscard]] std::uint32_t QuestActorIdFromId(std::uint32_t questId);
[[nodiscard]] std::uint32_t QuestIdFromActorId(std::uint32_t actorId);

} // namespace bahamut::map
