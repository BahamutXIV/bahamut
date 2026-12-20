#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

#include <DetourAlloc.h>
#include <DetourNavMesh.h>
#include <DetourNavMeshBuilder.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "battle/body_radius.h"
#include "fixtures/log_capture.h"
#include "harness/require.h"
#include "harness/starter_actions.h"
#include "harness/test_application.h"
#include "log/log.h"
#include "log/logging_settings.h"
#include "log/warning_capture.h"
#include "map_runtime.h"
#include "map_runtime_movement.h"
#include "mob/mob_state_machine.h"
#include "navigation/navmesh_loader.h"
#include "navigation/navmesh_provider.h"
#include "navmesh/detour_navmesh.h"
#include "zone/zone_definition.h"

namespace
{

bool Near(float actual, float expected)
{
    return std::abs(actual - expected) < 0.001f;
}

class ByteWriter
{
public:
    void U16(std::uint16_t value)
    {
        bytes_.push_back(static_cast<std::uint8_t>(value & 0xFFU));
        bytes_.push_back(static_cast<std::uint8_t>(value >> 8U));
    }

    void U32(std::uint32_t value)
    {
        bytes_.push_back(static_cast<std::uint8_t>(value & 0xFFU));
        bytes_.push_back(static_cast<std::uint8_t>(value >> 8U & 0xFFU));
        bytes_.push_back(static_cast<std::uint8_t>(value >> 16U & 0xFFU));
        bytes_.push_back(static_cast<std::uint8_t>(value >> 24U));
    }

    void U64(std::uint64_t value)
    {
        U32(static_cast<std::uint32_t>(value));
        U32(static_cast<std::uint32_t>(value >> 32U));
    }

    void F32(float value)
    {
        U32(std::bit_cast<std::uint32_t>(value));
    }

    void Tag(std::string_view tag)
    {
        for (std::size_t i = 0; i < 4U; ++i)
        {
            bytes_.push_back(static_cast<std::uint8_t>(tag[i]));
        }
    }

    void Raw(const std::uint8_t* bytes, std::size_t size)
    {
        if (size == 0U)
        {
            return;
        }
        bytes_.insert(bytes_.end(), bytes, bytes + size);
    }

    void PadTo16()
    {
        while (bytes_.size() % 16U != 0U)
        {
            bytes_.push_back(0U);
        }
    }

    void PatchU32(std::size_t offset, std::uint32_t value)
    {
        bytes_[offset]      = static_cast<std::uint8_t>(value & 0xFFU);
        bytes_[offset + 1U] = static_cast<std::uint8_t>(value >> 8U & 0xFFU);
        bytes_[offset + 2U] = static_cast<std::uint8_t>(value >> 16U & 0xFFU);
        bytes_[offset + 3U] = static_cast<std::uint8_t>(value >> 24U);
    }

    [[nodiscard]] const std::vector<std::uint8_t>& Bytes() const
    {
        return bytes_;
    }

    [[nodiscard]] std::vector<std::uint8_t> Take()
    {
        return std::move(bytes_);
    }

private:
    std::vector<std::uint8_t> bytes_;
};

std::vector<std::uint8_t> BuildDetourTile(
    int  polygonCount          = 2,
    bool connected             = true,
    bool withOffMeshConnection = false)
{
    constexpr int kVerticesPerPolygon = 6;

    std::vector<unsigned short> vertices;
    vertices.reserve(static_cast<std::size_t>(polygonCount + 1) * 6U);
    for (int z = 0; z <= 1; ++z)
    {
        for (int x = 0; x <= polygonCount; ++x)
        {
            vertices.push_back(static_cast<unsigned short>(x * 10));
            vertices.push_back(0U);
            vertices.push_back(static_cast<unsigned short>(z * 10));
        }
    }

    std::vector<unsigned short> polygons(
        static_cast<std::size_t>(polygonCount) * kVerticesPerPolygon * 2U,
        0xFFFFU);
    const int topRow = polygonCount + 1;
    for (int polygon = 0; polygon < polygonCount; ++polygon)
    {
        const std::size_t base = static_cast<std::size_t>(polygon) * kVerticesPerPolygon * 2U;
        polygons[base]         = static_cast<unsigned short>(polygon);
        polygons[base + 1U]    = static_cast<unsigned short>(polygon + 1);
        polygons[base + 2U]    = static_cast<unsigned short>(topRow + polygon + 1);
        polygons[base + 3U]    = static_cast<unsigned short>(topRow + polygon);
        if (connected && polygon + 1 < polygonCount)
        {
            polygons[base + kVerticesPerPolygon + 1U] = static_cast<unsigned short>(polygon + 1);
        }
        if (connected && polygon > 0)
        {
            polygons[base + kVerticesPerPolygon + 3U] = static_cast<unsigned short>(polygon - 1);
        }
    }

    const std::vector<unsigned short>   polygonFlags(static_cast<std::size_t>(polygonCount), 1U);
    const std::vector<unsigned char>    polygonAreas(static_cast<std::size_t>(polygonCount), 0U);
    const std::array<float, 6>          offMeshVertices   = { 5.000f, 7.000f, 5.000f, 15.000f, 7.000f, 5.000f };
    const std::array<float, 1>          offMeshRadii      = { 0.5f };
    const std::array<unsigned short, 1> offMeshFlags      = { 1U };
    const std::array<unsigned char, 1>  offMeshAreas      = { 0U };
    const std::array<unsigned char, 1>  offMeshDirections = { DT_OFFMESH_CON_BIDIR };
    const std::array<unsigned int, 1>   offMeshUserIds    = { 1U };

    dtNavMeshCreateParams params{};
    params.verts          = vertices.data();
    params.vertCount      = static_cast<int>(vertices.size() / 3U);
    params.polys          = polygons.data();
    params.polyFlags      = polygonFlags.data();
    params.polyAreas      = polygonAreas.data();
    params.polyCount      = polygonCount;
    params.nvp            = kVerticesPerPolygon;
    params.walkableHeight = 2.0f;
    params.walkableRadius = 0.5f;
    params.walkableClimb  = 0.5f;
    params.bmin[0]        = 0.000f;
    params.bmin[1]        = 7.000f;
    params.bmin[2]        = 0.000f;
    params.bmax[0]        = static_cast<float>(polygonCount * 10);
    params.bmax[1]        = 7.000f;
    params.bmax[2]        = 10.000f;
    params.cs             = 1.0f;
    params.ch             = 1.0f;
    params.tileX          = 0;
    params.tileY          = 0;
    params.tileLayer      = 0;
    params.buildBvTree    = true;
    if (withOffMeshConnection)
    {
        params.offMeshConVerts  = offMeshVertices.data();
        params.offMeshConRad    = offMeshRadii.data();
        params.offMeshConFlags  = offMeshFlags.data();
        params.offMeshConAreas  = offMeshAreas.data();
        params.offMeshConDir    = offMeshDirections.data();
        params.offMeshConUserID = offMeshUserIds.data();
        params.offMeshConCount  = 1;
    }

    unsigned char* tileData = nullptr;
    int            tileSize = 0;
    if (!dtCreateNavMeshData(&params, &tileData, &tileSize))
    {
        return {};
    }

    std::vector<std::uint8_t> result(tileData, tileData + tileSize);
    dtFree(tileData);
    return result;
}

std::vector<std::uint8_t> BuildUDetourTile(unsigned short quadWidth)
{
    constexpr int                               kVerticesPerPolygon = 6;
    constexpr std::array<std::array<int, 2>, 7> cells{
        { { 0, 0 }, { 1, 0 }, { 2, 0 }, { 2, 1 }, { 2, 2 }, { 1, 2 }, { 0, 2 } }
    };
    std::vector<unsigned short> vertices;
    for (int z = 0; z < 4; ++z)
    {
        for (int x = 0; x < 4; ++x)
        {
            vertices.push_back(static_cast<unsigned short>(x * quadWidth));
            vertices.push_back(0U);
            vertices.push_back(static_cast<unsigned short>(z * quadWidth));
        }
    }
    std::vector<unsigned short> polygons(cells.size() * kVerticesPerPolygon * 2U, 0xFFFFU);
    for (std::size_t polygon = 0U; polygon < cells.size(); ++polygon)
    {
        const int         x    = cells[polygon][0];
        const int         z    = cells[polygon][1];
        const std::size_t base = polygon * kVerticesPerPolygon * 2U;
        polygons[base]         = static_cast<unsigned short>(z * 4 + x);
        polygons[base + 1U]    = static_cast<unsigned short>(z * 4 + x + 1);
        polygons[base + 2U]    = static_cast<unsigned short>((z + 1) * 4 + x + 1);
        polygons[base + 3U]    = static_cast<unsigned short>((z + 1) * 4 + x);
        for (std::size_t other = 0U; other < cells.size(); ++other)
        {
            const int otherX = cells[other][0];
            const int otherZ = cells[other][1];
            int       edge   = -1;
            if (otherX == x && otherZ == z - 1)
            {
                edge = 0;
            }
            else if (otherX == x + 1 && otherZ == z)
            {
                edge = 1;
            }
            else if (otherX == x && otherZ == z + 1)
            {
                edge = 2;
            }
            else if (otherX == x - 1 && otherZ == z)
            {
                edge = 3;
            }
            if (edge >= 0)
            {
                polygons[base + kVerticesPerPolygon + static_cast<std::size_t>(edge)] =
                    static_cast<unsigned short>(other);
            }
        }
        // Detour's funnel needs clockwise vertices and matching neighbor edges.
        std::swap(polygons[base + 1U], polygons[base + 3U]);
        std::swap(polygons[base + kVerticesPerPolygon], polygons[base + kVerticesPerPolygon + 3U]);
        std::swap(polygons[base + kVerticesPerPolygon + 1U], polygons[base + kVerticesPerPolygon + 2U]);
    }
    const std::array<unsigned short, 7> flags{ 1U, 1U, 1U, 1U, 1U, 1U, 1U };
    const std::array<unsigned char, 7>  areas{};
    dtNavMeshCreateParams               params{};
    params.verts            = vertices.data();
    params.vertCount        = static_cast<int>(vertices.size() / 3U);
    params.polys            = polygons.data();
    params.polyFlags        = flags.data();
    params.polyAreas        = areas.data();
    params.polyCount        = static_cast<int>(cells.size());
    params.nvp              = kVerticesPerPolygon;
    params.walkableHeight   = 2.0f;
    params.walkableRadius   = 0.5f;
    params.walkableClimb    = 0.5f;
    params.bmin[1]          = 7.0f;
    params.bmax[0]          = static_cast<float>(quadWidth * 3U);
    params.bmax[1]          = 7.0f;
    params.bmax[2]          = static_cast<float>(quadWidth * 3U);
    params.cs               = 1.0f;
    params.ch               = 1.0f;
    params.buildBvTree      = true;
    unsigned char* tileData = nullptr;
    int            tileSize = 0;
    if (!dtCreateNavMeshData(&params, &tileData, &tileSize))
    {
        return {};
    }
    std::vector<std::uint8_t> result(tileData, tileData + tileSize);
    dtFree(tileData);
    return result;
}

std::vector<std::uint8_t> BuildStackedDetourTile()
{
    constexpr int                        kVerticesPerPolygon = 6;
    const std::array<unsigned short, 24> vertices{
        0U, 0U, 0U, 0U, 0U, 10U, 10U, 0U, 10U, 10U, 0U, 0U, 0U, 4U, 0U, 0U, 4U, 10U, 10U, 4U, 10U, 10U, 4U, 0U
    };
    std::array<unsigned short, 24> polygons;
    polygons.fill(0xFFFFU);
    for (std::size_t floor = 0U; floor < 2U; ++floor)
    {
        for (std::size_t vertex = 0U; vertex < 4U; ++vertex)
        {
            polygons[floor * kVerticesPerPolygon * 2U + vertex] =
                static_cast<unsigned short>(floor * 4U + vertex);
        }
    }
    const std::array<unsigned short, 2> flags{ 1U, 1U };
    const std::array<unsigned char, 2>  areas{};
    dtNavMeshCreateParams               params{};
    params.verts            = vertices.data();
    params.vertCount        = 8;
    params.polys            = polygons.data();
    params.polyFlags        = flags.data();
    params.polyAreas        = areas.data();
    params.polyCount        = 2;
    params.nvp              = kVerticesPerPolygon;
    params.walkableHeight   = 2.0f;
    params.walkableRadius   = 0.5f;
    params.walkableClimb    = 0.5f;
    params.bmin[1]          = 7.0f;
    params.bmax[0]          = 10.0f;
    params.bmax[1]          = 11.0f;
    params.bmax[2]          = 10.0f;
    params.cs               = 1.0f;
    params.ch               = 1.0f;
    params.buildBvTree      = true;
    unsigned char* tileData = nullptr;
    int            tileSize = 0;
    if (!dtCreateNavMeshData(&params, &tileData, &tileSize))
    {
        return {};
    }
    std::vector<std::uint8_t> result(tileData, tileData + tileSize);
    dtFree(tileData);
    return result;
}

struct Section
{
    std::string               tag;
    std::uint32_t             count = 0;
    std::vector<std::uint8_t> bytes;
};

struct NavmeshFixtureOptions
{
    std::vector<std::uint8_t> tileData;
    std::vector<std::uint8_t> stringData;
    std::vector<std::uint8_t> excludedVolumes;
    std::uint32_t             stringCount              = 1U;
    std::uint32_t             excludedVolumeCount      = 0U;
    std::uint32_t             declaredPolygonCount     = 2U;
    std::uint32_t             declaredOffMeshLinkCount = 0U;
    std::uint32_t             maxTiles                 = 1U;
    std::uint32_t             maxPolys                 = 4U;
    std::uint16_t             versionMinor             = 0U;
    float                     tileWorldSize            = 20.0f;
    float                     tileBoundsZ              = 10.0f;
};

NavmeshFixtureOptions DefaultFixtureOptions()
{
    NavmeshFixtureOptions options;
    options.tileData = BuildDetourTile();
    ByteWriter strings;
    strings.U32(0U);
    options.stringData = strings.Take();
    return options;
}

std::vector<std::uint8_t> BuildNavmeshContainer(const NavmeshFixtureOptions& options)
{
    ByteWriter head;
    head.U32(0x12345678U);
    head.U32(0U);
    head.F32(1.0f);
    head.F32(1.0f);
    head.F32(2.0f);
    head.F32(0.5f);
    head.F32(0.5f);
    head.F32(45.0f);
    head.U32(20U);
    head.F32(12.0f);
    head.F32(1.3f);
    head.U32(0U);
    head.U32(0U);
    head.U32(6U);
    head.F32(6.0f);
    head.F32(1.0f);
    head.U32(0xFU);
    head.U32(0U);
    head.F32(0.0f);
    head.F32(7.0f);
    head.F32(0.0f);
    head.F32(options.tileWorldSize);
    head.F32(7.0f);
    head.F32(options.tileBoundsZ);
    head.U32(1U);
    head.F32(0.0f);
    head.F32(7.0f);
    head.F32(0.0f);
    head.F32(options.tileWorldSize);
    head.U32(1U);
    head.U32(1U);
    head.U32(options.maxTiles);
    head.U32(options.maxPolys);
    head.U64(0U);

    ByteWriter tiles;
    tiles.U32(0U);
    tiles.U32(0U);
    tiles.U32(0U);
    tiles.U32(0U);
    tiles.U32(static_cast<std::uint32_t>(options.tileData.size()));
    tiles.U32(2U);
    tiles.U32(2U);
    tiles.U32(0U);
    tiles.U32(0U);
    tiles.U32(options.declaredPolygonCount);
    tiles.U32(6U);
    tiles.U32(options.declaredOffMeshLinkCount);
    tiles.U32(0U);

    std::vector<Section> sections;
    sections.push_back({ "NHED", 1U, head.Take() });
    sections.push_back({ "NSTR", options.stringCount, options.stringData });
    sections.push_back({ "NTIL", 1U, tiles.Take() });
    sections.push_back(
        { "NDAT", static_cast<std::uint32_t>(options.tileData.size()), options.tileData });
    sections.push_back({ "NEXV", options.excludedVolumeCount, options.excludedVolumes });
    sections.push_back({ "NWOV", 0U, {} });
    sections.push_back({ "NOFF", 0U, {} });
    sections.push_back({ "NDOR", 0U, {} });
    sections.push_back({ "NZBD", 0U, {} });

    ByteWriter                        output;
    const std::array<std::uint8_t, 6> magic = { 'X', 'I', 'V', 'N', 'A', 'V' };
    output.Raw(magic.data(), magic.size());
    output.U16(1U);
    output.U16(options.versionMinor);
    output.U16(0x20U);
    output.U32(static_cast<std::uint32_t>(sections.size()));
    output.U32(0U);
    output.U32(0U);
    output.U64(0U);

    std::uint32_t cursor = 0x20U + static_cast<std::uint32_t>(sections.size()) * 16U;
    for (const Section& section : sections)
    {
        output.Tag(section.tag);
        output.U32(cursor);
        output.U32(static_cast<std::uint32_t>(section.bytes.size()));
        output.U32(section.count);
        cursor += static_cast<std::uint32_t>(section.bytes.size());
        cursor = (cursor + 15U) & ~15U;
    }
    for (const Section& section : sections)
    {
        output.Raw(section.bytes.data(), section.bytes.size());
        output.PadTo16();
    }
    output.PatchU32(0x10U, static_cast<std::uint32_t>(output.Bytes().size()));
    return output.Take();
}

std::vector<std::uint8_t> BuildNavmeshContainer()
{
    return BuildNavmeshContainer(DefaultFixtureOptions());
}

class TempDirectory
{
public:
    TempDirectory()
    {
        const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
        path_             = std::filesystem::temp_directory_path() / ("bahamut-navmesh-tests-" + std::to_string(suffix));
        std::filesystem::create_directories(path_);
    }

