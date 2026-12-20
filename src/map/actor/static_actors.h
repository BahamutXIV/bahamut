#pragma once

#include "lua/map_lua_static_actor.h"

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::uint32_t kStaticActorIdBase = 0xA0F00000;

enum class StaticActorKind
{
    Unknown,
    Command,
    Quest,
    Judge
};

enum class StaticActorsError
{
    None,
    InvalidActorId,
    EmptyActorName,
    DuplicateActorId,
    InvalidRecordPath,
    InvalidEncodedData,
    TruncatedRecord,
    UnterminatedRecordPath,
    FileReadFailed,
    InvalidManifest
};

struct StaticActorEntry
{
    std::uint32_t   actorId = 0;
    std::string     actorName;
    StaticActorKind kind = StaticActorKind::Unknown;
};

struct StaticActorRecord
{
    std::uint32_t rawActorId = 0;
    std::string   path;
};

struct StaticActorsBuildResult;

class StaticActors
{
public:
    StaticActors() = default;

    [[nodiscard]] std::span<const StaticActorEntry> Entries() const;
    [[nodiscard]] const StaticActorEntry*           FindById(std::uint32_t actorId) const;
    [[nodiscard]] const StaticActorEntry*           FindByName(std::string_view actorName) const;

private:
    explicit StaticActors(std::vector<StaticActorEntry> entries);

    std::vector<StaticActorEntry> entries_;

    friend StaticActorsBuildResult BuildStaticActors(
        std::span<const StaticActorEntry> entries);
};

struct StaticActorsBuildResult
{
    StaticActorsError error   = StaticActorsError::None;
    std::uint32_t     actorId = 0;
    std::string       actorName;
    std::string       recordPath;
    StaticActors      actors;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] StaticActorsBuildResult BuildStaticActors(
    std::span<const StaticActorEntry> entries);

[[nodiscard]] StaticActorsBuildResult BuildStaticActorsFromRecords(
    std::span<const StaticActorRecord> records);

[[nodiscard]] StaticActorsBuildResult BuildStaticActorsFromBytes(
    std::span<const std::uint8_t> bytes);

[[nodiscard]] StaticActorsBuildResult LoadStaticActorsFile(
    const std::filesystem::path& path);

[[nodiscard]] StaticActorsBuildResult LoadStaticActorsManifest(
    const std::filesystem::path& path);

[[nodiscard]] std::filesystem::path ResolveDefaultStaticActorsManifestPath(
    const std::filesystem::path& searchStart);

[[nodiscard]] std::filesystem::path ResolveDefaultStaticActorsManifestPath();

// Client command classes use scripts/commands/client; typed action leaves are separate.
[[nodiscard]] std::string BuildCommandActorScriptPath(std::string_view actorName);

[[nodiscard]] std::vector<MapLuaStaticActorEntry> BuildMapLuaStaticActorEntries(
    const StaticActors& catalog);

} // namespace bahamut::map
