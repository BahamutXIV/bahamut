#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "actor/static_actors.h"
#include "harness/require.h"
#include "json.h"

namespace
{

void AppendStaticActorByteRecord(
    std::vector<std::uint8_t>& bytes,
    std::uint32_t              rawActorId,
    std::string_view           path)
{
    bytes.push_back(static_cast<std::uint8_t>((rawActorId >> 24) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((rawActorId >> 16) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((rawActorId >> 8) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>(rawActorId & 0xFF));

    for (char value : path)
    {
        bytes.push_back(static_cast<std::uint8_t>(value));
    }

    bytes.push_back(0);
}

std::vector<std::uint8_t> EncodeStaticActorBytes(
    std::span<const std::uint8_t> decodedBytes)
{
    std::vector<std::uint8_t> bytes = {
        's',
        'a',
        'n',
        'e',
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0,
        0
    };

    for (std::uint8_t value : decodedBytes)
    {
        bytes.push_back(value ^ 0x73);
    }

    return bytes;
}

std::filesystem::path MakeStaticActorsTestRoot()
{
    std::filesystem::path root =
        std::filesystem::temp_directory_path() / "bahamutxiv-static-actor-catalog-tests";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    return root;
}

void WriteBinaryFile(
    const std::filesystem::path&  path,
    std::span<const std::uint8_t> bytes)
{
    std::ofstream file(path, std::ios::binary);
    for (std::uint8_t value : bytes)
    {
        file.put(static_cast<char>(value));
    }
}

TEST_CASE("Static actors build lookups and Lua entries", "[map][static-actors]")
{
    const std::vector<bahamut::map::StaticActorEntry> entries = {
        { 0xA0F00010, "DftFst", bahamut::map::StaticActorKind::Command },
        { 0xA0F00020, "Etc3g0", bahamut::map::StaticActorKind::Quest }
    };

    bahamut::map::StaticActorsBuildResult result =
        bahamut::map::BuildStaticActors(entries);
    BAHAMUT_REQUIRE(result.Succeeded(), "static actor catalog should build");
    BAHAMUT_REQUIRE(result.actors.Entries().size() == 2, "static actor catalog should preserve entry count");

    const bahamut::map::StaticActorEntry* byId =
        result.actors.FindById(0xA0F00020);
    const bahamut::map::StaticActorEntry* byName =
        result.actors.FindByName("DftFst");
    const std::vector<bahamut::map::MapLuaStaticActorEntry> luaEntries =
        bahamut::map::BuildMapLuaStaticActorEntries(result.actors);

    BAHAMUT_REQUIRE(byId != nullptr, "static actor catalog should find by id");
    BAHAMUT_REQUIRE((byId != nullptr && byId->actorName == "Etc3g0"), "static actor id lookup should return expected actor");
    BAHAMUT_REQUIRE(byName != nullptr, "static actor catalog should find by name");
    BAHAMUT_REQUIRE((byName != nullptr && byName->actorId == 0xA0F00010), "static actor name lookup should return expected id");
    BAHAMUT_REQUIRE(result.actors.FindById(0xA0F09999) == nullptr, "static actor catalog should return null for missing id");
    BAHAMUT_REQUIRE(result.actors.FindByName("MissingActor") == nullptr, "static actor catalog should return null for missing name");
    BAHAMUT_REQUIRE(luaEntries.size() == 2, "Lua actor entries should preserve count");
    BAHAMUT_REQUIRE(luaEntries[1].actorId == 0xA0F00020, "Lua actor entries should preserve actor ids");
    BAHAMUT_REQUIRE(luaEntries[1].actorName == "Etc3g0", "Lua actor entries should preserve actor names");
    BAHAMUT_REQUIRE(luaEntries[0].isCommand, "Lua command actor entries should preserve command kind");
    BAHAMUT_REQUIRE(luaEntries[0].classPath == "commands/client/DftFst", "Lua command actor entries should expose command script path");
    BAHAMUT_REQUIRE(luaEntries[0].className == "DftFst", "Lua command actor entries should expose command class name");
}

TEST_CASE("Command actor script path uses client classes", "[map][static-actors]")
{
    BAHAMUT_REQUIRE(bahamut::map::BuildCommandActorScriptPath("Ability") == "commands/client/Ability", "battle class fallbacks should resolve under scripts/commands/client/");
    BAHAMUT_REQUIRE(bahamut::map::BuildCommandActorScriptPath("SongMagic") == "commands/client/SongMagic", "every command class should resolve under scripts/commands/client/");
    BAHAMUT_REQUIRE(bahamut::map::BuildCommandActorScriptPath("ActivateCommand") == "commands/client/ActivateCommand", "non-dispatcher command actors should resolve under scripts/commands/client/");
}

TEST_CASE("Static actors normalize records", "[map][static-actors]")
{
    const std::vector<bahamut::map::StaticActorRecord> records = {
        { 0x000055F7, "/Command/PlaceDrivenCommand" },
        { 0x00000050, "/Quest/etc/Etc3g0" },
        { 0x00001234, "/Judge/WilJudge" }
    };

    bahamut::map::StaticActorsBuildResult result =
        bahamut::map::BuildStaticActorsFromRecords(records);
    BAHAMUT_REQUIRE(result.Succeeded(), "static actor records should build");
    BAHAMUT_REQUIRE(result.actors.Entries().size() == 3, "static actor records should preserve supported records");

    const bahamut::map::StaticActorEntry* command =
        result.actors.FindById(bahamut::map::kStaticActorIdBase | 0x000055F7);
    const bahamut::map::StaticActorEntry* quest =
        result.actors.FindByName("Etc3g0");

    BAHAMUT_REQUIRE(command != nullptr, "record catalog should find normalized command id");
    BAHAMUT_REQUIRE((command != nullptr && command->actorName == "PlaceDrivenCommand"), "record catalog should keep the last path segment as actor name");
    BAHAMUT_REQUIRE((command != nullptr && command->kind == bahamut::map::StaticActorKind::Command), "record catalog should classify command records");
    BAHAMUT_REQUIRE(quest != nullptr, "record catalog should find quest actor by name");
    BAHAMUT_REQUIRE((quest != nullptr && quest->actorId == (bahamut::map::kStaticActorIdBase | 0x00000050)), "record catalog should OR raw ids with the static actor base");
    BAHAMUT_REQUIRE((quest != nullptr && quest->kind == bahamut::map::StaticActorKind::Quest), "record catalog should classify quest records");
}

TEST_CASE("Static actors parse bytes", "[map][static-actors]")
{
    std::vector<std::uint8_t> bytes;
    AppendStaticActorByteRecord(bytes, 0x000055F7, "/Command/PlaceDrivenCommand");
    AppendStaticActorByteRecord(bytes, 0x00000050, "/Quest/etc/Etc3g0");

    bahamut::map::StaticActorsBuildResult result =
        bahamut::map::BuildStaticActorsFromBytes(bytes);
    BAHAMUT_REQUIRE(result.Succeeded(), "static actor bytes should build");
    BAHAMUT_REQUIRE(result.actors.Entries().size() == 2, "static actor bytes should preserve supported records");

    const bahamut::map::StaticActorEntry* command =
        result.actors.FindByName("PlaceDrivenCommand");
    const bahamut::map::StaticActorEntry* quest =
        result.actors.FindById(bahamut::map::kStaticActorIdBase | 0x00000050);

    BAHAMUT_REQUIRE(command != nullptr, "byte catalog should find command actor");
    BAHAMUT_REQUIRE((command != nullptr && command->actorId == (bahamut::map::kStaticActorIdBase | 0x000055F7)), "byte catalog should read big-endian raw ids");
    BAHAMUT_REQUIRE(quest != nullptr, "byte catalog should find quest actor");
    BAHAMUT_REQUIRE((quest != nullptr && quest->actorName == "Etc3g0"), "byte catalog should read null-terminated paths");
}

TEST_CASE("Static actors parse encoded bytes", "[map][static-actors]")
{
    std::vector<std::uint8_t> decodedBytes;
    AppendStaticActorByteRecord(decodedBytes, 0x00001234, "/Judge/WilJudge");
    const std::vector<std::uint8_t> bytes = EncodeStaticActorBytes(decodedBytes);

    bahamut::map::StaticActorsBuildResult result =
        bahamut::map::BuildStaticActorsFromBytes(bytes);
    BAHAMUT_REQUIRE(result.Succeeded(), "encoded static actor bytes should build");

    const bahamut::map::StaticActorEntry* judge =
        result.actors.FindByName("WilJudge");

    BAHAMUT_REQUIRE(judge != nullptr, "encoded catalog should find judge actor");
    BAHAMUT_REQUIRE((judge != nullptr && judge->actorId == (bahamut::map::kStaticActorIdBase | 0x00001234)), "encoded catalog should decrypt bytes after the header");
    BAHAMUT_REQUIRE((judge != nullptr && judge->kind == bahamut::map::StaticActorKind::Judge), "encoded catalog should classify decrypted records");
}

TEST_CASE("Static actors load from a file", "[map][static-actors]")
{
    const std::filesystem::path root        = MakeStaticActorsTestRoot();
    const std::filesystem::path catalogPath = root / "staticactors.bin";
    std::vector<std::uint8_t>   bytes;
    AppendStaticActorByteRecord(bytes, 0x000055F7, "/Command/PlaceDrivenCommand");
    WriteBinaryFile(catalogPath, bytes);

    bahamut::map::StaticActorsBuildResult result =
        bahamut::map::LoadStaticActorsFile(catalogPath);
    std::filesystem::remove_all(root);

    BAHAMUT_REQUIRE(result.Succeeded(), "static actor catalog file should load");

    const bahamut::map::StaticActorEntry* command =
        result.actors.FindByName("PlaceDrivenCommand");

    BAHAMUT_REQUIRE(command != nullptr, "static actor catalog file should expose actor");
    BAHAMUT_REQUIRE((command != nullptr && command->actorId == (bahamut::map::kStaticActorIdBase | 0x000055F7)), "static actor catalog file should parse bytes through the byte loader");
}

TEST_CASE("Static actors report a missing file", "[map][static-actors]")
{
    const std::filesystem::path root        = MakeStaticActorsTestRoot();
    const std::filesystem::path catalogPath = root / "missing-staticactors.bin";

    bahamut::map::StaticActorsBuildResult result =
        bahamut::map::LoadStaticActorsFile(catalogPath);
    std::filesystem::remove_all(root);

    BAHAMUT_REQUIRE(!result.Succeeded(), "missing static actor catalog files should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::StaticActorsError::FileReadFailed, "missing static actor catalog files should report file read failure");
    BAHAMUT_REQUIRE(!result.recordPath.empty(), "missing static actor catalog files should report the attempted path");
}

TEST_CASE("Static actors skip unsupported record types", "[map][static-actors]")
{
    const std::vector<bahamut::map::StaticActorRecord> records = {
        { 0x00000010, "/Status/StatusEffect" },
        { 0x00000011, "/Unknown/DebugActor" },
        { 0x00000012, "/Command/DftFst" }
    };

    bahamut::map::StaticActorsBuildResult result =
        bahamut::map::BuildStaticActorsFromRecords(records);

    BAHAMUT_REQUIRE(result.Succeeded(), "unsupported static actor records should not fail");
    BAHAMUT_REQUIRE(result.actors.Entries().size() == 1, "unsupported static actor records should be skipped");
    BAHAMUT_REQUIRE(result.actors.FindByName("DftFst") != nullptr, "supported static actor records should remain");
}

TEST_CASE("Static actors reject invalid records", "[map][static-actors]")
{
    const std::vector<bahamut::map::StaticActorRecord> records = {
        { 0x00000010, "Command/DftFst" }
    };

    bahamut::map::StaticActorsBuildResult result =
        bahamut::map::BuildStaticActorsFromRecords(records);

    BAHAMUT_REQUIRE(!result.Succeeded(), "invalid static actor records should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::StaticActorsError::InvalidRecordPath, "invalid static actor records should report invalid path");
    BAHAMUT_REQUIRE(result.recordPath == "Command/DftFst", "invalid static actor records should report the bad path");
}

TEST_CASE("Static actors reject invalid byte records", "[map][static-actors]")
{
    const std::vector<std::uint8_t> truncatedId      = { 0, 0, 0 };
    std::vector<std::uint8_t>       unterminatedPath = { 0, 0, 0, 0x10 };
    for (char value : std::string_view("/Command/DftFst"))
    {
        unterminatedPath.push_back(static_cast<std::uint8_t>(value));
    }
    const std::vector<std::uint8_t> shortEncodedHeader = { 's', 'a', 'n', 'e', 0 };

    bahamut::map::StaticActorsBuildResult idResult =
        bahamut::map::BuildStaticActorsFromBytes(truncatedId);
    bahamut::map::StaticActorsBuildResult pathResult =
        bahamut::map::BuildStaticActorsFromBytes(unterminatedPath);
    bahamut::map::StaticActorsBuildResult encodedResult =
        bahamut::map::BuildStaticActorsFromBytes(shortEncodedHeader);

    BAHAMUT_REQUIRE(!idResult.Succeeded(), "truncated static actor ids should fail");
    BAHAMUT_REQUIRE(idResult.error == bahamut::map::StaticActorsError::TruncatedRecord, "truncated static actor ids should report truncated record");
    BAHAMUT_REQUIRE(!pathResult.Succeeded(), "unterminated static actor paths should fail");
    BAHAMUT_REQUIRE(pathResult.error == bahamut::map::StaticActorsError::UnterminatedRecordPath, "unterminated static actor paths should report unterminated path");
    BAHAMUT_REQUIRE(pathResult.recordPath == "/Command/DftFst", "unterminated static actor paths should report the partial path");
    BAHAMUT_REQUIRE(!encodedResult.Succeeded(), "short encoded static actor headers should fail");
    BAHAMUT_REQUIRE(encodedResult.error == bahamut::map::StaticActorsError::InvalidEncodedData, "short encoded static actor headers should report invalid encoded data");
}

TEST_CASE("Static actors reject invalid entries", "[map][static-actors]")
{
    const std::vector<bahamut::map::StaticActorEntry> invalidId = {
        { 0, "DftFst", bahamut::map::StaticActorKind::Command }
    };
    const std::vector<bahamut::map::StaticActorEntry> emptyName = {
        { 0xA0F00010, "", bahamut::map::StaticActorKind::Command }
    };

    bahamut::map::StaticActorsBuildResult idResult =
        bahamut::map::BuildStaticActors(invalidId);
    bahamut::map::StaticActorsBuildResult nameResult =
        bahamut::map::BuildStaticActors(emptyName);

    BAHAMUT_REQUIRE(!idResult.Succeeded(), "static actor catalog should reject zero ids");
    BAHAMUT_REQUIRE(idResult.error == bahamut::map::StaticActorsError::InvalidActorId, "zero actor id should report invalid actor id");
    BAHAMUT_REQUIRE(!nameResult.Succeeded(), "static actor catalog should reject empty names");
    BAHAMUT_REQUIRE(nameResult.error == bahamut::map::StaticActorsError::EmptyActorName, "empty actor name should report empty actor name");
}

TEST_CASE("Static actors load from a manifest", "[map][static-actors]")
{
    const std::filesystem::path manifestPath =
        std::filesystem::current_path() / "data" / "staticactor_class_paths.json";

    bahamut::map::StaticActorsBuildResult result =
        bahamut::map::LoadStaticActorsManifest(manifestPath);

    BAHAMUT_REQUIRE(result.Succeeded(), "static actor manifest should load");

    const bahamut::map::StaticActorEntry* logoutCommand =
        result.actors.FindByName("LogoutCommand");
    const bahamut::map::StaticActorEntry* quest =
        result.actors.FindByName("Man0l0");
    const bahamut::map::StaticActorEntry* judge =
        result.actors.FindByName("JudgeMaster");

    std::ifstream         manifestFile(manifestPath, std::ios::binary);
    bahamut::common::Json rawManifest =
        bahamut::common::Json::parse(manifestFile, nullptr, false);
    BAHAMUT_REQUIRE(!rawManifest.is_discarded(), "static actor manifest JSON should parse for the raw pin");
    BAHAMUT_REQUIRE((!rawManifest.is_discarded() && rawManifest["recordCount"].get<std::size_t>() == 2812), "static actor manifest recordCount should stay 2812");
    BAHAMUT_REQUIRE((!rawManifest.is_discarded() && rawManifest["records"].size() == 2812), "static actor manifest should preserve all 2812 raw records");
    BAHAMUT_REQUIRE(result.actors.Entries().size() == 2414, "static actor manifest should yield exactly 2414 command, quest, and judge entries");
    BAHAMUT_REQUIRE(logoutCommand != nullptr, "static actor manifest should expose LogoutCommand");
    BAHAMUT_REQUIRE((logoutCommand != nullptr && logoutCommand->actorId == (bahamut::map::kStaticActorIdBase | 24219)), "static actor manifest should preserve LogoutCommand's actor id");
    BAHAMUT_REQUIRE((logoutCommand != nullptr && logoutCommand->kind == bahamut::map::StaticActorKind::Command), "static actor manifest should classify LogoutCommand as a command");
    BAHAMUT_REQUIRE(quest != nullptr, "static actor manifest should expose a quest actor");
    BAHAMUT_REQUIRE((quest != nullptr && quest->kind == bahamut::map::StaticActorKind::Quest), "static actor manifest should classify quest actors");
    BAHAMUT_REQUIRE(judge != nullptr, "static actor manifest should expose a judge actor");
    BAHAMUT_REQUIRE((judge != nullptr && judge->kind == bahamut::map::StaticActorKind::Judge), "static actor manifest should classify judge actors");
    BAHAMUT_REQUIRE(result.actors.FindByName("ShieldDefenceStatus") == nullptr, "static actor manifest should skip non-Command/Quest/Judge records without error");
}

TEST_CASE("Static actors reject a malformed manifest", "[map][static-actors]")
{
    const std::filesystem::path root         = MakeStaticActorsTestRoot();
    const std::filesystem::path manifestPath = root / "truncated.json";
    {
        std::ofstream file(manifestPath);
        file << R"JSON({"records": [ { "id": 1, "classPath": )JSON";
    }

    bahamut::map::StaticActorsBuildResult result =
        bahamut::map::LoadStaticActorsManifest(manifestPath);
    std::filesystem::remove_all(root);

    BAHAMUT_REQUIRE(!result.Succeeded(), "truncated manifest JSON should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::StaticActorsError::InvalidManifest, "truncated manifest JSON should report invalid manifest");
}

TEST_CASE("Static actors reject a manifest missing records", "[map][static-actors]")
{
    const std::filesystem::path root         = MakeStaticActorsTestRoot();
    const std::filesystem::path manifestPath = root / "no_records.json";
    {
        std::ofstream file(manifestPath);
        file << R"JSON({"_provenance": {"source": "test"}})JSON";
    }

    bahamut::map::StaticActorsBuildResult result =
        bahamut::map::LoadStaticActorsManifest(manifestPath);
    std::filesystem::remove_all(root);

    BAHAMUT_REQUIRE(!result.Succeeded(), "a manifest missing records should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::StaticActorsError::InvalidManifest, "a manifest missing records should report invalid manifest");
}

TEST_CASE("Static actors reject a manifest with empty records", "[map][static-actors]")
{
    const std::filesystem::path root         = MakeStaticActorsTestRoot();
    const std::filesystem::path manifestPath = root / "empty_records.json";
    {
        std::ofstream file(manifestPath);
        file << R"JSON({"records": []})JSON";
    }

    bahamut::map::StaticActorsBuildResult result =
        bahamut::map::LoadStaticActorsManifest(manifestPath);
    std::filesystem::remove_all(root);

    BAHAMUT_REQUIRE(!result.Succeeded(), "a manifest with zero records should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::StaticActorsError::InvalidManifest, "a manifest with zero records should report invalid manifest");
}

TEST_CASE("Static actors reject a manifest with a mismatched record count", "[map][static-actors]")
{
    const std::filesystem::path root         = MakeStaticActorsTestRoot();
    const std::filesystem::path manifestPath = root / "wrong_record_count.json";
    {
        std::ofstream file(manifestPath);
        file << R"JSON({"recordCount": 2, "records": [{"id": 1, "classPath": "/Command/Test"}]})JSON";
    }

    bahamut::map::StaticActorsBuildResult result =
        bahamut::map::LoadStaticActorsManifest(manifestPath);
    std::filesystem::remove_all(root);

    BAHAMUT_REQUIRE(!result.Succeeded(), "a manifest whose recordCount does not match its records array should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::StaticActorsError::InvalidManifest, "a mismatched recordCount should report invalid manifest");
}

TEST_CASE("Static actors manifest load reports a missing file", "[map][static-actors]")
{
    const std::filesystem::path root         = MakeStaticActorsTestRoot();
    const std::filesystem::path manifestPath = root / "missing-manifest.json";

    bahamut::map::StaticActorsBuildResult result =
        bahamut::map::LoadStaticActorsManifest(manifestPath);
    std::filesystem::remove_all(root);

    BAHAMUT_REQUIRE(!result.Succeeded(), "a missing manifest file should fail");
    BAHAMUT_REQUIRE(result.error == bahamut::map::StaticActorsError::FileReadFailed, "a missing manifest file should report file read failure");
}

TEST_CASE("Default static actors manifest path resolution finds the manifest", "[map][static-actors]")
{
    const std::filesystem::path root = MakeStaticActorsTestRoot();
    const std::filesystem::path dataDir =
        root / "nested" / "data";
    std::filesystem::create_directories(dataDir);
    std::ofstream(dataDir / "staticactor_class_paths.json") << R"JSON({"records": [{"id": 1, "classPath": "/Command/Test"}]})JSON";

    const std::filesystem::path searchStart = root / "nested" / "deep" / "working" / "dir";
    std::filesystem::create_directories(searchStart);

    const std::filesystem::path resolved =
        bahamut::map::ResolveDefaultStaticActorsManifestPath(searchStart);
    std::filesystem::path expected = (root / "nested" / "data" / "staticactor_class_paths.json").lexically_normal();

    std::filesystem::remove_all(root);

    BAHAMUT_REQUIRE(resolved.lexically_normal() == expected, "manifest path resolution should walk up to find data/staticactor_class_paths.json");
}

TEST_CASE("Default static actors manifest path resolution falls back when the manifest is missing", "[map][static-actors]")
{
    const std::filesystem::path root        = MakeStaticActorsTestRoot();
    const std::filesystem::path searchStart = root / "no-manifest-here";
    std::filesystem::create_directories(searchStart);

    const std::filesystem::path resolved =
        bahamut::map::ResolveDefaultStaticActorsManifestPath(searchStart);
    const std::filesystem::path expected =
        (searchStart / "data" / "staticactor_class_paths.json").lexically_normal();

    std::filesystem::remove_all(root);

    BAHAMUT_REQUIRE(resolved.lexically_normal() == expected, "manifest path resolution should fall back to searchStart/data when not found");
}

TEST_CASE("Static actors reject duplicate ids and accept duplicate names as aliases", "[map][static-actors]")
{
    const std::vector<bahamut::map::StaticActorEntry> duplicateIds = {
        { 0xA0F00010, "DftFst", bahamut::map::StaticActorKind::Command },
        { 0xA0F00010, "DftSea", bahamut::map::StaticActorKind::Command }
    };
    const std::vector<bahamut::map::StaticActorEntry> duplicateNames = {
        { 0xA0F00010, "DftFst", bahamut::map::StaticActorKind::Command },
        { 0xA0F00020, "DftFst", bahamut::map::StaticActorKind::Command }
    };

    bahamut::map::StaticActorsBuildResult idResult =
        bahamut::map::BuildStaticActors(duplicateIds);
    bahamut::map::StaticActorsBuildResult nameResult =
        bahamut::map::BuildStaticActors(duplicateNames);

    const bahamut::map::StaticActorEntry* foundByName =
        nameResult.actors.FindByName("DftFst");
    const bahamut::map::StaticActorEntry* foundFirstId =
        nameResult.actors.FindById(0xA0F00010);
    const bahamut::map::StaticActorEntry* foundSecondId =
        nameResult.actors.FindById(0xA0F00020);

    BAHAMUT_REQUIRE(!idResult.Succeeded(), "static actor catalog should reject duplicate ids");
    BAHAMUT_REQUIRE(idResult.error == bahamut::map::StaticActorsError::DuplicateActorId, "duplicate actor ids should report duplicate id");
    BAHAMUT_REQUIRE(idResult.actorId == 0xA0F00010, "duplicate actor ids should report the duplicate id");
    BAHAMUT_REQUIRE(nameResult.Succeeded(), "static actor catalog should accept duplicate names as id aliases");
    BAHAMUT_REQUIRE(nameResult.actors.Entries().size() == 2, "duplicate actor names should keep both entries");
    BAHAMUT_REQUIRE((foundByName != nullptr && foundByName->actorId == 0xA0F00010), "FindByName should resolve duplicate names to the first entry");
    BAHAMUT_REQUIRE((foundFirstId != nullptr && foundFirstId->actorName == "DftFst"), "FindById should resolve the first duplicate-name entry");
    BAHAMUT_REQUIRE((foundSecondId != nullptr && foundSecondId->actorName == "DftFst"), "FindById should resolve the second duplicate-name entry");
}

} // namespace