    ~TempDirectory()
    {
        std::error_code errorCode;
        std::filesystem::remove_all(path_, errorCode);
    }

    [[nodiscard]] const std::filesystem::path& Path() const
    {
        return path_;
    }

private:
    std::filesystem::path path_;
};

void WriteBytes(const std::filesystem::path& path, const std::vector<std::uint8_t>& bytes)
{
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

std::unique_ptr<bahamut::common::DetourNavmesh> LoadFixture(
    const std::filesystem::path& path,
    std::string&                 error)
{
    WriteBytes(path, BuildNavmeshContainer());
    return bahamut::common::DetourNavmesh::LoadFromFile(path, error);
}

TEST_CASE("Navmesh container parses", "[map][navmesh]")
{
    TempDirectory                                   directory;
    std::string                                     error;
    std::unique_ptr<bahamut::common::DetourNavmesh> navmesh =
        LoadFixture(directory.Path() / "fixture.nav", error);

    BAHAMUT_REQUIRE(navmesh != nullptr, "valid navigation container should load: " + error);
    BAHAMUT_REQUIRE(navmesh->IsLoaded(), "loaded navigation container should be queryable");
    BAHAMUT_REQUIRE(navmesh->TileCount() == 1U, "loaded navigation container should report one tile");
    BAHAMUT_REQUIRE(navmesh->PolygonCount() == 2U, "loaded navigation container should report two polygons");
}

TEST_CASE("Navmesh rejects a malformed container", "[map][navmesh]")
{
    TempDirectory             directory;
    std::vector<std::uint8_t> bytes = BuildNavmeshContainer();
    bytes[0x10U]                    = 0U;
    WriteBytes(directory.Path() / "malformed.nav", bytes);

    std::string                                           error;
    const std::unique_ptr<bahamut::common::DetourNavmesh> navmesh =
        bahamut::common::DetourNavmesh::LoadFromFile(directory.Path() / "malformed.nav", error);
    BAHAMUT_REQUIRE(navmesh == nullptr, "malformed navigation container should be rejected");
    BAHAMUT_REQUIRE(error.find("total size") != std::string::npos, "malformed rejection should identify total size");
}

TEST_CASE("Navmesh rejects a version mismatch", "[map][navmesh]")
{
    TempDirectory             directory;
    std::vector<std::uint8_t> bytes = BuildNavmeshContainer();
    bytes[6U]                       = 2U;
    WriteBytes(directory.Path() / "future.nav", bytes);

    std::string                                           error;
    const std::unique_ptr<bahamut::common::DetourNavmesh> navmesh =
        bahamut::common::DetourNavmesh::LoadFromFile(directory.Path() / "future.nav", error);
    BAHAMUT_REQUIRE(navmesh == nullptr, "unknown navigation major version should be rejected");
    BAHAMUT_REQUIRE(error.find("major version 2") != std::string::npos, "version rejection should report the major version");
}

TEST_CASE("Navmesh accepts a newer minor version", "[map][navmesh]")
{
    TempDirectory         directory;
    NavmeshFixtureOptions options = DefaultFixtureOptions();
    options.versionMinor          = 9U;
    WriteBytes(directory.Path() / "newer-minor.nav", BuildNavmeshContainer(options));

    std::string                                           error;
    const std::unique_ptr<bahamut::common::DetourNavmesh> navmesh =
        bahamut::common::DetourNavmesh::LoadFromFile(directory.Path() / "newer-minor.nav", error);
    BAHAMUT_REQUIRE(navmesh != nullptr, "newer navigation minor version should load: " + error);
}

TEST_CASE("Navmesh finds the nearest polygon", "[map][navmesh]")
{
    TempDirectory                                         directory;
    std::string                                           error;
    const std::unique_ptr<bahamut::common::DetourNavmesh> navmesh =
        LoadFixture(directory.Path() / "nearest.nav", error);
    BAHAMUT_REQUIRE(navmesh != nullptr, "nearest-polygon fixture should load: " + error);

    const std::optional<bahamut::common::NearestNavmeshPolygon> nearest =
        navmesh->FindNearestPolygon({ 2.000f, 20.000f, 2.000f }, { 3.000f, 20.000f, 3.000f });
    BAHAMUT_REQUIRE(nearest.has_value(), "nearest-polygon query should find the authored floor");
    BAHAMUT_REQUIRE(nearest->polygon.IsValid(), "nearest-polygon query should return an opaque polygon id");
    BAHAMUT_REQUIRE(Near(nearest->point.y, 7.0f), "nearest-polygon query should resolve the authored height");
}

TEST_CASE("Navmesh path query returns a corridor", "[map][navmesh]")
{
    TempDirectory                                         directory;
    std::string                                           error;
    const std::unique_ptr<bahamut::common::DetourNavmesh> navmesh =
        LoadFixture(directory.Path() / "corridor.nav", error);
    BAHAMUT_REQUIRE(navmesh != nullptr, "path-corridor fixture should load: " + error);

    const bahamut::common::NavmeshPathCorridor path = navmesh->FindPathCorridor(
        { 2.000f, 7.000f, 2.000f },
        { 18.000f, 7.000f, 2.000f },
        { 3.000f, 4.000f, 3.000f });
    BAHAMUT_REQUIRE(path.found, "path-corridor query should connect the two authored polygons: " + path.error);
    BAHAMUT_REQUIRE(!path.partial, "connected authored polygons should produce a complete corridor");
    BAHAMUT_REQUIRE(path.corridor.size() == 2U, "path-corridor query should report both polygon ids");
    BAHAMUT_REQUIRE(path.points.size() >= 2U, "path-corridor query should return straightened path points");
    BAHAMUT_REQUIRE((Near(path.points.front().y, 7.0f) && Near(path.points.back().y, 7.0f)), "path-corridor points should retain the authored height");
}

TEST_CASE("Navmesh path between disconnected polygons is partial", "[map][navmesh]")
{
    TempDirectory         directory;
    NavmeshFixtureOptions options = DefaultFixtureOptions();
    options.tileData              = BuildDetourTile(2, false);
    WriteBytes(directory.Path() / "partial.nav", BuildNavmeshContainer(options));

    std::string                                           error;
    const std::unique_ptr<bahamut::common::DetourNavmesh> navmesh =
        bahamut::common::DetourNavmesh::LoadFromFile(directory.Path() / "partial.nav", error);
    BAHAMUT_REQUIRE(navmesh != nullptr, "partial-path fixture should load: " + error);

    const bahamut::common::NavmeshPathCorridor path = navmesh->FindPathCorridor(
        { 2.000f, 7.000f, 2.000f },
        { 18.000f, 7.000f, 2.000f },
        { 3.000f, 4.000f, 3.000f });
    BAHAMUT_REQUIRE(path.found, "disconnected path should return its reachable corridor");
    BAHAMUT_REQUIRE(path.partial, "disconnected path should be classified as partial");
}

TEST_CASE("Navmesh path buffer limit makes the path partial", "[map][navmesh]")
{
    constexpr int kPolygonCount = 514;

    TempDirectory         directory;
    NavmeshFixtureOptions options = DefaultFixtureOptions();
    options.tileData              = BuildDetourTile(kPolygonCount);
    options.declaredPolygonCount  = kPolygonCount;
    options.maxPolys              = 1024U;
    options.tileWorldSize         = static_cast<float>(kPolygonCount * 10);
    WriteBytes(directory.Path() / "buffer-limit.nav", BuildNavmeshContainer(options));

    std::string                                           error;
    const std::unique_ptr<bahamut::common::DetourNavmesh> navmesh =
        bahamut::common::DetourNavmesh::LoadFromFile(directory.Path() / "buffer-limit.nav", error);
    BAHAMUT_REQUIRE(navmesh != nullptr, "buffer-limit fixture should load: " + error);

    const bahamut::common::NavmeshPathCorridor path = navmesh->FindPathCorridor(
        { 5.000f, 7.000f, 5.000f },
        { static_cast<float>(kPolygonCount * 10 - 5), 7.0f, 5.0f },
        { 6.000f, 4.000f, 6.000f });
    BAHAMUT_REQUIRE(path.found, "buffer-limited query should return its reachable corridor");
    BAHAMUT_REQUIRE(path.partial, "buffer-limited query should never report a complete route");
    BAHAMUT_REQUIRE(path.corridor.size() == 512U, "buffer-limited query should fill the polygon buffer");
}

TEST_CASE("Navmesh ground snap preserves the horizontal position", "[map][navmesh]")
{
    TempDirectory                                         directory;
    std::string                                           error;
    const std::unique_ptr<bahamut::common::DetourNavmesh> navmesh =
        LoadFixture(directory.Path() / "ground.nav", error);
    BAHAMUT_REQUIRE(navmesh != nullptr, "ground-snap fixture should load: " + error);

    const std::optional<bahamut::common::NavmeshPoint> snapped =
        navmesh->SnapToGround({ 4.000f, 100.000f, 4.000f }, { 3.000f, 100.000f, 3.000f });
    BAHAMUT_REQUIRE(snapped.has_value(), "poly-height ground snap should find the authored floor");
    BAHAMUT_REQUIRE((Near(snapped->x, 4.0f) && Near(snapped->z, 4.0f)), "ground snap should preserve X and Z");
    BAHAMUT_REQUIRE(Near(snapped->y, 7.0f), "ground snap should replace only Y with polygon height");
}

struct RecordingLoader final : bahamut::map::NavmeshLoader
{
    mutable int loadCalls     = 0;
    mutable int providerCalls = 0;

    [[nodiscard]] bahamut::map::NavmeshLoadResult Load(std::string_view zoneName) const override
    {
        ++loadCalls;
        return bahamut::map::NavmeshLoadResult{ std::nullopt, "zone '" + std::string(zoneName) + "': unavailable" };
    }

    [[nodiscard]] std::unique_ptr<bahamut::map::NavmeshProvider> Provider(
        const bahamut::map::NavmeshHandle& handle) const override
    {
        static_cast<void>(handle);
        ++providerCalls;
        return std::make_unique<bahamut::map::StraightLineNavmesh>();
    }
};

TEST_CASE("Zone navmesh loading honors the load flag and skips unflagged zones", "[map][navmesh]")
{
    RecordingLoader loader;

    bahamut::map::ZoneDefinition unloaded;
    unloaded.zoneName    = "sea0Field01";
    unloaded.loadNavMesh = false;
    const std::optional<bahamut::map::NavmeshHandle> unloadedHandle =
        bahamut::map::LoadZoneNavmesh(unloaded, loader);

    bahamut::map::ZoneDefinition loaded = unloaded;
    loaded.loadNavMesh                  = true;
    const std::optional<bahamut::map::NavmeshHandle> loadedHandle =
        bahamut::map::LoadZoneNavmesh(loaded, loader);

    BAHAMUT_REQUIRE(!unloadedHandle.has_value(), "load-nav-mesh gate should skip unflagged zones");
    BAHAMUT_REQUIRE(!loadedHandle.has_value(), "failed flagged-zone load should fall back safely");
    BAHAMUT_REQUIRE(loader.loadCalls == 1, "only the flagged zone should consult the loader");
}

TEST_CASE("Navmesh load failure reporting is throttled per zone", "[map][navmesh]")
{
    RecordingLoader loader;
    BAHAMUT_REQUIRE(loader.ShouldReportFailure("repeated_zone"), "first zone failure should be reportable");
    BAHAMUT_REQUIRE(!loader.ShouldReportFailure("repeated_zone"), "repeated zone failure should be suppressed");
    BAHAMUT_REQUIRE(loader.ShouldReportFailure("other_zone"), "a different zone failure should be reportable");
}

TEST_CASE("Navmesh file loader loads a zone file from its root and routes through it", "[map][navmesh]")
{
    TempDirectory directory;
    WriteBytes(directory.Path() / "r1f1.nav", BuildNavmeshContainer());

    bahamut::map::FileNavmeshLoader       loader(directory.Path());
    const bahamut::map::NavmeshLoadResult result = loader.Load("r1f1");
    BAHAMUT_REQUIRE(result.handle.has_value(), "file loader should load <root>/<zone>.nav: " + result.error);
    BAHAMUT_REQUIRE(result.handle->zoneName == "r1f1", "file loader should preserve the reported zone");
    BAHAMUT_REQUIRE(result.handle->IsLoaded(), "file loader handle should own loaded navigation state");
    BAHAMUT_REQUIRE(result.handle->polygonCount == 2U, "file loader handle should report polygon count");

    std::unique_ptr<bahamut::map::NavmeshProvider>     provider = loader.Provider(*result.handle);
    const bahamut::map::CharacterPosition              start{ 2.000, 7.000, 2.000, 0.000 };
    const bahamut::map::CharacterPosition              end{ 18.000, 7.000, 2.000, 0.000 };
    const std::vector<bahamut::map::CharacterPosition> path = provider->GetPath(start, end, 4.0, 16U);
    BAHAMUT_REQUIRE(!path.empty(), "loaded provider should route through the authored corridor");
    BAHAMUT_REQUIRE(std::abs(path.back().x - 18.0) < 0.001, "loaded provider should reach the corridor endpoint");
    BAHAMUT_REQUIRE(std::abs(path.back().y - 7.0) < 0.001, "loaded provider should retain the corridor height");
}

TEST_CASE("Navmesh file loader failure reports the zone", "[map][navmesh]")
{
    TempDirectory                         directory;
    bahamut::map::FileNavmeshLoader       loader(directory.Path());
    const bahamut::map::NavmeshLoadResult result = loader.Load("missing_zone");

    BAHAMUT_REQUIRE(!result.handle.has_value(), "missing zone navmesh should not return a handle");
    BAHAMUT_REQUIRE(!result.rootMissing, "a missing zone file under an existing directory is a zone failure");
    BAHAMUT_REQUIRE(result.error.find("missing_zone") != std::string::npos, "load failure should report the zone");
}

TEST_CASE("Navmesh file loader flags a missing root and reports it once", "[map][navmesh]")
{
    TempDirectory                         directory;
    const std::filesystem::path           root = directory.Path() / "absent";
    bahamut::map::FileNavmeshLoader       loader(root);
    const bahamut::map::NavmeshLoadResult result = loader.Load("sea0Field01");

    BAHAMUT_REQUIRE(!result.handle.has_value(), "a missing navmesh directory should not return a handle");
    BAHAMUT_REQUIRE(result.rootMissing, "a missing navmesh directory should be reported as the missing root");
    BAHAMUT_REQUIRE(result.error.find(root.string()) != std::string::npos, "the missing-root failure should name the directory");
    BAHAMUT_REQUIRE(loader.ShouldReportMissingRoot(), "the first missing-root report should be allowed");
    BAHAMUT_REQUIRE(!loader.ShouldReportMissingRoot(), "repeated missing-root reports should be suppressed");
}

TEST_CASE("Navmesh file loader marks an unreadable file as a zone failure", "[map][navmesh]")
{
    TempDirectory             directory;
    std::vector<std::uint8_t> bytes = BuildNavmeshContainer();
    bytes[0x10U]                    = 0U;
    WriteBytes(directory.Path() / "broken_zone.nav", bytes);

    bahamut::map::FileNavmeshLoader       loader(directory.Path());
    const bahamut::map::NavmeshLoadResult result = loader.Load("broken_zone");

    BAHAMUT_REQUIRE(!result.handle.has_value(), "an unreadable navmesh file should not return a handle");
    BAHAMUT_REQUIRE(!result.rootMissing, "an unreadable navmesh file is a zone failure, not a missing root");
    BAHAMUT_REQUIRE(result.error.find("broken_zone") != std::string::npos, "unreadable file failure should report the zone");
}

TEST_CASE("Navmesh file loader shares a loaded mesh across loaders", "[map][navmesh]")
{
    TempDirectory directory;
    WriteBytes(directory.Path() / "r1f1.nav", BuildNavmeshContainer());

    bahamut::map::FileNavmeshLoader       first(directory.Path());
    bahamut::map::FileNavmeshLoader       second(directory.Path());
    const bahamut::map::NavmeshLoadResult firstResult  = first.Load("r1f1");
    const bahamut::map::NavmeshLoadResult secondResult = second.Load("r1f1");

    BAHAMUT_REQUIRE(firstResult.handle.has_value(), "first loader should load the zone: " + firstResult.error);
    BAHAMUT_REQUIRE(secondResult.handle.has_value(), "second loader should load the zone: " + secondResult.error);
    BAHAMUT_REQUIRE(firstResult.handle->navmesh != nullptr, "first handle should own a navmesh");
    BAHAMUT_REQUIRE(firstResult.handle->navmesh == secondResult.handle->navmesh, "loaders on the same file should share one loaded mesh");
}

TEST_CASE("Navmesh file loader reloads a regenerated file", "[map][navmesh]")
{
    TempDirectory               directory;
    const std::filesystem::path file = directory.Path() / "r1f1.nav";
    WriteBytes(file, BuildNavmeshContainer());

    bahamut::map::FileNavmeshLoader       first(directory.Path());
    const bahamut::map::NavmeshLoadResult before = first.Load("r1f1");
    BAHAMUT_REQUIRE(before.handle.has_value(), "initial load should succeed: " + before.error);
    BAHAMUT_REQUIRE(before.handle->polygonCount == 2U, "initial mesh should report two polygons");

    NavmeshFixtureOptions options = DefaultFixtureOptions();
    options.tileData              = BuildDetourTile(3);
    options.declaredPolygonCount  = 3U;
    options.tileWorldSize         = 30.0f;
    WriteBytes(file, BuildNavmeshContainer(options));
    // Keep the stamp distinct even if a coarse clock would match the first write.
    std::filesystem::last_write_time(file, std::filesystem::last_write_time(file) + std::chrono::hours(1));

    bahamut::map::FileNavmeshLoader       second(directory.Path());
    const bahamut::map::NavmeshLoadResult after = second.Load("r1f1");
    BAHAMUT_REQUIRE(after.handle.has_value(), "regenerated file should load: " + after.error);
    BAHAMUT_REQUIRE(after.handle->navmesh != before.handle->navmesh, "regenerated file should replace the cached mesh");
    BAHAMUT_REQUIRE(after.handle->polygonCount == 3U, "regenerated file should report the new polygon count");
}

TEST_CASE("Navmesh file loader does not cache failures", "[map][navmesh]")
{
    TempDirectory               directory;
    const std::filesystem::path file  = directory.Path() / "broken_zone.nav";
    std::vector<std::uint8_t>   bytes = BuildNavmeshContainer();
    bytes[0x10U]                      = 0U;
    WriteBytes(file, bytes);

    bahamut::map::FileNavmeshLoader       loader(directory.Path());
    const bahamut::map::NavmeshLoadResult broken = loader.Load("broken_zone");
    BAHAMUT_REQUIRE(!broken.handle.has_value(), "an unreadable navmesh file should not return a handle");

    WriteBytes(file, BuildNavmeshContainer());
    const bahamut::map::NavmeshLoadResult repaired = loader.Load("broken_zone");
    BAHAMUT_REQUIRE(repaired.handle.has_value(), "a repaired file should load after an earlier failure: " + repaired.error);
    BAHAMUT_REQUIRE(repaired.handle->IsLoaded(), "the repaired handle should own loaded navigation state");
}

TEST_CASE("Zone navmesh provider falls back to a straight line", "[map][navmesh]")
{
    RecordingLoader                                loader;
    std::unique_ptr<bahamut::map::NavmeshProvider> provider =
        bahamut::map::ZoneNavmeshProvider(std::nullopt, loader);

    bahamut::map::CharacterPosition start;
    bahamut::map::CharacterPosition end;
    end.x                                                   = 10.000;
    const std::vector<bahamut::map::CharacterPosition> path = provider->GetPath(start, end, 1.0, 20U);

    BAHAMUT_REQUIRE(loader.providerCalls == 0, "fallback should not consult the loader");
    BAHAMUT_REQUIRE(path.size() >= 2U, "fallback provider should return a multi-point path");
    BAHAMUT_REQUIRE(std::abs(path.back().x - 10.0) < 1e-9, "fallback provider should reach the destination");
}

bahamut::map::ZoneRegistry MakeNavigationZoneRegistry(
    std::uint32_t zoneId,
    std::string   zoneName,
    bool          loadNavMesh)
{
    bahamut::map::ZoneDefinition zone;
    zone.id          = zoneId;
    zone.zoneName    = std::move(zoneName);
    zone.loadNavMesh = loadNavMesh;

    bahamut::map::ZoneRegistry registry;
    static_cast<void>(registry.AddZone(std::move(zone)));
    return registry;
}

std::size_t CountLinesContaining(std::string_view text, std::string_view needle)
{
    std::size_t count = 0;
    std::size_t start = 0;
    while (start < text.size())
    {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos)
        {
            end = text.size();
        }
        count += text.substr(start, end - start).find(needle) != std::string_view::npos ? 1U : 0U;
        start = end + 1U;
    }
    return count;
}

TEST_CASE("Navmesh runtime with the flag off skips the loader and uses a straight line", "[map][navmesh]")
{
    constexpr std::uint32_t    zoneId = 128U;
    bahamut::map::ZoneRegistry registry =
        MakeNavigationZoneRegistry(zoneId, "sea0Field01", false);
    auto                           loader     = std::make_unique<RecordingLoader>();
    const RecordingLoader*         loaderView = loader.get();
    bahamut::map::SeededMapRuntime runtime(registry, std::move(loader));

    bahamut::map::CharacterPosition                    start{ 0.000, 3.000, 0.000, 0.000 };
    bahamut::map::CharacterPosition                    end{ 10.000, 8.000, 0.000, 0.000 };
    const std::vector<bahamut::map::CharacterPosition> path =
        runtime.Movement().Navmeshes().ProviderForZone(zoneId).GetPath(start, end, 2.0, 10U);

    const std::optional<bahamut::map::CharacterPosition> snapped =
        runtime.Movement().SnapToGround(zoneId, start);
    BAHAMUT_REQUIRE(loaderView->loadCalls == 0, "flag-off init should not consult the filesystem loader");
    BAHAMUT_REQUIRE(loaderView->providerCalls == 0, "flag-off init should not ask the loader for a provider");
    BAHAMUT_REQUIRE(path.size() == 5U, "flag-off init should use straight-line pathing");
    BAHAMUT_REQUIRE(std::abs(path.back().x - end.x) < 1e-9, "flag-off straight-line path should reach the destination");
    BAHAMUT_REQUIRE(!snapped.has_value(), "flag-off ground snap should retain the caller position");
}

TEST_CASE("Navmesh runtime with a null loader uses the flag-off fallback", "[map][navmesh]")
{
    constexpr std::uint32_t    zoneId = 128U;
    bahamut::map::ZoneRegistry registry =
        MakeNavigationZoneRegistry(zoneId, "sea0Field01", false);
    bahamut::map::SeededMapRuntime runtime(
        registry,
        std::unique_ptr<bahamut::map::NavmeshLoader>{});

    bahamut::map::CharacterPosition start;
    bahamut::map::CharacterPosition end;
    end.x = 4.000;
    const std::vector<bahamut::map::CharacterPosition> path =
        runtime.Movement().Navmeshes().ProviderForZone(zoneId).GetPath(start, end, 2.0, 4U);

    BAHAMUT_REQUIRE(path.size() == 2U, "a null injected loader should substitute the flag-off fallback");
    BAHAMUT_REQUIRE(!runtime.Movement().SnapToGround(zoneId, start).has_value(), "the substituted flag-off provider should retain fallback ground behavior");
}

// Initializes a private log file with default gates, the warning capture and a
// capture sink attached, so a test can observe the level a line used and its
// text. Drain shuts the asynchronous logger down to flush it before the text is
// read. Exit shuts the log down again, detaches the warning capture, restores the
// previous log settings, and removes the log directory.
class WarningCaptureLogScope
{
public:
    explicit WarningCaptureLogScope(std::string_view fileName)
    : previousSettings_(bahamut::common::ActiveLogSettings())
    {
        bahamut::common::SetActiveLogSettings(bahamut::common::LogSettings{});
        bahamut::common::InitializeLog("testsvc", (logDirectory_.Path() / std::string(fileName)).string());
        bahamut::common::SetPattern(bahamut::common::ActiveLogSettings().pattern);
        bahamut::common::InstallWarningCapture();
        bahamut::common::ResetWarningCapture();
        capture_.emplace();
    }

