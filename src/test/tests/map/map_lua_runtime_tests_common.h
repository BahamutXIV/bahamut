#pragma once

// Fixtures and helpers shared by two or more map_lua_runtime test domains.
// A helper used by a single domain stays private to that domain's
// translation unit; anything here carries external linkage so the split
// sources share one definition instead of duplicating internal-linkage
// copies.

#include <algorithm>
#include <array>
#include <concurrentqueue.h>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "actor/script/script_actor_lookup.h"
#include "actor/static_actors.h"
#include "actor/system_actor_spawn.h"
#include "lua/lua_host_runtime.h"

#include "director/mob_spawn_points.h"
#include "fixtures/log_capture.h"
#include "guildleve_journal.h"
#include "harness/character_interface_database.h"
#include "harness/event_packet_harness.h"
#include "harness/lua_content_behavior_harness.h"
#include "harness/packet_opcode.h"
#include "harness/payload_read.h"
#include "inventory/item_package.h"
#include "inventory/item_persistence.h"
#include "ipc.h"
#include "ipc_client.h"
#include "log/log.h"
#include "log/logging_settings.h"
#include "lua/lua_handle_resolver.h"
#include "lua/lua_host.h"
#include "map/map_diagnostics.h"
#include "map_runtime.h"
#include "parameter_data.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/c2s/0x00cd_set_target.h"
#include "protocol/game/c2s/0x012e_event_update.h"
#include "protocol/game/s2c/0x00e1_unknown_0xe1.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/game_message_variants.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "quest_journal.h"
#include "session_lifecycle.h"
#include "zmq/channel.h"

namespace bahamut::test::map_lua_runtime
{

// The database fixture dependency chain reaches <windows.h>; its SendMessage
// macro would mangle MapLuaRuntimeActionKind::SendMessage.
#ifdef SendMessage
#undef SendMessage
#endif

using bahamut::db::testing::ParamAs;

bahamut::map::MapRuntimeResult ProcessClientSubPacket(
    bahamut::map::MapRuntime&           runtime,
    const bahamut::protocol::SubPacket& subPacket);

bool NearlyEqual(double left, double right);

// The modifier total the status's gain hook recorded for the holder; zero
// when the status has no record.
inline std::int64_t RecordedStatusModifierTotal(const bahamut::map::MapSession& session, const std::uint32_t rawStatusId)
{
    std::int64_t total = 0;
    if (const auto found = session.statusModifierRecords.find(rawStatusId); found != session.statusModifierRecords.end())
    {
        for (const auto& delta : found->second.deltas)
        {
            total += delta.value;
        }
    }
    return total;
}

std::filesystem::path ScriptsRoot();

const bahamut::map::MobSpawnPoints& ProductionMobSpawnPoints();

std::filesystem::path PreloadFixtureRoot();

std::filesystem::path CommandScriptsRoot();

struct SingleCommandRuntimeBuilder
{
    // Member order preserves the locals' lifetime order. BuildRuntime stays separate
    // so callers assert the build result before constructing the runtime.
    bahamut::lua::LuaHost                             host;
    const std::uint32_t                               commandActorId;
    const std::vector<bahamut::map::StaticActorEntry> staticActorEntries;
    bahamut::map::StaticActorsBuildResult             staticActors;

    SingleCommandRuntimeBuilder(std::filesystem::path scriptsRoot, std::uint32_t actorId, const char* commandName);
    bahamut::map::LuaHostMapRuntime BuildRuntime();
};

const std::vector<bahamut::map::MapLuaStaticActorEntry>& ProjectStaticActors();

using bahamut::tests::harness::BuildEventStartPacket;
using bahamut::tests::harness::BuildEventUpdatePacket;

void AppendLuaNumber(std::vector<std::uint8_t>& bytes, std::int32_t value);

void AppendLuaBoolean(std::vector<std::uint8_t>& bytes, bool value);

void AppendLuaUInt32(std::vector<std::uint8_t>& bytes, std::uint32_t value);

void AppendLuaStringParam(std::vector<std::uint8_t>& bytes, std::string_view value);

void AppendLuaNil(std::vector<std::uint8_t>& bytes);

void AppendLuaEnd(std::vector<std::uint8_t>& bytes);

using bahamut::tests::harness::EmoteStandardCommandTail;
using bahamut::tests::harness::LuaNumberTail;

using ::HasOpcode;

[[nodiscard]] bool PayloadContainsString(
    const bahamut::protocol::SubPacket& packet,
    std::string_view                    value);

using ::ReadUInt16At;
using ::ReadUInt32At;

std::uint8_t ReadUInt8At(const std::vector<std::uint8_t>& payload, std::size_t offset);

std::uint64_t ReadUInt64At(const std::vector<std::uint8_t>& payload, std::size_t offset);

float ReadFloat32At(const std::vector<std::uint8_t>& payload, std::size_t offset);

[[nodiscard]] bool ContainsRunEventFunction(
    const bahamut::map::MapRuntimeResult& result,
    std::string_view                      functionName);

[[nodiscard]] bool ContainsOpcode(
    const bahamut::map::MapRuntimeResult& result,
    bahamut::protocol::MapServerOpcode    opcode);

[[nodiscard]] bool ContainsOpcodeWithString(
    const bahamut::map::MapRuntimeResult& result,
    bahamut::protocol::MapServerOpcode    opcode,
    std::string_view                      value);

std::vector<bahamut::lua::LuaCallbackArgument> ToLuaCallbackArguments(
    const std::vector<bahamut::map::MapLuaRuntimeActionArgument>& arguments);

std::filesystem::path ShopSalesmanScriptsRoot();

std::filesystem::path ProjectScriptsRoot();

void                     EnsureLoadedItemPackages(bahamut::map::CharacterCore& character);
bahamut::map::MapSession MakeSession();

bahamut::map::ZoneRegistry MakeZoneRegistry();

struct PreChangeItemInfo
{
    std::uint32_t                        characterId = 0;
    std::uint16_t                        packageId   = 0;
    std::uint16_t                        slot        = 0;
    bahamut::map::CharacterInventoryItem item;
};

std::optional<PreChangeItemInfo> FindServerItemInfo(
    std::initializer_list<const bahamut::map::CharacterCore*> characters,
    std::uint64_t                                             serverItemId);

struct RecordedInventoryOperation
{
    bahamut::map::ItemChangeKind         kind        = bahamut::map::ItemChangeKind::AddItem;
    std::uint32_t                        characterId = 0;
    std::uint16_t                        packageId   = 0;
    std::uint16_t                        slot        = 0;
    bahamut::map::CharacterInventoryItem item;
};

std::vector<RecordedInventoryOperation> RecordedInventoryOperations(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface,
    std::initializer_list<const bahamut::map::CharacterCore*>  preMutationCharacters);

bahamut::map::CharacterInventoryItem MakeInventoryItem(
    std::uint64_t serverItemId,
    std::uint32_t itemId,
    std::uint32_t quantity,
    std::uint8_t  quality = 1);

bahamut::map::MapSession MakeShopSalesmanSession(
    std::uint32_t gilQuantity,
    bool          includeSellItem);

bahamut::map::MapLuaStaticActorEntry MakeShopSalesmanActor(std::uint32_t actorId);

bahamut::map::MapLuaRuntimeActionArgument LuaRuntimeNumber(double value);

bahamut::map::MapTradeTransactionState MakeTradeTransaction();

} // namespace bahamut::test::map_lua_runtime
