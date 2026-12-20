#include "static_actors.h"

#include "json.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{
namespace
{

inline constexpr std::size_t  kEncodedStaticActorHeaderSize = 13;
inline constexpr std::uint8_t kEncodedStaticActorXorKey     = 0x73;

[[nodiscard]] StaticActorsBuildResult makeError(
    StaticActorsError error,
    std::uint32_t     actorId    = 0,
    std::string       actorName  = {},
    std::string       recordPath = {})
{
    StaticActorsBuildResult result;
    result.error      = error;
    result.actorId    = actorId;
    result.actorName  = std::move(actorName);
    result.recordPath = std::move(recordPath);
    return result;
}

[[nodiscard]] std::optional<StaticActorKind> kindFromActorType(
    std::string_view actorType)
{
    if (actorType == "Command")
    {
        return StaticActorKind::Command;
    }

    if (actorType == "Quest")
    {
        return StaticActorKind::Quest;
    }

    if (actorType == "Judge")
    {
        return StaticActorKind::Judge;
    }

    return std::nullopt;
}

[[nodiscard]] std::optional<StaticActorEntry> buildEntryFromRecord(
    const StaticActorRecord& record)
{
    const std::string_view path = record.path;
    if (path.empty() || path[0] != '/')
    {
        return std::nullopt;
    }

    const std::size_t typeStart = 1;
    const std::size_t typeEnd   = path.find('/', typeStart);
    const std::size_t nameStart = path.find_last_of('/');
    if (typeEnd == std::string_view::npos || nameStart == std::string_view::npos || typeEnd == typeStart || nameStart + 1 >= path.size())
    {
        return std::nullopt;
    }

    std::optional<StaticActorKind> kind =
        kindFromActorType(path.substr(typeStart, typeEnd - typeStart));
    if (!kind.has_value())
    {
        return StaticActorEntry{};
    }

    StaticActorEntry entry;
    entry.actorId   = record.rawActorId | kStaticActorIdBase;
    entry.actorName = std::string(path.substr(nameStart + 1));
    entry.kind      = *kind;
    return entry;
}

[[nodiscard]] bool hasEncodedStaticActorHeader(std::span<const std::uint8_t> bytes)
{
    return bytes.size() >= 4 && bytes[0] == 's' && bytes[1] == 'a' && bytes[2] == 'n' && bytes[3] == 'e';
}

[[nodiscard]] std::optional<std::uint32_t> readBigEndianUInt32(
    std::span<const std::uint8_t> bytes,
    std::size_t                   offset)
{
    if (offset > bytes.size() || bytes.size() - offset < sizeof(std::uint32_t))
    {
        return std::nullopt;
    }

    return (static_cast<std::uint32_t>(bytes[offset]) << 24) | (static_cast<std::uint32_t>(bytes[offset + 1]) << 16) | (static_cast<std::uint32_t>(bytes[offset + 2]) << 8) | static_cast<std::uint32_t>(bytes[offset + 3]);
}

[[nodiscard]] std::string makePathString(
    std::span<const std::uint8_t> bytes,
    std::size_t                   start,
    std::size_t                   end)
{
    std::string path;
    path.reserve(end - start);
    for (std::size_t index = start; index < end; ++index)
    {
        path.push_back(static_cast<char>(bytes[index]));
    }

    return path;
}

[[nodiscard]] StaticActorsBuildResult buildFromDecodedBytes(
    std::span<const std::uint8_t> bytes)
{
    std::vector<StaticActorRecord> records;
    std::size_t                    offset = 0;

    while (offset < bytes.size())
    {
        const std::optional<std::uint32_t> rawActorId = readBigEndianUInt32(bytes, offset);
        if (!rawActorId.has_value())
        {
            return makeError(StaticActorsError::TruncatedRecord);
        }
        offset += sizeof(std::uint32_t);

        const std::size_t pathStart = offset;
        while (offset < bytes.size() && bytes[offset] != 0)
        {
            ++offset;
        }

        if (offset == bytes.size())
        {
            return makeError(
                StaticActorsError::UnterminatedRecordPath,
                *rawActorId | kStaticActorIdBase,
                {},
                makePathString(bytes, pathStart, bytes.size()));
        }

        records.push_back({ *rawActorId,
                            makePathString(bytes, pathStart, offset) });
        ++offset;
    }

    return BuildStaticActorsFromRecords(records);
}

} // namespace