    ~WarningCaptureLogScope()
    {
        bahamut::common::ShutdownLog();
        bahamut::common::UninstallWarningCapture();
        bahamut::common::SetActiveLogSettings(previousSettings_);
    }

    WarningCaptureLogScope(const WarningCaptureLogScope&)            = delete;
    WarningCaptureLogScope& operator=(const WarningCaptureLogScope&) = delete;

    [[nodiscard]] std::string Drain()
    {
        bahamut::common::ShutdownLog();
        return capture_->Text();
    }

private:
    TempDirectory                            logDirectory_;
    bahamut::common::LogSettings             previousSettings_;
    std::optional<bahamut::test::LogCapture> capture_;
};

TEST_CASE("Navmesh runtime logs missing meshes once across reloads", "[map][navmesh]")
{
    constexpr std::uint32_t    firstZoneId    = 193U;
    constexpr std::string_view firstZoneName  = "ocn0Battle02";
    constexpr std::uint32_t    secondZoneId   = 128U;
    constexpr std::string_view secondZoneName = "sea0Field01";

    TempDirectory              directory;
    WarningCaptureLogScope     logScope("missing-meshes.log");
    bahamut::map::ZoneRegistry registry;
    static_cast<void>(registry.AddZone(bahamut::map::ZoneDefinition{
        .id = firstZoneId, .zoneName = std::string(firstZoneName), .loadNavMesh = true }));
    static_cast<void>(registry.AddZone(bahamut::map::ZoneDefinition{
        .id = secondZoneId, .zoneName = std::string(secondZoneName), .loadNavMesh = true }));
    auto                                   loader     = std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path());
    const bahamut::map::FileNavmeshLoader* loaderView = loader.get();
    bahamut::map::SeededMapRuntime         runtime(
        registry,
        std::move(loader));

    const bahamut::map::ZoneDefinition* firstZone  = registry.GetZone(firstZoneId);
    const bahamut::map::ZoneDefinition* secondZone = registry.GetZone(secondZoneId);
    BAHAMUT_REQUIRE((firstZone != nullptr && secondZone != nullptr), "reload proof zones should remain registered");

    static_cast<void>(bahamut::map::LoadZoneNavmesh(*firstZone, *loaderView));
    static_cast<void>(bahamut::map::LoadZoneNavmesh(*secondZone, *loaderView));
    static_cast<void>(bahamut::map::LoadZoneNavmesh(*firstZone, *loaderView));
    static_cast<void>(bahamut::map::LoadZoneNavmesh(*secondZone, *loaderView));

    const std::string afterText   = logScope.Drain();
    const std::size_t firstAfter  = CountLinesContaining(afterText, firstZoneName);
    const std::size_t secondAfter = CountLinesContaining(afterText, secondZoneName);
    BAHAMUT_REQUIRE(firstAfter == 1U, "the composed loader should log once across repeated first-zone loads");
    BAHAMUT_REQUIRE(secondAfter == 1U, "interleaved second-zone loads should retain their own log throttle");
}

bool WaitForWarningCaptureWrites(std::size_t expected)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
    while (bahamut::common::WarningOrErrorWriteCount() < expected &&
           std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return bahamut::common::WarningOrErrorWriteCount() >= expected;
}

TEST_CASE("Navmesh loader logs a missing root once without a warning", "[map][navmesh]")
{
    TempDirectory                   directory;
    const std::filesystem::path     root = directory.Path() / "absent";
    bahamut::map::FileNavmeshLoader loader(root);
    bahamut::map::ZoneDefinition    firstZone;
    firstZone.zoneName                      = "sea0Field01";
    firstZone.loadNavMesh                   = true;
    bahamut::map::ZoneDefinition secondZone = firstZone;
    secondZone.zoneName                     = "ocn0Battle02";

    WarningCaptureLogScope                           logScope("missing-root.log");
    const std::optional<bahamut::map::NavmeshHandle> firstHandle  = bahamut::map::LoadZoneNavmesh(firstZone, loader);
    const std::optional<bahamut::map::NavmeshHandle> secondHandle = bahamut::map::LoadZoneNavmesh(secondZone, loader);
    static_cast<void>(bahamut::map::LoadZoneNavmesh(firstZone, loader));

    // A probe warning proves the warning capture is live and orders after any earlier
    // warning, so the first captured line exposes a wrongly leveled absence.
    ShowWarningFmt("navmesh missing-root probe");

    BAHAMUT_REQUIRE((!firstHandle.has_value() && !secondHandle.has_value()), "a missing navmesh directory should fall back to no handle");
    BAHAMUT_REQUIRE(WaitForWarningCaptureWrites(1U), "the probe warning should reach the warningCapture");
    // The probe is queued after every earlier line and the worker is single, so
    // the earlier lines have reached the capture sink once the probe is seen.
    BAHAMUT_REQUIRE(CountLinesContaining(logScope.Drain(), root.string()) == 1U, "a missing navmesh directory should be logged once per loader");
    BAHAMUT_REQUIRE((bahamut::common::WarningOrErrorWriteCount() == 1U && bahamut::common::FirstCapturedLine().find("missing-root probe") != std::string::npos), "a missing navmesh directory must not log at warning level");
}

TEST_CASE("Navmesh loader logs a warning naming the zone for an unreadable mesh", "[map][navmesh]")
{
    TempDirectory             directory;
    std::vector<std::uint8_t> bytes = BuildNavmeshContainer();
    bytes[0x10U]                    = 0U;
    WriteBytes(directory.Path() / "sea0Field01.nav", bytes);

    bahamut::map::FileNavmeshLoader loader(directory.Path());
    bahamut::map::ZoneDefinition    zone;
    zone.zoneName    = "sea0Field01";
    zone.loadNavMesh = true;

    WarningCaptureLogScope                           logScope("unreadable-mesh.log");
    const std::optional<bahamut::map::NavmeshHandle> handle = bahamut::map::LoadZoneNavmesh(zone, loader);

    BAHAMUT_REQUIRE(!handle.has_value(), "an unreadable navmesh should fall back to no handle");
    BAHAMUT_REQUIRE(WaitForWarningCaptureWrites(1U), "an unreadable navmesh file should log at warning level");
    BAHAMUT_REQUIRE(bahamut::common::FirstCapturedLine().find("sea0Field01") != std::string::npos, "the navmesh warning should name the zone");
}

