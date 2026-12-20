#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace bahamut::map
{

struct MapSession;
class IMapLuaRuntime;
class QuestEnpcRegistry;
struct QuestEnpcRegistryEntry;

struct LuaCommandQuestSetEnpc
{
    std::uint32_t playerId       = 0;
    std::uint32_t questId        = 0;
    std::uint32_t actorClassId   = 0;
    std::uint8_t  flag           = 0;
    bool          isTalkEnabled  = false;
    bool          isEmoteEnabled = false;
    bool          isPushEnabled  = false;
    // One alias of a shared registry class; empty covers every alias.
    std::string uniqueId;
};

struct LuaCommandQuestUpdateEnpcs
{
    std::uint32_t playerId = 0;
    std::uint32_t questId  = 0;
};

struct LuaCommandQuestOnNotice
{
    std::uint32_t playerId = 0;
    std::uint32_t questId  = 0;
};

// Mirrors queued flag writes for same-batch ENpc derivation.
struct LuaCommandQuestSetFlagMirror
{
    std::uint32_t playerId  = 0;
    std::uint32_t questId   = 0;
    std::uint32_t flagIndex = 0;
    bool          value     = false;
};

// Mirrors queued counter and phase writes for same-batch ENpc derivation.
struct LuaCommandQuestIncCounterMirror
{
    std::uint32_t playerId     = 0;
    std::uint32_t questId      = 0;
    std::uint32_t counterIndex = 0;
    std::int32_t  amount       = 0;
};

// Absolute counter writes need their own mirror: the saved action stores a
// value, not a delta, so it cannot ride the increment mirror.
struct LuaCommandQuestSetCounterMirror
{
    std::uint32_t playerId     = 0;
    std::uint32_t questId      = 0;
    std::uint32_t counterIndex = 0;
    std::uint16_t value        = 0;
};

struct LuaCommandQuestNextPhaseMirror
{
    std::uint32_t playerId = 0;
    std::uint32_t questId  = 0;
    std::uint32_t phase    = 0;
};

using LuaCommand = std::variant<
    LuaCommandQuestSetEnpc,
    LuaCommandQuestUpdateEnpcs,
    LuaCommandQuestOnNotice,
    LuaCommandQuestSetFlagMirror,
    LuaCommandQuestIncCounterMirror,
    LuaCommandQuestSetCounterMirror,
    LuaCommandQuestNextPhaseMirror>;

class LuaCommandQueue
{
public:
    void                                  Push(LuaCommand command);
    [[nodiscard]] std::vector<LuaCommand> Drain();
    [[nodiscard]] bool                    Empty() const;
    [[nodiscard]] std::size_t             Size() const;

private:
    std::vector<LuaCommand> queue;
};

struct LuaCommandApplyContext
{
    MapSession*              session      = nullptr;
    IMapLuaRuntime*          runtime      = nullptr;
    const QuestEnpcRegistry* enpcRegistry = nullptr;
};

void ApplyLuaCommand(LuaCommandApplyContext& context, const LuaCommand& command);

void DrainAndApplyLuaCommands(LuaCommandQueue& queue, LuaCommandApplyContext& context);

// True for commands that re-derive from journal state and therefore must run
// after MapRuntime has applied the dispatch's recorded action batch. The
// mirror and SetEnpc kinds carry their own values or feed a saved action in
// the same batch; QuestOnNotice resumes a coroutine and stays early for that
// reason, not because it carries state. Only QuestUpdateEnpcs defers.
[[nodiscard]] bool IsDeferredLuaCommand(const LuaCommand& command);

// Resolves all live actor ids for a quest ENpc registry entry, falling back
// to the entry's static actor id. A non-empty alias resolves only that unique
// id. Shared by the onStateChange-driven update path
// (ApplyQuestUpdateEnpcsCommand) and quest-completion draining
// (map_runtime_quest.cpp:MapRuntime::ApplyLuaPlayerCompleteQuest). With an
// empty alias, skipAlias drops the aliases another row owns.
[[nodiscard]] std::vector<std::uint32_t> ResolveQuestEnpcActorIds(
    const MapSession&                            session,
    const QuestEnpcRegistryEntry&                entry,
    const IMapLuaRuntime*                        runtime,
    std::string_view                             alias     = {},
    const std::function<bool(std::string_view)>& skipAlias = {});

// True when the alias is empty or names the entry's unique id or one of its alternates.
[[nodiscard]] bool QuestEnpcEntryHasAlias(const QuestEnpcRegistryEntry& entry, std::string_view alias);

} // namespace bahamut::map