StaticActors::StaticActors(std::vector<StaticActorEntry> entries)
: entries_(std::move(entries))
{
}

std::span<const StaticActorEntry> StaticActors::Entries() const
{
    return std::span<const StaticActorEntry>(entries_.data(), entries_.size());
}

const StaticActorEntry* StaticActors::FindById(std::uint32_t actorId) const
{
    const auto found = std::find_if(
        entries_.begin(),
        entries_.end(),
        [actorId](const StaticActorEntry& entry)
        {
            return entry.actorId == actorId;
        });

    return found == entries_.end() ? nullptr : &*found;
}

const StaticActorEntry* StaticActors::FindByName(
    std::string_view actorName) const
{
    const auto found = std::find_if(
        entries_.begin(),
        entries_.end(),
        [actorName](const StaticActorEntry& entry)
        {
            return std::string_view(entry.actorName) == actorName;
        });

    return found == entries_.end() ? nullptr : &*found;
}

bool StaticActorsBuildResult::Succeeded() const
{
    return error == StaticActorsError::None;
}

StaticActorsBuildResult BuildStaticActors(
    std::span<const StaticActorEntry> entries)
{
    std::set<std::uint32_t>       actorIds;
    std::vector<StaticActorEntry> validatedEntries;
    validatedEntries.reserve(entries.size());

    for (const StaticActorEntry& entry : entries)
    {
        if (entry.actorId == 0)
        {
            return makeError(
                StaticActorsError::InvalidActorId,
                entry.actorId,
                entry.actorName);
        }

        if (entry.actorName.empty())
        {
            return makeError(
                StaticActorsError::EmptyActorName,
                entry.actorId,
                entry.actorName);
        }

        if (!actorIds.insert(entry.actorId).second)
        {
            return makeError(
                StaticActorsError::DuplicateActorId,
                entry.actorId,
                entry.actorName);
        }

        validatedEntries.push_back(entry);
    }

    StaticActorsBuildResult result;
    result.actors = StaticActors(std::move(validatedEntries));
    return result;
}

StaticActorsBuildResult BuildStaticActorsFromRecords(
    std::span<const StaticActorRecord> records)
{
    std::vector<StaticActorEntry> entries;
    entries.reserve(records.size());

    for (const StaticActorRecord& record : records)
    {
        std::optional<StaticActorEntry> entry = buildEntryFromRecord(record);
        if (!entry.has_value())
        {
            return makeError(
                StaticActorsError::InvalidRecordPath,
                record.rawActorId | kStaticActorIdBase,
                {},
                record.path);
        }

        if (entry->actorId == 0)
        {
            continue;
        }

        entries.push_back(std::move(*entry));
    }

    return BuildStaticActors(entries);
}

StaticActorsBuildResult BuildStaticActorsFromBytes(
    std::span<const std::uint8_t> bytes)
{
    if (!hasEncodedStaticActorHeader(bytes))
    {
        return buildFromDecodedBytes(bytes);
    }

    if (bytes.size() < kEncodedStaticActorHeaderSize)
    {
        return makeError(StaticActorsError::InvalidEncodedData);
    }

    std::vector<std::uint8_t> decodedBytes;
    decodedBytes.reserve(bytes.size() - kEncodedStaticActorHeaderSize);
    for (std::size_t index = kEncodedStaticActorHeaderSize; index < bytes.size(); ++index)
    {
        decodedBytes.push_back(bytes[index] ^ kEncodedStaticActorXorKey);
    }

    return buildFromDecodedBytes(decodedBytes);
}