void SeedMobPursuit(
    bahamut::map::MapRuntime&              runtime,
    std::uint32_t                          zoneId,
    const bahamut::map::CharacterPosition& start,
    const bahamut::map::CharacterPosition& target)
{
    constexpr std::uint32_t pursuerActorId = 0x700U;
    constexpr std::uint32_t targetActorId  = 0x701U;

    bahamut::map::MobState& pursuer = runtime.Mobs().GetOrCreate(pursuerActorId);
    pursuer.actorId                 = pursuerActorId;
    pursuer.zoneId                  = zoneId;
    pursuer.position                = start;
    pursuer.homePosition            = start;
    pursuer.currentAIState          = bahamut::map::MobAIState::Engaged;
    pursuer.lastTickMillis          = 1000U;
    // Bodies sized so the melee stop ring (both radii plus the stop gap) sits
    // 2.8y out, the distance these route fixtures were laid out for.
    pursuer.bodyRadius = 1.15;
    pursuer.enmity.AddEnmity(targetActorId, 100.0);

    bahamut::map::MobState& targetState = runtime.Mobs().GetOrCreate(targetActorId);
    targetState.actorId                 = targetActorId;
    targetState.zoneId                  = zoneId;
    targetState.position                = target;
    targetState.homePosition            = target;
    targetState.bodyRadius              = 1.15;
}

TEST_CASE("Runtime mob tick follows the composed navmesh and the flag-off mob stays straight-line", "[map][navmesh]")
{
    constexpr std::uint32_t               zoneId = 141U;
    const bahamut::map::CharacterPosition start{ 2.000, 20.000, 2.000, 0.500 };
    const bahamut::map::CharacterPosition target{ 18.000, 20.000, 2.000, 0.500 };

    TempDirectory directory;
    WriteBytes(directory.Path() / "sea0Field01a.nav", BuildNavmeshContainer());

    bahamut::map::ZoneRegistry loadedRegistry =
        MakeNavigationZoneRegistry(zoneId, "sea0Field01a", true);
    bahamut::map::SeededMapRuntime loadedRuntime(
        loadedRegistry,
        std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    SeedMobPursuit(loadedRuntime, zoneId, start, target);
    loadedRuntime.TickMobs(2000U);

    bahamut::map::ZoneRegistry fallbackRegistry =
        MakeNavigationZoneRegistry(zoneId, "sea0Field01a", false);
    bahamut::map::SeededMapRuntime fallbackRuntime(fallbackRegistry);
    SeedMobPursuit(fallbackRuntime, zoneId, start, target);
    fallbackRuntime.TickMobs(2000U);

    const bahamut::map::MobState* loaded   = loadedRuntime.Mobs().Get(0x700U);
    const bahamut::map::MobState* fallback = fallbackRuntime.Mobs().Get(0x700U);
    BAHAMUT_REQUIRE((loaded != nullptr && fallback != nullptr), "the production mob tick should retain both pursuers");
    BAHAMUT_REQUIRE(std::abs(loaded->position.y - 7.0) < 0.001, "the production mob tick should follow and snap to the authored corridor");
    BAHAMUT_REQUIRE(std::abs(fallback->position.y - start.y) < 0.001, "the flag-off production mob tick should remain straight-line");
    BAHAMUT_REQUIRE((loaded->position.x > start.x && fallback->position.x > start.x), "both production paths should advance toward the target");
}

TEST_CASE("Navmesh runtime with a valid mesh routes and snaps through Detour", "[map][navmesh]")
{
    constexpr std::uint32_t zoneId = 141U;
    TempDirectory           directory;
    WriteBytes(directory.Path() / "sea0Field01a.nav", BuildNavmeshContainer());

    bahamut::map::ZoneRegistry registry =
        MakeNavigationZoneRegistry(zoneId, "sea0Field01a", true);
    bahamut::map::SeededMapRuntime runtime(
        registry,
        std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));

    const bahamut::map::CharacterPosition              start{ 2.000, 20.000, 2.000, 0.500 };
    const bahamut::map::CharacterPosition              end{ 18.000, 20.000, 2.000, 0.500 };
    const std::vector<bahamut::map::CharacterPosition> path =
        runtime.Movement().Navmeshes().ProviderForZone(zoneId).GetPath(start, end, 4.0, 16U);
    const std::optional<bahamut::map::CharacterPosition> snapped =
        runtime.Movement().SnapToGround(zoneId, { 4.000, 100.000, 4.000, 0.500 });

    BAHAMUT_REQUIRE(!path.empty(), "composed Detour provider should answer a path query");
    BAHAMUT_REQUIRE(std::abs(path.back().x - end.x) < 0.001, "composed Detour path should reach the fixture endpoint");
    BAHAMUT_REQUIRE(std::abs(path.back().y - 7.0) < 0.001, "composed Detour path should preserve the fixture height");
    BAHAMUT_REQUIRE(snapped.has_value(), "composed Detour provider should answer ground snap");
    BAHAMUT_REQUIRE((snapped.has_value() && std::abs(snapped->y - 7.0) < 0.001), "composed Detour ground snap should return polygon height");
    BAHAMUT_REQUIRE((snapped.has_value() && std::abs(snapped->rotation - 0.5) < 1e-9), "composed Detour ground snap should preserve rotation");
}

constexpr std::uint32_t kMovementZoneId   = 141U;
constexpr std::uint32_t kMovementActorId  = 0x700U;
constexpr std::uint32_t kMovementTargetId = 0x701U;

NavmeshFixtureOptions UFixtureOptions(unsigned short quadWidth = 10U)
{
    NavmeshFixtureOptions options = DefaultFixtureOptions();
    options.tileData              = BuildUDetourTile(quadWidth);
    options.declaredPolygonCount  = 7U;
    options.maxPolys              = 8U;
    options.tileWorldSize         = static_cast<float>(quadWidth * 3U);
    options.tileBoundsZ           = options.tileWorldSize;
    return options;
}

NavmeshFixtureOptions SurfaceClampFixtureOptions()
{
    auto options                     = DefaultFixtureOptions();
    options.tileData                 = BuildDetourTile(2, false, true);
    options.declaredOffMeshLinkCount = 1U;
    return options;
}

bahamut::common::NavmeshPathCorridor QueryMovementFixture(
    const std::filesystem::path&           file,
    const bahamut::map::CharacterPosition& start,
    const bahamut::map::CharacterPosition& target)
{
    std::string error;
    const auto  mesh = bahamut::common::DetourNavmesh::LoadFromFile(file, error);
    INFO(error);
    REQUIRE(mesh != nullptr);
    return mesh->FindPathCorridor(
        { static_cast<float>(start.x), static_cast<float>(start.y), static_cast<float>(start.z) },
        { static_cast<float>(target.x), static_cast<float>(target.y), static_cast<float>(target.z) },
        { 4.0f, 8.0f, 4.0f });
}

void CheckMovementPosition(
    const bahamut::map::CharacterPosition& actual,
    const bahamut::map::CharacterPosition& expected)
{
    CHECK(std::abs(actual.x - expected.x) < 1e-4);
    CHECK(std::abs(actual.y - expected.y) < 1e-4);
    CHECK(std::abs(actual.z - expected.z) < 1e-4);
}

void RequireMovementPath(
    const bahamut::map::MapRuntime&                     runtime,
    const bahamut::map::CharacterPosition&              start,
    const bahamut::map::CharacterPosition&              target,
    const std::vector<bahamut::map::CharacterPosition>& expected)
{
    const std::vector<bahamut::map::CharacterPosition> path = runtime.Movement().Navmeshes().ProviderForZone(kMovementZoneId).GetPath(start, target, 0.0, std::numeric_limits<std::size_t>::max());
    REQUIRE(path.size() == expected.size());
    for (std::size_t index = 0U; index < expected.size(); ++index)
    {
        REQUIRE(std::abs(path[index].x - expected[index].x) < 1e-4);
        REQUIRE(std::abs(path[index].y - expected[index].y) < 1e-4);
        REQUIRE(std::abs(path[index].z - expected[index].z) < 1e-4);
    }
}

void RequireURoute(
    const std::filesystem::path&    file,
    const bahamut::map::MapRuntime& runtime)
{
    const bahamut::map::CharacterPosition start{ 8.0, 7.0, 5.0, 0.0 };
    const bahamut::map::CharacterPosition target{ 8.0, 7.0, 25.0, 0.0 };
    const auto                            corridor = QueryMovementFixture(file, start, target);
    REQUIRE(corridor.found);
    REQUIRE_FALSE(corridor.partial);
    REQUIRE(corridor.corridor.size() == 7U);
    REQUIRE(corridor.points.size() == 4U);
    REQUIRE(Near(corridor.points.front().x, 8.0f));
    REQUIRE(Near(corridor.points.front().z, 5.0f));
    REQUIRE(Near(corridor.points[1].x, 20.0f));
    REQUIRE(Near(corridor.points[1].z, 10.0f));
    REQUIRE(Near(corridor.points[2].x, 20.0f));
    REQUIRE(Near(corridor.points[2].z, 20.0f));
    REQUIRE(Near(corridor.points.back().x, 8.0f));
    REQUIRE(Near(corridor.points.back().z, 25.0f));
    RequireMovementPath(runtime, start, target, { { 20.0, 7.0, 10.0, 0.0 }, { 20.0, 7.0, 20.0, 0.0 }, target });
}

void RequireSurfaceClampRoute(
    const std::filesystem::path&    file,
    const bahamut::map::MapRuntime& runtime)
{
    const bahamut::map::CharacterPosition start{ 10.0, 7.0, 5.0, 0.0 };
    const bahamut::map::CharacterPosition target{ 15.0, 7.0, 5.0, 0.0 };
    const auto                            corridor = QueryMovementFixture(file, start, target);
    REQUIRE(corridor.found);
    REQUIRE_FALSE(corridor.partial);
    REQUIRE(corridor.corridor.size() == 3U);
    // The corridor uses an off-mesh link, while surface movement stops at its wall.
    RequireMovementPath(runtime, start, target, { { 5.0, 7.0, 5.0, 0.0 }, target });
    const auto surface = runtime.Movement().Navmeshes().ProviderForZone(kMovementZoneId).MoveAlongSurface(start, target);
    REQUIRE(surface.has_value());
    CheckMovementPosition(*surface, start);
}

std::uint32_t MovementUInt32(const bahamut::protocol::SubPacket& packet, std::size_t offset)
{
    REQUIRE(packet.payload.size() >= offset + 4U);
    return static_cast<std::uint32_t>(packet.payload[offset]) |
           (static_cast<std::uint32_t>(packet.payload[offset + 1U]) << 8U) |
           (static_cast<std::uint32_t>(packet.payload[offset + 2U]) << 16U) |
           (static_cast<std::uint32_t>(packet.payload[offset + 3U]) << 24U);
}

std::uint16_t MovementUInt16(const bahamut::protocol::SubPacket& packet, std::size_t offset)
{
    REQUIRE(packet.payload.size() >= offset + 2U);
    return static_cast<std::uint16_t>(packet.payload[offset]) |
           static_cast<std::uint16_t>(packet.payload[offset + 1U] << 8U);
}

float MovementFloat(const bahamut::protocol::SubPacket& packet, std::size_t offset)
{
    return std::bit_cast<float>(MovementUInt32(packet, offset));
}

std::vector<const bahamut::protocol::SubPacket*> MovementPackets(
    const std::vector<bahamut::protocol::SubPacket>& sends,
    std::uint16_t                                    opcode = 0x00CFU)
{
    std::vector<const bahamut::protocol::SubPacket*> packets;
    for (const auto& packet : sends)
    {
        if (packet.header.sourceId == kMovementActorId && packet.GameOpcode() == opcode)
        {
            packets.push_back(&packet);
        }
    }
    return packets;
}

void RequireMovementPacket(
    const std::vector<bahamut::protocol::SubPacket>& sends,
    const bahamut::map::CharacterPosition&           expected,
    std::uint16_t                                    state)
{
    const auto packets = MovementPackets(sends);
    REQUIRE(packets.size() == 1U);
    CHECK(Near(MovementFloat(*packets.front(), 0x08U), static_cast<float>(expected.x)));
    CHECK(Near(MovementFloat(*packets.front(), 0x0CU), static_cast<float>(expected.y)));
    CHECK(Near(MovementFloat(*packets.front(), 0x10U), static_cast<float>(expected.z)));
    CHECK(MovementUInt16(*packets.front(), 0x18U) == state);
}

bahamut::map::MobState& RegisterMovementAmbient(
    bahamut::map::MapRuntime&              runtime,
    const bahamut::map::CharacterPosition& home)
{
    const auto definitions = bahamut::test::ProductionActorSpawnDefinitions(166U);
    REQUIRE_FALSE(definitions.empty());
    bahamut::map::AmbientMobSpawn spawn;
    spawn.bnpcId             = 973U;
    spawn.spawn              = definitions.front();
    spawn.spawn.actorId      = kMovementActorId;
    spawn.spawn.actorNumber  = kMovementActorId & 0xFFFFU;
    spawn.spawn.zoneId       = kMovementZoneId;
    spawn.spawn.zoneName     = "sea0Field01a";
    spawn.spawn.position     = home;
    spawn.spawn.battleKind   = bahamut::map::ScriptActorBattleKind::HostileBattleNpc;
    spawn.poolOverrides.hp   = 100U;
    spawn.poolOverrides.mp   = 4U;
    spawn.respawnTimeSeconds = 1U;
    runtime.SetAmbientMobSpawns({ std::move(spawn) });
    auto* mob = runtime.Mobs().Get(kMovementActorId);
    REQUIRE(mob != nullptr);
    return runtime.Mobs().GetOrCreate(kMovementActorId);
}

void SeedMovementPursuit(
    bahamut::map::MapRuntime&              runtime,
    const bahamut::map::CharacterPosition& start,
    const bahamut::map::CharacterPosition& target)
{
    SeedMobPursuit(runtime, kMovementZoneId, start, target);
    auto& mob     = runtime.Mobs().GetOrCreate(kMovementActorId);
    mob.isHostile = true;
    mob.hp = mob.hpMax = 100U;
    auto& targetMob    = runtime.Mobs().GetOrCreate(kMovementTargetId);
    targetMob.hp = targetMob.hpMax = 100U;
}

class FixtureCurrentDirectory final
{
public:
    FixtureCurrentDirectory(const std::filesystem::path& path, std::error_code& restoreError)
    : previous_(std::filesystem::current_path())
    , restoreError_(restoreError)
    {
        std::filesystem::current_path(path);
    }

    ~FixtureCurrentDirectory()
    {
        std::filesystem::current_path(previous_, restoreError_);
    }

private:
    std::filesystem::path previous_;
    std::error_code&      restoreError_;
};

class MovementAttackRuntime final : public bahamut::map::IMapLuaRuntime
{
public:
    [[nodiscard]] bahamut::map::MapLuaRuntimeStatus CallPlayerHook(
        bahamut::map::MapLuaHookKind hook,
        bahamut::map::MapSession&    session,
        std::uint32_t                zoneId,
        std::string_view             zoneName) override
    {
        ++playerHooks;
        bahamut::map::MapLuaRuntimeStatus status;
        status.hook        = hook;
        status.sessionId   = session.sessionId;
        status.characterId = session.ActorId();
        status.zoneId      = zoneId;
        status.zoneName    = zoneName;
        status.executed    = true;
        return status;
    }

    [[nodiscard]] bahamut::map::MapLuaRuntimeStatus FireMobBattleCommand(
        const bahamut::map::MobState&             mob,
        std::uint32_t                             zoneId,
        std::string_view                          zoneName,
        const bahamut::map::BattleCommandRequest& request,
        const bahamut::map::BattleCommandDispatchStats&) override
    {
        requests.push_back(request);
        bahamut::map::MapLuaRuntimeStatus status;
        status.hook        = bahamut::map::MapLuaHookKind::BattleCommand;
        status.characterId = mob.actorId;
        status.zoneId      = zoneId;
        status.zoneName    = zoneName;
        status.executed    = true;
        bahamut::map::MapLuaRuntimeAction row;
        row.kind          = bahamut::map::MapLuaRuntimeActionKind::PushActionResult;
        row.targetActorId = request.targetActorId;
        row.actionAmount  = 7U;
        status.runtimeActions.push_back(row);
        return status;
    }

    std::size_t                                     playerHooks = 0U;
    std::vector<bahamut::map::BattleCommandRequest> requests;
};

struct MovementProviderCalls
{
    std::size_t paths     = 0U;
    std::size_t snaps     = 0U;
    double      stepSize  = -1.0;
    std::size_t maxPoints = 0U;
};

class FixedMovementProvider final : public bahamut::map::NavmeshProvider
{
public:
    FixedMovementProvider(
        std::vector<bahamut::map::CharacterPosition> path,
        std::shared_ptr<MovementProviderCalls>       calls)
    : path_(std::move(path))
    , calls_(std::move(calls))
    {
    }

    [[nodiscard]] std::vector<bahamut::map::CharacterPosition> GetPath(
        const bahamut::map::CharacterPosition&,
        const bahamut::map::CharacterPosition&,
        double      stepSize,
        std::size_t maxPoints) const override
    {
        ++calls_->paths;
        calls_->stepSize  = stepSize;
        calls_->maxPoints = maxPoints;
        auto path         = path_;
        path.resize(std::min(path.size(), maxPoints));
        return path;
    }

    [[nodiscard]] std::optional<bahamut::map::CharacterPosition> SnapToGround(
        const bahamut::map::CharacterPosition&) const override
    {
        ++calls_->snaps;
        return std::nullopt;
    }

private:
    std::vector<bahamut::map::CharacterPosition> path_;
    std::shared_ptr<MovementProviderCalls>       calls_;
};

class FixedMovementLoader final : public bahamut::map::NavmeshLoader
{
public:
    FixedMovementLoader(
        std::vector<bahamut::map::CharacterPosition> path,
        std::shared_ptr<MovementProviderCalls>       calls)
    : path_(std::move(path))
    , calls_(std::move(calls))
    {
    }

    [[nodiscard]] bahamut::map::NavmeshLoadResult Load(std::string_view zoneName) const override
    {
        bahamut::map::NavmeshHandle handle;
        handle.zoneName = zoneName;
        return { std::move(handle), {} };
    }

    [[nodiscard]] std::unique_ptr<bahamut::map::NavmeshProvider> Provider(
        const bahamut::map::NavmeshHandle&) const override
    {
        return std::make_unique<FixedMovementProvider>(path_, calls_);
    }

private:
    std::vector<bahamut::map::CharacterPosition> path_;
    std::shared_ptr<MovementProviderCalls>       calls_;
};

// Seeds a stationary ambient mob whose last tick and roam wait both date from 1000,
// so a 60000 tick is long past eligibility and starts selection bucket 12.
bahamut::map::MobState& PrepareRoamClockMob(
    bahamut::map::MapRuntime& runtime,
    bahamut::map::MobAIState  aiState)
{
    auto& mob = RegisterMovementAmbient(runtime, { 2.0, 7.0, 1.0, 0.0 });
    REQUIRE(mob.registrationGeneration == 1U);
    REQUIRE(mob.roamRadius == 10.0);
    REQUIRE(mob.movementSpeed == 5.0);
    REQUIRE_FALSE(mob.noMove);
    REQUIRE(mob.owningSessionId == 0U);
    REQUIRE(mob.owningContentAreaId == 0U);
    REQUIRE(mob.enmity.Size() == 0U);
    mob.currentAIState = aiState;
    mob.roamDestination.reset();
    mob.movementStepCount = 0U;
    mob.lastSentRotation.reset();
    mob.position.rotation = 0.0;
    mob.lastTickMillis    = 1000U;
    mob.roamSelectionStep = bahamut::map::MobRoamStepIndex(1000U);
    mob.nextRoamMillis    = 1000U + bahamut::map::MobRoamWaitMs(kMovementActorId, 1000U);
    REQUIRE(*mob.roamSelectionStep == 0U);
    REQUIRE(mob.nextRoamMillis == 21326U);
    return mob;
}

// Runs the real selector on a copy of the pending mob to learn its 60000 destination.
bahamut::map::CharacterPosition SelectedRoamDestination(const bahamut::map::MobState& pending)
{
    bahamut::map::MobState oracle = pending;
    REQUIRE(bahamut::map::MobStateMachine{}.Update(oracle, 60000U));
    REQUIRE(oracle.currentAIState == bahamut::map::MobAIState::Roam);
    REQUIRE(oracle.roamDestination.has_value());
    REQUIRE(oracle.roamSelectionStep.has_value());
    REQUIRE(*oracle.roamSelectionStep == 12U);
    REQUIRE(oracle.lastTickMillis == 60000U);
    REQUIRE(oracle.nextRoamMillis == 21326U);
    const bahamut::map::CharacterPosition destination = *oracle.roamDestination;
    const double                          distance    = std::hypot(destination.x - pending.position.x, destination.z - pending.position.z);
    REQUIRE(distance > 0.2);
    REQUIRE(distance <= pending.roamRadius);
    CHECK(std::abs(distance - 9.643) < 0.001);
    return destination;
}

void RequireNewTripStartsAtSelection(
    bahamut::map::MapRuntime&              runtime,
    bahamut::map::MobState&                mob,
    const bahamut::map::CharacterPosition& start)
{
    const bahamut::map::CharacterPosition destination     = SelectedRoamDestination(mob);
    const auto                            requireSelected = [&](std::uint64_t now)
    {
        CAPTURE(now);
        const auto tick = runtime.TickMobAt(kMovementActorId, now);
        REQUIRE(tick.Succeeded());
        CheckMovementPosition(mob.position, start);
        REQUIRE(mob.roamDestination.has_value());
        CheckMovementPosition(*mob.roamDestination, destination);
        CHECK(mob.currentAIState == bahamut::map::MobAIState::Roam);
        REQUIRE(mob.roamSelectionStep.has_value());
        CHECK(*mob.roamSelectionStep == 12U);
        CHECK(mob.lastTickMillis == now);
        CHECK(mob.nextRoamMillis == 21326U);
        CHECK(mob.movementStepCount == 0U);
        CHECK(mob.registrationGeneration == 1U);
        CHECK(MovementPackets(tick.clientSends).empty());
    };
    // The 59 s the mob stood still is not travel time for the trip it just chose.
    requireSelected(60000U);
    requireSelected(60000U);

    const auto step = runtime.TickMobAt(kMovementActorId, 60100U);
    REQUIRE(step.Succeeded());
    // 100 ms at the 2y/s walk.
    const double                    distance = std::hypot(destination.x - start.x, destination.z - start.z);
    bahamut::map::CharacterPosition expected = start;
    expected.x += (destination.x - start.x) * (0.2 / distance);
    expected.z += (destination.z - start.z) * (0.2 / distance);
    CheckMovementPosition(mob.position, expected);
    REQUIRE(mob.roamDestination.has_value());
    CheckMovementPosition(*mob.roamDestination, destination);
    CHECK(mob.currentAIState == bahamut::map::MobAIState::Roam);
    REQUIRE(mob.roamSelectionStep.has_value());
    CHECK(*mob.roamSelectionStep == 12U);
    CHECK(mob.lastTickMillis == 60100U);
    CHECK(mob.nextRoamMillis == 21326U);
    CHECK(mob.movementStepCount == 1U);
    CHECK(mob.registrationGeneration == 1U);
    RequireMovementPacket(step.clientSends, expected, 1U);
}

} // namespace

TEST_CASE("Navmesh movement stays on the surface around an obstacle", "[map][navmesh]")
{
    TempDirectory directory;
    const auto    file = directory.Path() / "sea0Field01a.nav";
    WriteBytes(file, BuildNavmeshContainer(UFixtureOptions()));
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    const bahamut::map::CharacterPosition start{ 8.000, 7.000, 5.000, 0.000 };
    const bahamut::map::CharacterPosition target{ 8.000, 7.000, 25.000, 0.000 };
    RequireURoute(file, runtime);
    SeedMovementPursuit(runtime, start, target);
    auto& mob                   = runtime.Mobs().GetOrCreate(kMovementActorId);
    mob.noAutoAttack            = true;
    bool        reachedRightArm = false;
    std::string error;
    const auto  mesh = bahamut::common::DetourNavmesh::LoadFromFile(file, error);
    REQUIRE(mesh != nullptr);
    for (std::uint64_t now = 1200U; now <= 10000U; now += 200U)
    {
        CAPTURE(now);
        REQUIRE(runtime.TickMobAt(kMovementActorId, now).Succeeded());
        const auto floor = mesh->FindNearestPolygon(
            { static_cast<float>(mob.position.x), static_cast<float>(mob.position.y), static_cast<float>(mob.position.z) },
            { 4.000f, 8.000f, 4.000f });
        REQUIRE(floor.has_value());
        CheckMovementPosition(mob.position, { floor->point.x, floor->point.y, floor->point.z, 0.000 });
        reachedRightArm = reachedRightArm || mob.position.x >= 20.0 - 1e-4;
    }
    CHECK(reachedRightArm);
    CHECK(mob.position.z > 20.0);

    const auto edge = mesh->MoveAlongSurface(
        { 25.000f, 7.000f, 15.000f }, { 35.000f, 7.000f, 15.000f }, { 4.000f, 8.000f, 4.000f });
    REQUIRE(edge.has_value());
    CHECK(Near(edge->x, 30.000f));
    CHECK(Near(edge->y, 7.000f));
    CHECK(Near(edge->z, 15.000f));
}

TEST_CASE("Navmesh steps project boundary poses only with a loaded mesh", "[map][navmesh]")
{
    bool loaded = true;
    SECTION("loaded mesh constrains the first step")
    {
    }
    SECTION("no mesh preserves straight movement")
    {
        loaded = false;
    }
    TempDirectory directory;
    WriteBytes(directory.Path() / "sea0Field01a.nav", BuildNavmeshContainer());
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", loaded);
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    const bahamut::map::CharacterPosition start{ 2.000, 7.000, -1.000, 0.000 };
    const bahamut::map::CharacterPosition goal{ 18.000, 7.000, 2.000, 0.000 };
    SeedMovementPursuit(runtime, start, goal);
    auto& mob        = runtime.Mobs().GetOrCreate(kMovementActorId);
    mob.noAutoAttack = true;
    const auto tick  = runtime.TickMobAt(kMovementActorId, 1100U);
    if (loaded)
    {
        CheckMovementPosition(mob.position, { 2.000, 7.000, 0.000, 0.000 });
    }
    else
    {
        const double length = std::hypot(16.0, 3.0);
        CheckMovementPosition(mob.position, { 2.0 + 8.0 / length, 7.000, -1.0 + 1.5 / length, 0.000 });
    }
    RequireMovementPacket(tick.clientSends, mob.position, loaded ? 0U : 2U);
    if (loaded)
    {
        REQUIRE(mob.movementRetryGoal.has_value());
        CHECK(mob.movementStepCount == 0U);
        CHECK(mob.currentAIState == bahamut::map::MobAIState::Engaged);
        const auto waiting = runtime.TickMobAt(kMovementActorId, 1101U);
        CHECK(MovementPackets(waiting.clientSends).empty());
        CHECK(mob.movementRetryAfterMillis == 2100U);
    }
}

TEST_CASE("Navmesh partial acceptance is bounded by the requested goal", "[map][navmesh]")
{
    double goalX    = 10.500;
    double goalY    = 7.000;
    double stopRing = 0.0;
    bool   accepted = true;
    SECTION("near partial endpoint")
    {
    }
    SECTION("inclusive one yalm bound")
    {
        goalX = 11.000;
    }
    SECTION("far partial endpoint")
    {
        goalX    = 11.001;
        accepted = false;
    }
    SECTION("vertical separation has its own inclusive bound")
    {
        goalY = 8.000;
    }
    SECTION("excess vertical separation is rejected")
    {
        goalY    = 8.001;
        accepted = false;
    }
    SECTION("caller stop ring accepts a farther horizontal partial")
    {
        goalX    = 12.500;
        stopRing = 2.500;
    }
    SECTION("caller stop ring cannot expand the vertical bound")
    {
        goalX    = 12.500;
        goalY    = 8.001;
        stopRing = 2.500;
        accepted = false;
    }
    TempDirectory directory;
    auto          options = DefaultFixtureOptions();
    options.tileData      = BuildDetourTile(2, false);
    const auto file       = directory.Path() / "sea0Field01a.nav";
    WriteBytes(file, BuildNavmeshContainer(options));
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    const bahamut::map::CharacterPosition start{ 2.000, 7.000, 2.000, 0.000 };
    const bahamut::map::CharacterPosition goal{ goalX, goalY, 2.000, 0.000 };
    const auto                            corridor = QueryMovementFixture(file, start, goal);
    REQUIRE(corridor.found);
    REQUIRE(corridor.partial);
    const auto path = runtime.Movement().Navmeshes().ProviderForZone(kMovementZoneId).GetPathInRange(start, goal, 0.0, 64U, stopRing);
    REQUIRE(path.empty() == !accepted);
    if (accepted)
    {
        CheckMovementPosition(path.back(), { 10.000, 7.000, 2.000, 0.000 });
    }
}

TEST_CASE("Navmesh exhausted partial pursuit waits before requerying", "[map][navmesh]")
{
    TempDirectory directory;
    auto          options = DefaultFixtureOptions();
    options.tileData      = BuildDetourTile(2, false);
    WriteBytes(directory.Path() / "sea0Field01a.nav", BuildNavmeshContainer(options));
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    const bahamut::map::CharacterPosition start{ 2.000, 7.000, 2.000, 0.000 };
    const bahamut::map::CharacterPosition goal{ 10.750, 7.000, 2.000, 0.000 };
    SeedMovementPursuit(runtime, start, goal);
    // A fixed-spell caster between casts holds its caster ring.
    auto& mob          = runtime.Mobs().GetOrCreate(kMovementActorId);
    mob.isCaster       = true;
    mob.spellId        = 27313U;
    mob.nextCastMs     = 1000000U;
    mob.standbackRange = 0.0;
    mob.noAutoAttack   = true;
    const auto arrival = runtime.TickMobAt(kMovementActorId, 21000U);
    CheckMovementPosition(mob.position, { 10.000, 7.000, 2.000, 0.000 });
    RequireMovementPacket(arrival.clientSends, mob.position, 0U);
    REQUIRE(mob.movementRetryGoal.has_value());
    CHECK(mob.movementRetryAfterMillis == 22000U);
    for (const std::uint64_t now : { 21001U, 21500U, 21999U })
    {
        const auto waiting = runtime.TickMobAt(kMovementActorId, now);
        CheckMovementPosition(mob.position, { 10.000, 7.000, 2.000, 0.000 });
        CHECK(mob.movementRetryAfterMillis == 22000U);
        CHECK(MovementPackets(waiting.clientSends).empty());
    }
    const auto retry = runtime.TickMobAt(kMovementActorId, 22000U);
    CHECK(MovementPackets(retry.clientSends).empty());
    CHECK(mob.movementRetryAfterMillis == 23000U);
    const auto waiting = runtime.TickMobAt(kMovementActorId, 22001U);
    CHECK(MovementPackets(waiting.clientSends).empty());
    CHECK(mob.movementRetryAfterMillis == 23000U);

    runtime.Mobs().GetOrCreate(kMovementTargetId).position = { 8.000, 7.000, 2.000, 0.000 };
    REQUIRE(runtime.TickMobAt(kMovementActorId, 22100U).Succeeded());
    CHECK(mob.position.x < 10.0);
    CHECK_FALSE(mob.movementRetryGoal.has_value());
}

TEST_CASE("Navmesh partial pursuit uses the combat stop ring", "[map][navmesh]")
{
    TempDirectory directory;
    auto          options = DefaultFixtureOptions();
    options.tileData      = BuildDetourTile(2, false);
    WriteBytes(directory.Path() / "sea0Field01a.nav", BuildNavmeshContainer(options));
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    const bahamut::map::CharacterPosition start{ 2.0, 7.0, 2.0, 0.0 };
    const bahamut::map::CharacterPosition goal{ 12.5, 7.0, 2.0, 0.0 };
    REQUIRE(runtime.Movement().Navmeshes().ProviderForZone(kMovementZoneId).GetPath(start, goal, 0.0, 64U).empty());
    SeedMovementPursuit(runtime, start, goal);
    auto& mob        = runtime.Mobs().GetOrCreate(kMovementActorId);
    mob.noAutoAttack = true;
    const auto tick  = runtime.TickMobAt(kMovementActorId, 21000U);
    CheckMovementPosition(mob.position, { 9.7, 7.0, 2.0, 0.0 });
    RequireMovementPacket(tick.clientSends, mob.position, 0U);
    CHECK_FALSE(mob.movementRetryGoal.has_value());
}