StaticActorsBuildResult LoadStaticActorsFile(
    const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        return makeError(
            StaticActorsError::FileReadFailed,
            0,
            {},
            path.string());
    }

    std::vector<std::uint8_t> bytes;
    char                      value = 0;
    while (file.get(value))
    {
        bytes.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(value)));
    }

    if (!file.eof())
    {
        return makeError(
            StaticActorsError::FileReadFailed,
            0,
            {},
            path.string());
    }

    return BuildStaticActorsFromBytes(bytes);
}

StaticActorsBuildResult LoadStaticActorsManifest(
    const std::filesystem::path& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        return makeError(StaticActorsError::FileReadFailed, 0, {}, path.string());
    }

    common::Json manifest;
    try
    {
        file >> manifest;
    }
    catch (const common::Json::exception&)
    {
        return makeError(StaticActorsError::InvalidManifest, 0, {}, path.string());
    }

    if (!manifest.is_object() || !manifest.contains("records") || !manifest["records"].is_array())
    {
        return makeError(StaticActorsError::InvalidManifest, 0, {}, path.string());
    }

    const common::Json& recordsJson = manifest["records"];
    if (recordsJson.empty())
    {
        return makeError(StaticActorsError::InvalidManifest, 0, {}, path.string());
    }

    if (!manifest.contains("recordCount") || !manifest["recordCount"].is_number_unsigned() ||
        manifest["recordCount"].get<std::size_t>() != recordsJson.size())
    {
        return makeError(StaticActorsError::InvalidManifest, 0, {}, path.string());
    }

    std::vector<StaticActorRecord> records;
    records.reserve(recordsJson.size());
    for (const common::Json& recordJson : recordsJson)
    {
        if (!recordJson.is_object() || !recordJson.contains("id") || !recordJson.contains("classPath") || !recordJson["id"].is_number_unsigned() || !recordJson["classPath"].is_string())
        {
            return makeError(StaticActorsError::InvalidManifest, 0, {}, path.string());
        }

        records.push_back({ recordJson["id"].get<std::uint32_t>(),
                            recordJson["classPath"].get<std::string>() });
    }

    return BuildStaticActorsFromRecords(records);
}

std::filesystem::path ResolveDefaultStaticActorsManifestPath(
    const std::filesystem::path& searchStart)
{
    std::filesystem::path current = searchStart;
    for (int depth = 0; depth < 6; ++depth)
    {
        std::filesystem::path candidate =
            current / "data" / "staticactor_class_paths.json";
        std::error_code errorCode;
        if (std::filesystem::is_regular_file(candidate, errorCode))
        {
            return candidate;
        }

        if (!current.has_parent_path() || current.parent_path() == current)
        {
            break;
        }

        current = current.parent_path();
    }

    return searchStart / "data" / "staticactor_class_paths.json";
}

std::filesystem::path ResolveDefaultStaticActorsManifestPath()
{
    return ResolveDefaultStaticActorsManifestPath(std::filesystem::current_path());
}

std::string BuildCommandActorScriptPath(std::string_view actorName)
{
    return "commands/client/" + std::string(actorName);
}

std::vector<MapLuaStaticActorEntry> BuildMapLuaStaticActorEntries(
    const StaticActors& catalog)
{
    std::vector<MapLuaStaticActorEntry> luaEntries;
    luaEntries.reserve(catalog.Entries().size());

    for (const StaticActorEntry& entry : catalog.Entries())
    {
        MapLuaStaticActorEntry luaEntry;
        luaEntry.actorId   = entry.actorId;
        luaEntry.actorName = entry.actorName;
        luaEntry.isCommand = entry.kind == StaticActorKind::Command;
        luaEntry.isQuest   = entry.kind == StaticActorKind::Quest;
        if (luaEntry.isCommand)
        {
            luaEntry.classPath = BuildCommandActorScriptPath(entry.actorName);
            luaEntry.className = entry.actorName;
        }
        luaEntries.push_back(std::move(luaEntry));
    }

    return luaEntries;
}

} // namespace bahamut::map