TEST_CASE("Navmesh retry wait is bounded after clock rollback", "[map][navmesh]")
{
    TempDirectory directory;
    auto          options = DefaultFixtureOptions();
    options.tileData      = BuildDetourTile(2, false);
    WriteBytes(directory.Path() / "sea0Field01a.nav", BuildNavmeshContainer(options));
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    const bahamut::map::CharacterPosition start{ 2.0, 7.0, 2.0, 0.0 };
    const bahamut::map::CharacterPosition goal{ 18.0, 7.0, 2.0, 0.0 };
    SeedMovementPursuit(runtime, start, goal);
    auto& mob        = runtime.Mobs().GetOrCreate(kMovementActorId);
    mob.noAutoAttack = true;
    REQUIRE(runtime.TickMobAt(kMovementActorId, 21000U).Succeeded());
    CHECK(mob.movementRetryAfterMillis == 22000U);
    REQUIRE(runtime.TickMobAt(kMovementActorId, 2000U).Succeeded());
    CHECK(mob.movementRetryAfterMillis == 3000U);
    CHECK(MovementPackets(runtime.TickMobAt(kMovementActorId, 2001U).clientSends).empty());
    CHECK(mob.movementRetryAfterMillis == 3000U);
}

TEST_CASE("Navmesh helper linking accepts near partial paths", "[map][mob][link][navmesh]")
{
    bool nearPartial = true;
    SECTION("near partial links")
    {
    }
    SECTION("far partial does not link")
    {
        nearPartial = false;
    }
    TempDirectory directory;
    auto          options = DefaultFixtureOptions();
    options.tileData      = BuildDetourTile(2, false);
    WriteBytes(directory.Path() / "sea0Field01a.nav", BuildNavmeshContainer(options));
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    bahamut::test::PlayerSpec spec;
    spec.zoneId         = kMovementZoneId;
    spec.position       = { nearPartial ? 10.75 : 12.5, 7.0, 2.0, 0.0 };
    spec.mainSkillLevel = 13U;
    auto fixture        = bahamut::test::TestChar::Create(bahamut::test::MakeTestCharacter(spec));
    REQUIRE(fixture.Error().empty());
    REQUIRE(runtime.Sessions().ApplySessionBegin({ fixture.CharacterId(), true }, registry).Succeeded());
    auto* player = runtime.Sessions().GetSession(fixture.CharacterId());
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());
    player->SetHp(100U);
    auto& caller        = RegisterMovementAmbient(runtime, { 8.0, 7.0, 2.0, 0.0 });
    caller.level        = 10U;
    caller.noAutoAttack = true;
    caller.isHostile    = true;
    auto& helper        = runtime.Mobs().GetOrCreate(kMovementTargetId);
    helper.zoneId       = kMovementZoneId;
    helper.position     = { 2.0, 7.0, 2.0, 0.0 };
    helper.homePosition = helper.position;
    helper.level        = 10U;
    helper.hp = helper.hpMax = 100U;
    helper.isHostile         = true;
    helper.noAutoAttack      = true;
    REQUIRE(runtime.DamageMob(caller.actorId, player->character->id, 1U).Succeeded());
    CHECK(caller.hasCalledForHelp);
    CHECK(caller.linkCount == (nearPartial ? 1U : 0U));
    CHECK(helper.linked == nearPartial);
    CHECK(helper.enmity.TopTarget().has_value() == nearPartial);
}

TEST_CASE("Navmesh sight distinguishes stacked floors", "[map][mob_detection][navmesh]")
{
    TempDirectory directory;
    auto          options = DefaultFixtureOptions();
    options.tileData      = BuildStackedDetourTile();
    const auto file       = directory.Path() / "stacked.nav";
    WriteBytes(file, BuildNavmeshContainer(options));
    std::string error;
    const auto  mesh = bahamut::common::DetourNavmesh::LoadFromFile(file, error);
    INFO(error);
    REQUIRE(mesh != nullptr);
    const bahamut::common::NavmeshPoint extents{ 4.0f, 8.0f, 4.0f };
    const auto                          lower = mesh->FindNearestPolygon({ 2.0f, 7.0f, 2.0f }, extents);
    const auto                          upper = mesh->FindNearestPolygon({ 8.0f, 11.0f, 8.0f }, extents);
    REQUIRE(lower.has_value());
    REQUIRE(upper.has_value());
    REQUIRE(lower->polygon.value != upper->polygon.value);
    CHECK(mesh->HasLineOfSight(lower->point, { 8.0f, 7.0f, 8.0f }, extents));
    CHECK(mesh->HasLineOfSight(upper->point, { 2.0f, 11.0f, 2.0f }, extents));
    CHECK_FALSE(mesh->HasLineOfSight(lower->point, upper->point, extents));
    CHECK_FALSE(mesh->HasLineOfSight(upper->point, lower->point, extents));
}

TEST_CASE("Navmesh sight walls gate passive aggro on tick", "[map][mob_detection][navmesh]")
{
    bool   loaded            = true;
    bool   blocked           = true;
    bool   sound             = false;
    bool   projectionBlocked = false;
    double playerX           = 8.0;
    double mobZ              = 5.0;
    SECTION("wall blocks sight")
    {
    }
    SECTION("clear sight aggros")
    {
        blocked = false;
    }
    SECTION("no navmesh retains sight aggro")
    {
        loaded = false;
    }
    SECTION("sound still detects through the wall")
    {
        sound = true;
    }
    SECTION("player slightly off the mesh remains visible")
    {
        blocked = false;
        playerX = -0.3;
    }
    SECTION("mob slightly off the mesh detects along its projected surface")
    {
        blocked = false;
        mobZ    = -0.3;
    }
    SECTION("resolved player beyond the projection tolerance is blocked")
    {
        blocked           = false;
        projectionBlocked = true;
        playerX           = -0.75;
    }
    SECTION("unknown player remains visible for playability")
    {
        blocked = false;
        playerX = -1.5;
    }
    TempDirectory directory;
    WriteBytes(directory.Path() / "sea0Field01a.nav", BuildNavmeshContainer(UFixtureOptions()));
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", loaded);
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    bahamut::test::PlayerSpec spec;
    spec.zoneId         = kMovementZoneId;
    spec.position       = { playerX, 7.000, blocked ? 25.000 : 8.000, 0.000 };
    spec.mainSkillLevel = 1U;
    auto fixture        = bahamut::test::TestChar::Create(bahamut::test::MakeTestCharacter(spec));
    REQUIRE(fixture.Error().empty());
    REQUIRE(runtime.Sessions().ApplySessionBegin({ fixture.CharacterId(), true }, registry).Succeeded());
    auto* player = runtime.Sessions().GetSession(fixture.CharacterId());
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());
    player->SetHp(100U);
    player->moveState = 2U;
    auto& mob         = runtime.Mobs().GetOrCreate(kMovementActorId);
    mob.zoneId        = kMovementZoneId;
    mob.position      = { 8.000, 7.000, mobZ, 0.000 };
    mob.homePosition  = mob.position;
    mob.hp = mob.hpMax      = 100U;
    mob.level               = 1U;
    mob.isHostile           = true;
    mob.noMove              = true;
    mob.noAutoAttack        = true;
    mob.detectionRangeYalms = 30.0;
    mob.behaviorFlags       = bahamut::map::MobBehaviorFlags::Aggressive | bahamut::map::MobBehaviorFlags::Sight;
    if (sound)
    {
        mob.behaviorFlags = mob.behaviorFlags | bahamut::map::MobBehaviorFlags::Sound;
    }
    REQUIRE(runtime.TickMobAt(kMovementActorId, 1000U).Succeeded());
    const bool expected = !loaded || (!blocked && !projectionBlocked) || sound;
    CHECK(mob.enmity.EnmityForEntity(player->character->id).has_value() == expected);
    CHECK(mob.currentAIState == (expected ? bahamut::map::MobAIState::Aggro : bahamut::map::MobAIState::Idle));
}

TEST_CASE("Navmesh one-point stop rings include the current pose", "[map][navmesh]")
{
    bool loaded = true;
    SECTION("real Detour endpoint-only route")
    {
    }
    SECTION("flag-off endpoint-only route")
    {
        loaded = false;
    }
    TempDirectory directory;
    const auto    file = directory.Path() / "sea0Field01a.nav";
    WriteBytes(file, BuildNavmeshContainer());
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", loaded);
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    const bahamut::map::CharacterPosition start{ 2.0, 7.0, 2.0, 0.0 };
    const bahamut::map::CharacterPosition target{ 18.0, 7.0, 2.0, 0.0 };
    if (loaded)
    {
        const auto corridor = QueryMovementFixture(file, start, target);
        REQUIRE(corridor.found);
        REQUIRE_FALSE(corridor.partial);
        REQUIRE(corridor.points.size() == 2U);
    }
    RequireMovementPath(runtime, start, target, { target });
    SeedMovementPursuit(runtime, start, target);
    const auto  tick = runtime.TickMobAt(kMovementActorId, 21000U);
    const auto* mob  = runtime.Mobs().Get(kMovementActorId);
    REQUIRE(mob != nullptr);
    const bahamut::map::CharacterPosition terminal{ 15.2, 7.0, 2.0, 0.0 };
    CheckMovementPosition(mob->position, terminal);
    CHECK(std::abs(mob->position.x - start.x - 13.2) < 1e-4);
    CHECK(mob->movementStepCount == 0U);
    REQUIRE(mob->lastSentRotation.has_value());
    RequireMovementPacket(tick.clientSends, terminal, 0U);
    const auto packets = MovementPackets(tick.clientSends);
    CHECK(Near(MovementFloat(*packets.front(), 0x14U), 1.570796326794897f));
}

TEST_CASE("Navmesh return spends elapsed budget through ordered corners", "[map][navmesh]")
{
    struct BudgetCase
    {
        std::uint64_t                   elapsed;
        bahamut::map::CharacterPosition expected;
        bool                            arrived;
    };

    const std::array<BudgetCase, 8> cases{
        { { 0U, { 8.0, 7.0, 5.0, 0.0 }, false },
          { 1000U, { 8.0 + 60.0 / 13.0, 7.0, 5.0 + 25.0 / 13.0, 0.0 }, false },
          { 2600U, { 20.0, 7.0, 10.0, 0.0 }, false },
          { 3000U, { 20.0, 7.0, 12.0, 0.0 }, false },
          { 4600U, { 20.0, 7.0, 20.0, 0.0 }, false },
          { 5000U, { 20.0 - 24.0 / 13.0, 7.0, 20.0 + 10.0 / 13.0, 0.0 }, false },
          { 7200U, { 8.0, 7.0, 25.0, 0.0 }, true },
          { 20000U, { 8.0, 7.0, 25.0, 0.0 }, true } }
    };
    TempDirectory directory;
    const auto    file = directory.Path() / "sea0Field01a.nav";
    WriteBytes(file, BuildNavmeshContainer(UFixtureOptions()));
    const auto registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    for (const auto& budget : cases)
    {
        CAPTURE(budget.elapsed);
        bahamut::map::SeededMapRuntime runtime(
            registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
        RequireURoute(file, runtime);
        auto& mob             = RegisterMovementAmbient(runtime, { 8.0, 7.0, 25.0, 0.0 });
        mob.position          = { 8.0, 7.0, 5.0, 0.0 };
        mob.currentAIState    = bahamut::map::MobAIState::Engaged;
        mob.lastTickMillis    = 1000U;
        mob.hp                = 50U;
        mob.mp                = 1U;
        const auto generation = mob.registrationGeneration;
        const auto tick       = runtime.TickMobAt(kMovementActorId, 1000U + budget.elapsed);
        CheckMovementPosition(mob.position, budget.expected);
        CHECK(mob.currentAIState == (budget.arrived ? bahamut::map::MobAIState::Idle
                                                    : bahamut::map::MobAIState::Returning));
        CHECK(mob.registrationGeneration == generation);
        CHECK(mob.hp == (budget.arrived ? mob.hpMax : 50U));
        CHECK(mob.mp == 1U);
        CHECK(mob.movementStepCount == (budget.elapsed == 0U || budget.arrived ? 0U : 1U));
        if (budget.elapsed == 0U)
        {
            CHECK(MovementPackets(tick.clientSends).empty());
        }
        else
        {
            RequireMovementPacket(tick.clientSends, budget.expected, budget.arrived ? 0U : 2U);
        }
        if (budget.arrived)
        {
            REQUIRE(mob.roamSelectionStep.has_value());
            CHECK(*mob.roamSelectionStep == (1000U + budget.elapsed) / 5000U);
            const auto waiting = runtime.TickMobAt(kMovementActorId, 1001U + budget.elapsed);
            CHECK(mob.currentAIState == bahamut::map::MobAIState::Idle);
            CHECK_FALSE(mob.roamDestination.has_value());
            CHECK(MovementPackets(waiting.clientSends).empty());
        }
    }
}

TEST_CASE("Navmesh pursuit clips only the final connected ring suffix", "[map][navmesh]")
{
    bool caster = false;
    SECTION("existing melee ring")
    {
    }
    SECTION("existing caster ring exceeds the last leg")
    {
        caster = true;
    }
    TempDirectory directory;
    const auto    file = directory.Path() / "sea0Field01a.nav";
    WriteBytes(file, BuildNavmeshContainer(UFixtureOptions()));
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    RequireURoute(file, runtime);
    SeedMovementPursuit(runtime, { 8.0, 7.0, 5.0, 0.0 }, { 8.0, 7.0, 25.0, 0.0 });
    // A fixed-spell caster between casts holds its caster ring.
    auto& mob      = runtime.Mobs().GetOrCreate(kMovementActorId);
    mob.isCaster   = caster;
    mob.spellId    = caster ? 27313U : 0U;
    mob.nextCastMs = 1000000U;
    REQUIRE(mob.movementSpeed == 5.0);
    REQUIRE(mob.attackRange == bahamut::map::battle::kMobMeleeReach);
    REQUIRE(mob.standbackRange == 15.0);
    const auto                            tick     = runtime.TickMobAt(kMovementActorId, 21000U);
    const bahamut::map::CharacterPosition expected = caster
                                                         ? bahamut::map::CharacterPosition{ 20.0, 7.0, 16.0, 0.0 }
                                                         : bahamut::map::CharacterPosition{ 8.0 + 33.6 / 13.0, 7.0, 25.0 - 14.0 / 13.0, 0.0 };
    CheckMovementPosition(mob.position, expected);
    CHECK(std::abs(std::hypot(mob.position.x - 8.0, mob.position.z - 25.0) -
                   (caster ? 15.0 : 2.8)) < 1e-4);
    CHECK(mob.currentAIState == bahamut::map::MobAIState::Engaged);
    CHECK(mob.movementStepCount == 0U);
    RequireMovementPacket(tick.clientSends, expected, 0U);
}

TEST_CASE("Navmesh roam retains a bent destination until final arrival", "[map][navmesh]")
{
    TempDirectory directory;
    const auto    file = directory.Path() / "sea0Field01a.nav";
    WriteBytes(file, BuildNavmeshContainer(UFixtureOptions(3U)));
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    const bahamut::map::CharacterPosition start{ 2.0, 7.0, 1.0, 0.0 };
    const bahamut::map::CharacterPosition target{ 2.0, 7.0, 8.0, 0.0 };
    const auto                            corridor = QueryMovementFixture(file, start, target);
    REQUIRE(corridor.found);
    REQUIRE_FALSE(corridor.partial);
    REQUIRE(corridor.points.size() == 4U);
    REQUIRE(Near(corridor.points[1].x, 6.0f));
    REQUIRE(Near(corridor.points[1].z, 3.0f));
    REQUIRE(Near(corridor.points[2].x, 6.0f));
    REQUIRE(Near(corridor.points[2].z, 6.0f));
    RequireMovementPath(runtime, start, target, { { 6.0, 7.0, 3.0, 0.0 }, { 6.0, 7.0, 6.0, 0.0 }, target });
    auto& mob = RegisterMovementAmbient(runtime, start);
    REQUIRE(mob.roamRadius == 10.0);
    REQUIRE(std::hypot(target.x - mob.homePosition.x, target.z - mob.homePosition.z) < mob.roamRadius);
    mob.roamDestination = target;
    mob.currentAIState  = bahamut::map::MobAIState::Roam;
    mob.lastTickMillis  = 1000U;
    // A roam walks at 2y/s, so 2.5 s carries it 5y onto the bent leg.
    const auto                            first = runtime.TickMobAt(kMovementActorId, 3500U);
    const bahamut::map::CharacterPosition intermediate{ 6.0, 7.0, 8.0 - std::sqrt(20.0), 0.0 };
    CheckMovementPosition(mob.position, intermediate);
    REQUIRE(mob.roamDestination.has_value());
    CheckMovementPosition(*mob.roamDestination, target);
    CHECK(mob.currentAIState == bahamut::map::MobAIState::Roam);
    RequireMovementPacket(first.clientSends, intermediate, 1U);
    const auto arrival = runtime.TickMobAt(kMovementActorId, 8000U);
    CheckMovementPosition(mob.position, target);
    CHECK(mob.currentAIState == bahamut::map::MobAIState::Idle);
    CHECK_FALSE(mob.roamDestination.has_value());
    REQUIRE(mob.roamSelectionStep.has_value());
    CHECK(*mob.roamSelectionStep == 1U);
    RequireMovementPacket(arrival.clientSends, target, 0U);
    CHECK(mob.movementStepCount == 0U);
    const auto waiting = runtime.TickMobAt(kMovementActorId, 8001U);
    CHECK(mob.currentAIState == bahamut::map::MobAIState::Idle);
    CHECK_FALSE(mob.roamDestination.has_value());
    CHECK(MovementPackets(waiting.clientSends).empty());
}

TEST_CASE("Navmesh new roam starts its clock at selection", "[map][movement-clock][navmesh]")
{
    const auto                            registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", false);
    bahamut::map::SeededMapRuntime        runtime(registry);
    const bahamut::map::CharacterPosition start{ 2.0, 7.0, 1.0, 0.0 };

    SECTION("Idle selects a new trip")
    {
        auto& mob = PrepareRoamClockMob(runtime, bahamut::map::MobAIState::Idle);
        RequireNewTripStartsAtSelection(runtime, mob, start);
    }
    SECTION("Roam without a destination selects a new trip")
    {
        auto& mob = PrepareRoamClockMob(runtime, bahamut::map::MobAIState::Roam);
        RequireNewTripStartsAtSelection(runtime, mob, start);
    }
    SECTION("an active trip retains its sparse elapsed budget")
    {
        auto&                                 mob         = PrepareRoamClockMob(runtime, bahamut::map::MobAIState::Roam);
        const bahamut::map::CharacterPosition destination = SelectedRoamDestination(mob);
        mob.roamDestination                               = destination;
        // 59 s at the 2y/s walk covers far more than the trip, so it arrives.
        const auto arrival = runtime.TickMobAt(kMovementActorId, 60000U);
        REQUIRE(arrival.Succeeded());
        CheckMovementPosition(mob.position, destination);
        CHECK_FALSE(mob.roamDestination.has_value());
        CHECK(mob.currentAIState == bahamut::map::MobAIState::Idle);
        REQUIRE(mob.roamSelectionStep.has_value());
        CHECK(*mob.roamSelectionStep == 12U);
        CHECK(mob.lastTickMillis == 60000U);
        CHECK(mob.nextRoamMillis == 87857U);
        CHECK(mob.movementStepCount == 0U);
        CHECK(mob.registrationGeneration == 1U);
        RequireMovementPacket(arrival.clientSends, destination, 0U);
    }
}

TEST_CASE("Navmesh new roam still checks path before travel", "[map][movement-clock][navmesh]")
{
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    const auto                     calls    = std::make_shared<MovementProviderCalls>();
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<FixedMovementLoader>(std::vector<bahamut::map::CharacterPosition>{}, calls));
    const bahamut::map::CharacterPosition start{ 2.0, 7.0, 1.0, 0.0 };

    bahamut::map::MobAIState initialState = bahamut::map::MobAIState::Idle;
    SECTION("Idle selects a new trip")
    {
    }
    SECTION("Roam without a destination selects a new trip")
    {
        initialState = bahamut::map::MobAIState::Roam;
    }
    auto& mob = PrepareRoamClockMob(runtime, initialState);
    REQUIRE(calls->paths == 0U);
    REQUIRE(calls->snaps == 0U);
    REQUIRE(calls->stepSize == -1.0);
    REQUIRE(calls->maxPoints == 0U);

    const auto requireRefusedAt = [&](std::uint64_t now, std::size_t paths, std::uint64_t bucket, std::uint64_t deadline)
    {
        CAPTURE(now);
        const auto tick = runtime.TickMobAt(kMovementActorId, now);
        REQUIRE(tick.Succeeded());
        CHECK(calls->paths == paths);
        CHECK(calls->snaps == 0U);
        CheckMovementPosition(mob.position, start);
        CHECK_FALSE(mob.roamDestination.has_value());
        CHECK(mob.currentAIState == bahamut::map::MobAIState::Idle);
        REQUIRE(mob.roamSelectionStep.has_value());
        CHECK(*mob.roamSelectionStep == bucket);
        CHECK(mob.lastTickMillis == now);
        CHECK(mob.nextRoamMillis == deadline);
        CHECK(mob.movementStepCount == 0U);
        CHECK(mob.registrationGeneration == 1U);
        CHECK(MovementPackets(tick.clientSends).empty());
    };
    // Selection queries the path once and refuses on that same tick.
    requireRefusedAt(60000U, 1U, 12U, 87857U);
    CHECK(calls->stepSize == 0.0);
    CHECK(calls->maxPoints == std::numeric_limits<std::size_t>::max());
    requireRefusedAt(60000U, 1U, 12U, 87857U);
    // The refusal rest spans several selection buckets without another query.
    requireRefusedAt(87856U, 1U, 12U, 87857U);
    requireRefusedAt(87857U, 2U, 17U, 117409U);
}

TEST_CASE("Navmesh projected completion preserves actual attack admission", "[map][navmesh]")
{
    TempDirectory directory;
    std::filesystem::create_directories(directory.Path() / "navmeshes");
    const auto file = directory.Path() / "navmeshes/sea0Field01a.nav";
    WriteBytes(file, BuildNavmeshContainer(UFixtureOptions()));
    const auto                                      registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    MovementAttackRuntime                           lua;
    std::optional<bahamut::test::TestChar>          playerFixture;
    std::unique_ptr<bahamut::map::SeededMapRuntime> runtime;
    const auto                                      previousDirectory = std::filesystem::current_path();
    std::error_code                                 restoreError;
    {
        // Only construction uses the default loader's relative fixture root.
        FixtureCurrentDirectory current(directory.Path(), restoreError);
        runtime = std::make_unique<bahamut::map::SeededMapRuntime>(registry, lua);
    }
    REQUIRE_FALSE(restoreError);
    REQUIRE(std::filesystem::current_path() == previousDirectory);
    REQUIRE(lua.playerHooks == 0U);
    const bahamut::map::CharacterPosition start{ 8.0, 7.0, 5.0, 0.0 };
    const bahamut::map::CharacterPosition target{ 8.0, 7.0, 33.5, 0.0 };
    const bahamut::map::CharacterPosition projected{ 8.0, 7.0, 30.0, 0.0 };
    const auto                            corridor = QueryMovementFixture(file, start, target);
    REQUIRE(corridor.found);
    REQUIRE_FALSE(corridor.partial);
    REQUIRE(Near(corridor.points.back().x, 8.0f));
    REQUIRE(Near(corridor.points.back().z, 30.0f));
    RequireMovementPath(*runtime, start, target, { { 20.0, 7.0, 10.0, 0.0 }, { 20.0, 7.0, 20.0, 0.0 }, projected });

    bahamut::test::PlayerSpec spec;
    spec.zoneId         = kMovementZoneId;
    spec.position       = target;
    spec.mainSkillLevel = 1U;
    playerFixture.emplace(bahamut::test::TestChar::Create(bahamut::test::MakeTestCharacter(spec)));
    REQUIRE(playerFixture->Error().empty());
    const auto sessionId = playerFixture->CharacterId();
    REQUIRE(runtime->Sessions().ApplySessionBegin({ sessionId, true }, registry).Succeeded());
    auto* player = runtime->Sessions().GetSession(sessionId);
    REQUIRE(player != nullptr);
    REQUIRE(player->character.has_value());
    player->SetHp(100U);
    REQUIRE(player->Hp() == 100U);
    REQUIRE(player->playerState == bahamut::map::PlayerLifeState::Normal);

    auto& mob        = runtime->Mobs().GetOrCreate(kMovementActorId);
    mob.actorId      = kMovementActorId;
    mob.zoneId       = kMovementZoneId;
    mob.position     = start;
    mob.homePosition = start;
    mob.hp = mob.hpMax = 100U;
    mob.level          = 1U;
    mob.isHostile      = true;
    mob.currentAIState = bahamut::map::MobAIState::Engaged;
    mob.lastTickMillis = 1000U;
    // A short reach keeps the 3.5y gap at the corridor's end out of range.
    mob.attackRange = 2.0;
    mob.enmity.AddEnmity(player->character->id, 100.0);
    REQUIRE(bahamut::map::IsMobEnemyToPlayer(mob));
    REQUIRE(mob.combatDelayMs == 0U);
    REQUIRE(player->character->parameters.mainSkillLevel == 1U);
    const auto arrival = runtime->TickMobAt(kMovementActorId, 21000U);
    CheckMovementPosition(mob.position, projected);
    RequireMovementPacket(arrival.clientSends, projected, 0U);
    CHECK(lua.requests.empty());
    CHECK(player->Hp() == 100U);

    const auto outside = runtime->TickMobAt(kMovementActorId, 22000U);
    CheckMovementPosition(mob.position, projected);
    CHECK(std::abs(player->character->position.z - mob.position.z - 3.5) < 1e-4);
    CHECK(lua.requests.empty());
    CHECK(player->Hp() == 100U);
    CHECK(MovementPackets(outside.clientSends, 0x0139U).empty());
    CHECK(MovementPackets(outside.clientSends).empty());

    player->character->position = { 8.0, 7.0, 32.0, 0.0 };
    const auto inside           = runtime->TickMobAt(kMovementActorId, 23000U);
    REQUIRE(lua.requests.size() == 1U);
    CHECK(lua.requests.front().commandType == bahamut::map::BattleCommandType::AutoAttack);
    CHECK(lua.requests.front().sourceActorId == kMovementActorId);
    CHECK(lua.requests.front().targetActorId == player->character->id);
    CHECK(player->Hp() == 93U);
    const auto results = MovementPackets(inside.clientSends, 0x0139U);
    REQUIRE(results.size() == 1U);
    CHECK(MovementUInt32(*results.front(), 0x28U) == player->character->id);
    CHECK(MovementUInt16(*results.front(), 0x2CU) == 7U);
    CHECK(MovementUInt16(*results.front(), 0x26U) == 0x0810U);
    REQUIRE(results.front()->payload.size() > 0x20U);
    CHECK(results.front()->payload[0x20U] == 1U);
    CHECK(std::filesystem::current_path() == previousDirectory);
}

TEST_CASE("Navmesh partial corridors retain caller refusal policies", "[map][navmesh]")
{
    bool bufferLimited = false;
    SECTION("disconnected polygons")
    {
    }
    SECTION("existing polygon buffer limit")
    {
        bufferLimited = true;
    }
    TempDirectory         directory;
    NavmeshFixtureOptions options = DefaultFixtureOptions();
    options.tileData              = BuildDetourTile(bufferLimited ? 514 : 2, bufferLimited);
    if (bufferLimited)
    {
        options.declaredPolygonCount = 514U;
        options.maxPolys             = 1024U;
        options.tileWorldSize        = 5140.0f;
    }
    const auto file = directory.Path() / "sea0Field01a.nav";
    WriteBytes(file, BuildNavmeshContainer(options));
    const bahamut::map::CharacterPosition start{ bufferLimited ? 5.0 : 2.0, 7.0, 2.0, 0.0 };
    const bahamut::map::CharacterPosition target{ bufferLimited ? 5135.0 : 18.0, 7.0, 2.0, 0.0 };
    const auto                            corridor = QueryMovementFixture(file, start, target);
    REQUIRE(corridor.found);
    REQUIRE(corridor.partial);
    if (bufferLimited)
    {
        REQUIRE(corridor.corridor.size() == 512U);
    }
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    bahamut::map::SeededMapRuntime pursuit(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    RequireMovementPath(pursuit, start, target, {});
    SeedMovementPursuit(pursuit, start, target);
    const auto refused = pursuit.TickMobAt(kMovementActorId, 1000U);
    CheckMovementPosition(pursuit.Mobs().GetOrCreate(kMovementActorId).position, start);
    CHECK(MovementPackets(refused.clientSends).empty());
    CHECK(pursuit.Mobs().GetOrCreate(kMovementActorId).movementStepCount == 0U);

    bahamut::map::SeededMapRuntime returning(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    auto&      returnMob     = RegisterMovementAmbient(returning, target);
    const auto generation    = returnMob.registrationGeneration;
    returnMob.position       = start;
    returnMob.currentAIState = bahamut::map::MobAIState::Engaged;
    returnMob.lastTickMillis = 1000U;
    const auto noPath        = returning.TickMobAt(kMovementActorId, 1000U);
    CHECK(returning.Mobs().Get(kMovementActorId) == nullptr);
    CHECK(noPath.clientSends.empty());
    returning.TickMobs(1999U);
    CHECK(returning.Mobs().Get(kMovementActorId) == nullptr);
    returning.TickMobs(2000U);
    const auto* respawned = returning.Mobs().Get(kMovementActorId);
    REQUIRE(respawned != nullptr);
    CHECK(respawned->registrationGeneration != generation);
    CheckMovementPosition(respawned->position, target);
}

TEST_CASE("Navmesh disconnected roam abandons only the current bucket", "[map][navmesh]")
{
    TempDirectory directory;
    auto          options = DefaultFixtureOptions();
    options.tileData      = BuildDetourTile(2, false);
    const auto file       = directory.Path() / "sea0Field01a.nav";
    WriteBytes(file, BuildNavmeshContainer(options));
    const bahamut::map::CharacterPosition start{ 8.0, 7.0, 2.0, 0.0 };
    const bahamut::map::CharacterPosition target{ 12.0, 7.0, 2.0, 0.0 };
    const auto                            corridor = QueryMovementFixture(file, start, target);
    REQUIRE(corridor.found);
    REQUIRE(corridor.partial);
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    RequireMovementPath(runtime, start, target, {});
    auto& mob = RegisterMovementAmbient(runtime, start);
    REQUIRE(mob.roamRadius == 10.0);
    mob.currentAIState    = bahamut::map::MobAIState::Roam;
    mob.roamDestination   = target;
    mob.lastTickMillis    = 1000U;
    const auto generation = mob.registrationGeneration;
    const auto refused    = runtime.TickMobAt(kMovementActorId, 1000U);
    CHECK(mob.currentAIState == bahamut::map::MobAIState::Idle);
    CHECK_FALSE(mob.roamDestination.has_value());
    REQUIRE(mob.roamSelectionStep.has_value());
    CHECK(*mob.roamSelectionStep == 0U);
    CHECK(mob.registrationGeneration == generation);
    CHECK(MovementPackets(refused.clientSends).empty());
    const auto waiting = runtime.TickMobAt(kMovementActorId, 2000U);
    CHECK(mob.currentAIState == bahamut::map::MobAIState::Idle);
    CHECK_FALSE(mob.roamDestination.has_value());
    CHECK(MovementPackets(waiting.clientSends).empty());
}

TEST_CASE("Navmesh zero-progress roam clamp abandons its destination", "[map][navmesh]")
{
    TempDirectory directory;
    const auto    file = directory.Path() / "sea0Field01a.nav";
    WriteBytes(file, BuildNavmeshContainer(SurfaceClampFixtureOptions()));
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    RequireSurfaceClampRoute(file, runtime);
    const bahamut::map::CharacterPosition start{ 5.0, 7.0, 5.0, 0.0 };
    const bahamut::map::CharacterPosition clamped{ 10.0, 7.0, 5.0, 0.0 };
    const bahamut::map::CharacterPosition target{ 15.0, 7.0, 5.0, 0.0 };
    auto&                                 mob = RegisterMovementAmbient(runtime, start);
    mob.currentAIState                        = bahamut::map::MobAIState::Roam;
    mob.roamDestination                       = target;
    mob.lastTickMillis                        = 1000U;
    const auto generation                     = mob.registrationGeneration;
    const auto advancing                      = runtime.TickMobAt(kMovementActorId, 7000U);
    CheckMovementPosition(mob.position, clamped);
    CHECK(mob.currentAIState == bahamut::map::MobAIState::Roam);
    REQUIRE(mob.roamDestination.has_value());
    CheckMovementPosition(*mob.roamDestination, target);
    RequireMovementPacket(advancing.clientSends, clamped, 0U);

    SECTION("exactly at the wall")
    {
    }
    SECTION("within the stop tolerance of the wall")
    {
        mob.position.x -= 0.0005;
    }
    const auto stepStart = mob.position;
    // The walk budget covers the link's entry and exit before clamping back here.
    const auto refused = runtime.TickMobAt(kMovementActorId, 17000U);
    CheckMovementPosition(mob.position, stepStart);
    CHECK(mob.currentAIState == bahamut::map::MobAIState::Idle);
    CHECK_FALSE(mob.roamDestination.has_value());
    REQUIRE(mob.roamSelectionStep.has_value());
    CHECK(*mob.roamSelectionStep == 3U);
    CHECK(mob.registrationGeneration == generation);
    REQUIRE(mob.movementRetryGoal.has_value());
    CheckMovementPosition(*mob.movementRetryGoal, target);
    CheckMovementPosition(mob.movementRetryPosition, stepStart);
    CHECK(mob.movementRetryAfterMillis == 18000U);
    CHECK(MovementPackets(refused.clientSends).empty());
    const auto waiting = runtime.TickMobAt(kMovementActorId, 18000U);
    CHECK(mob.currentAIState == bahamut::map::MobAIState::Idle);
    CHECK_FALSE(mob.roamDestination.has_value());
    CHECK(MovementPackets(waiting.clientSends).empty());
}

TEST_CASE("Navmesh zero-progress return clamp despawns and respawns at home", "[map][navmesh]")
{
    TempDirectory directory;
    const auto    file = directory.Path() / "sea0Field01a.nav";
    WriteBytes(file, BuildNavmeshContainer(SurfaceClampFixtureOptions()));
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    RequireSurfaceClampRoute(file, runtime);
    const bahamut::map::CharacterPosition start{ 5.0, 7.0, 5.0, 0.0 };
    const bahamut::map::CharacterPosition clamped{ 10.0, 7.0, 5.0, 0.0 };
    const bahamut::map::CharacterPosition home{ 15.0, 7.0, 5.0, 0.0 };
    auto&                                 mob = RegisterMovementAmbient(runtime, home);
    mob.position                              = start;
    mob.currentAIState                        = bahamut::map::MobAIState::Returning;
    mob.lastTickMillis                        = 1000U;
    const auto generation                     = mob.registrationGeneration;
    const auto advancing                      = runtime.TickMobAt(kMovementActorId, 3000U);
    CheckMovementPosition(mob.position, clamped);
    CHECK(mob.currentAIState == bahamut::map::MobAIState::Returning);
    RequireMovementPacket(advancing.clientSends, clamped, 0U);

    const auto refused = runtime.TickMobAt(kMovementActorId, 7000U);
    CHECK(runtime.Mobs().Get(kMovementActorId) == nullptr);
    CHECK(refused.clientSends.empty());
    runtime.TickMobs(7999U);
    CHECK(runtime.Mobs().Get(kMovementActorId) == nullptr);
    runtime.TickMobs(8000U);
    const auto* respawned = runtime.Mobs().Get(kMovementActorId);
    REQUIRE(respawned != nullptr);
    CHECK(respawned->registrationGeneration != generation);
    CheckMovementPosition(respawned->position, home);
}

TEST_CASE("Navmesh zero-progress pursuit clamp retains enmity and defers retry", "[map][navmesh]")
{
    TempDirectory directory;
    const auto    file = directory.Path() / "sea0Field01a.nav";
    WriteBytes(file, BuildNavmeshContainer(SurfaceClampFixtureOptions()));
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    RequireSurfaceClampRoute(file, runtime);
    const bahamut::map::CharacterPosition start{ 10.0, 7.0, 5.0, 0.0 };
    const bahamut::map::CharacterPosition target{ 15.0, 7.0, 5.0, 0.0 };
    SeedMovementPursuit(runtime, start, target);
    // A fixed-spell caster between casts holds its caster ring.
    auto& mob          = runtime.Mobs().GetOrCreate(kMovementActorId);
    mob.isCaster       = true;
    mob.spellId        = 27313U;
    mob.nextCastMs     = 1000000U;
    mob.standbackRange = 0.0;
    mob.noAutoAttack   = true;
    const auto refused = runtime.TickMobAt(kMovementActorId, 5000U);
    CheckMovementPosition(mob.position, start);
    CHECK(mob.currentAIState == bahamut::map::MobAIState::Engaged);
    REQUIRE(mob.enmity.TopTarget().has_value());
    CHECK(*mob.enmity.TopTarget() == kMovementTargetId);
    REQUIRE(mob.movementRetryGoal.has_value());
    CheckMovementPosition(*mob.movementRetryGoal, target);
    CheckMovementPosition(mob.movementRetryPosition, start);
    CHECK(mob.movementRetryAfterMillis == 6000U);
    CHECK(MovementPackets(refused.clientSends).empty());
    const auto waiting = runtime.TickMobAt(kMovementActorId, 5500U);
    CheckMovementPosition(mob.position, start);
    CHECK(mob.currentAIState == bahamut::map::MobAIState::Engaged);
    CHECK(mob.movementRetryAfterMillis == 6000U);
    CHECK(MovementPackets(waiting.clientSends).empty());

    runtime.Mobs().GetOrCreate(kMovementTargetId).position = { 8.0, 7.0, 5.0, 0.0 };
    const auto changedGoal                                 = runtime.TickMobAt(kMovementActorId, 5501U);
    CHECK(mob.position.x < start.x);
    CHECK_FALSE(mob.movementRetryGoal.has_value());
    CHECK(mob.currentAIState == bahamut::map::MobAIState::Engaged);
    CHECK(MovementPackets(changedGoal.clientSends).size() == 1U);
}

TEST_CASE("Engaged ambient mob without a route gives up after six seconds", "[map][navmesh]")
{
    TempDirectory directory;
    const auto    file = directory.Path() / "sea0Field01a.nav";
    WriteBytes(file, BuildNavmeshContainer(SurfaceClampFixtureOptions()));
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    RequireSurfaceClampRoute(file, runtime);
    const bahamut::map::CharacterPosition start{ 10.0, 7.0, 5.0, 0.0 };
    const bahamut::map::CharacterPosition home{ 5.0, 7.0, 5.0, 0.0 };
    const bahamut::map::CharacterPosition target{ 15.0, 7.0, 5.0, 0.0 };
    RegisterMovementAmbient(runtime, home);
    SeedMovementPursuit(runtime, start, target);
    auto& mob        = runtime.Mobs().GetOrCreate(kMovementActorId);
    mob.homePosition = home;
    mob.attackRange  = 1.0;
    mob.isCaster     = false;
    mob.noAutoAttack = true;
    // A step this long walks to the route's first point and back into the wall at
    // the start, so every one-second tick ends where it began and reports no path.
    mob.movementSpeed = 100.0;

    // The melee stop ring is 2.8y and the target is 5y out, beyond the 1y reach.
    // Each tick is 1000 ms after the last (the seeded tick was at 1000), and one
    // tick adds at most the 1000 ms retry interval, so the count rises by 1000.
    static_cast<void>(runtime.TickMobAt(kMovementActorId, 5000U));
    CheckMovementPosition(mob.position, start);
    CHECK(mob.unreachableMillis == 1000U);
    static_cast<void>(runtime.TickMobAt(kMovementActorId, 6000U));
    CHECK(mob.unreachableMillis == 2000U);
    static_cast<void>(runtime.TickMobAt(kMovementActorId, 7000U));
    CHECK(mob.unreachableMillis == 3000U);

    SECTION("gives up once blocked for six seconds")
    {
        static_cast<void>(runtime.TickMobAt(kMovementActorId, 8000U));
        static_cast<void>(runtime.TickMobAt(kMovementActorId, 9000U));
        CHECK(mob.currentAIState == bahamut::map::MobAIState::Engaged);
        REQUIRE(mob.enmity.TopTarget().has_value());
        CHECK(*mob.enmity.TopTarget() == kMovementTargetId);
        CHECK(mob.unreachableMillis == 5000U);

        static_cast<void>(runtime.TickMobAt(kMovementActorId, 10000U));
        CHECK(mob.currentAIState == bahamut::map::MobAIState::Returning);
        CHECK(mob.enmity.Size() == 0U);
        CHECK(mob.unreachableMillis == 0U);
    }
    SECTION("the target coming into reach clears the count")
    {
        runtime.Mobs().GetOrCreate(kMovementTargetId).position = { 11.0, 7.0, 5.0, 0.0 };
        static_cast<void>(runtime.TickMobAt(kMovementActorId, 8000U));
        CHECK(mob.unreachableMillis == 0U);

        runtime.Mobs().GetOrCreate(kMovementTargetId).position = target;
        static_cast<void>(runtime.TickMobAt(kMovementActorId, 9000U));
        static_cast<void>(runtime.TickMobAt(kMovementActorId, 10000U));
        CHECK(mob.unreachableMillis == 2000U);
        CHECK(mob.currentAIState == bahamut::map::MobAIState::Engaged);
        CHECK(mob.enmity.Size() == 1U);
    }
    SECTION("a target above attack height that the mesh can route to is not blocked")
    {
        // 6y up is over the 5y attack height but inside the 8y query extent, so the
        // end point resolves to the floor and the route exists.
        runtime.Mobs().GetOrCreate(kMovementTargetId).position = { 11.0, 13.0, 5.0, 0.0 };
        static_cast<void>(runtime.TickMobAt(kMovementActorId, 8000U));
        CHECK(mob.unreachableMillis == 0U);
        CHECK(mob.currentAIState == bahamut::map::MobAIState::Engaged);
        CHECK(mob.enmity.Size() == 1U);
    }
    SECTION("a repeated tick at the same millisecond adds nothing")
    {
        static_cast<void>(runtime.TickMobAt(kMovementActorId, 7000U));
        CHECK(mob.unreachableMillis == 3000U);
        CHECK(mob.currentAIState == bahamut::map::MobAIState::Engaged);
    }
}

TEST_CASE("Engaged ambient mob under a ledge with no route gives up", "[map][navmesh]")
{
    TempDirectory directory;
    const auto    file    = directory.Path() / "sea0Field01a.nav";
    auto          options = DefaultFixtureOptions();
    // Two polygons with no link: the target stands over the second one.
    options.tileData = BuildDetourTile(2, false);
    WriteBytes(file, BuildNavmeshContainer(options));
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    const bahamut::map::CharacterPosition start{ 9.0, 7.0, 5.0, 0.0 };
    const bahamut::map::CharacterPosition home{ 5.0, 7.0, 5.0, 0.0 };
    // 1.5y away, inside the 2.8y stop ring, and 6y up, over the 5y attack height.
    const bahamut::map::CharacterPosition target{ 10.5, 13.0, 5.0, 0.0 };
    RegisterMovementAmbient(runtime, home);
    SeedMovementPursuit(runtime, start, target);
    auto& mob         = runtime.Mobs().GetOrCreate(kMovementActorId);
    mob.homePosition  = home;
    mob.attackRange   = 1.0;
    mob.isCaster      = false;
    mob.noAutoAttack  = true;
    mob.movementSpeed = 0.01;

    for (std::uint64_t now = 2000U; now <= 6000U; now += 1000U)
    {
        static_cast<void>(runtime.TickMobAt(kMovementActorId, now));
    }
    CHECK(mob.unreachableMillis == 5000U);
    CHECK(mob.currentAIState == bahamut::map::MobAIState::Engaged);
    CheckMovementPosition(mob.position, start);

    static_cast<void>(runtime.TickMobAt(kMovementActorId, 7000U));
    CHECK(mob.currentAIState == bahamut::map::MobAIState::Returning);
    CHECK(mob.enmity.Size() == 0U);
}

TEST_CASE("Navmesh clocks with zero speed and duplicates keep one movement owner", "[map][navmesh]")
{
    const bahamut::map::CharacterPosition start{ 2.0, 7.0, 2.0, 0.0 };
    bahamut::map::CharacterPosition       target{ 18.0, 7.0, 2.0, 0.0 };
    std::uint64_t                         previous         = 1000U;
    std::uint64_t                         now              = 1000U;
    bool                                  zeroSpeed        = false;
    bool                                  duplicateArrival = false;
    bool                                  inRing           = false;
    SECTION("no previous timestamp")
    {
        previous = 0U;
    }
    SECTION("equal timestamp")
    {
    }
    SECTION("backward timestamp")
    {
        previous = 2000U;
    }
    SECTION("supported zero speed")
    {
        zeroSpeed = true;
        now       = 2000U;
    }
    SECTION("duplicate points do not consume extra budget or packets")
    {
        duplicateArrival = true;
        now              = 21000U;
    }
    SECTION("actual-distance gate precedes clocks and path query")
    {
        inRing   = true;
        target.x = 3.0;
    }
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    auto                           calls    = std::make_shared<MovementProviderCalls>();
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<FixedMovementLoader>(std::vector<bahamut::map::CharacterPosition>{ start, start, target }, calls));
    SeedMovementPursuit(runtime, start, target);
    auto& mob          = runtime.Mobs().GetOrCreate(kMovementActorId);
    mob.lastTickMillis = previous;
    if (zeroSpeed)
    {
        mob.movementSpeed = 0.0;
    }
    const auto tick = runtime.TickMobAt(kMovementActorId, now);
    CHECK(calls->paths == (inRing ? 0U : 1U));
    CHECK(calls->snaps == (zeroSpeed || duplicateArrival ? 1U : 0U));
    if (!inRing)
    {
        CHECK(calls->stepSize == 0.0);
        CHECK(calls->maxPoints == std::numeric_limits<std::size_t>::max());
    }
    CHECK(Near(static_cast<float>(mob.position.rotation), 1.570796326794897f));
    const bahamut::map::CharacterPosition expected = duplicateArrival
                                                         ? bahamut::map::CharacterPosition{ 15.2, 7.0, 2.0, 0.0 }
                                                         : start;
    CheckMovementPosition(mob.position, expected);
    CHECK(mob.movementStepCount == (zeroSpeed ? 1U : 0U));
    if (zeroSpeed || duplicateArrival || inRing)
    {
        RequireMovementPacket(tick.clientSends, expected, zeroSpeed ? 2U : 0U);
    }
    else
    {
        CHECK(MovementPackets(tick.clientSends).empty());
        REQUIRE(mob.lastSentRotation.has_value());
        CHECK(*mob.lastSentRotation == 0.0);
    }
    if (inRing)
    {
        const auto still = runtime.TickMobAt(kMovementActorId, now);
        CHECK(MovementPackets(still.clientSends).empty());
        CHECK(calls->paths == 0U);
    }
}

TEST_CASE("Navmesh movement packets follow ticks rather than corners", "[map][navmesh]")
{
    TempDirectory directory;
    const auto    file = directory.Path() / "sea0Field01a.nav";
    WriteBytes(file, BuildNavmeshContainer(UFixtureOptions()));
    const auto                     registry = MakeNavigationZoneRegistry(kMovementZoneId, "sea0Field01a", true);
    bahamut::map::SeededMapRuntime runtime(
        registry, std::make_unique<bahamut::map::FileNavmeshLoader>(directory.Path()));
    RequireURoute(file, runtime);
    SeedMovementPursuit(runtime, { 8.0, 7.0, 5.0, 0.0 }, { 8.0, 7.0, 25.0, 0.0 });
    auto&      mob   = runtime.Mobs().GetOrCreate(kMovementActorId);
    const auto first = runtime.TickMobAt(kMovementActorId, 4000U);
    RequireMovementPacket(first.clientSends, { 20.0, 7.0, 12.0, 0.0 }, 2U);
    CHECK(mob.movementStepCount == 1U);
    const auto second = runtime.TickMobAt(kMovementActorId, 4100U);
    const auto third  = runtime.TickMobAt(kMovementActorId, 4200U);
    RequireMovementPacket(second.clientSends, { 20.0, 7.0, 12.5, 0.0 }, 2U);
    RequireMovementPacket(third.clientSends, { 20.0, 7.0, 13.0, 0.0 }, 2U);
    CHECK(mob.movementStepCount == 3U);
    const auto fourth = runtime.TickMobAt(kMovementActorId, 4300U);
    RequireMovementPacket(fourth.clientSends, { 20.0, 7.0, 13.5, 0.0 }, 2U);
    CHECK(mob.movementStepCount == 4U);
}
