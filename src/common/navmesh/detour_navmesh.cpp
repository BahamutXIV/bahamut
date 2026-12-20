#include "navmesh/detour_navmesh.h"

#include <DetourAlloc.h>
#include <DetourNavMesh.h>
#include <DetourNavMeshQuery.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <span>
#include <stdexcept>
#include <utility>

namespace bahamut::common
{

namespace
{

constexpr std::array<std::uint8_t, 6> kNavmeshMagic        = { 'X', 'I', 'V', 'N', 'A', 'V' };
constexpr std::uint16_t               kNavmeshVersionMajor = 1;
constexpr std::uint32_t               kHeaderSize          = 0x20;
constexpr std::uint32_t               kSectionEntrySize    = 16;
constexpr std::uint32_t               kHeadRecordSize      = 140;
constexpr std::uint32_t               kTileRecordSize      = 52;
constexpr std::uint16_t               kWalkablePolygonFlag = 0x0001;
constexpr int                         kMaxPathPolygons     = 512;
constexpr int                         kMaxPathPoints       = 512;
constexpr int                         kQueryNodePoolSize   = 4096;

class NavmeshParseError final : public std::runtime_error
{
public:
    NavmeshParseError(std::string message, std::uint64_t offset)
    : std::runtime_error(std::move(message) + " at offset " + std::to_string(offset))
    {
    }
};

class ByteReader
{
public:
    explicit ByteReader(std::span<const std::uint8_t> bytes)
    : bytes_(bytes)
    {
    }

    [[nodiscard]] std::uint64_t Position() const
    {
        return position_;
    }

    void Seek(std::uint64_t position)
    {
        if (position > bytes_.size())
        {
            throw NavmeshParseError("seek leaves the navigation container", position);
        }
        position_ = position;
    }

    [[nodiscard]] std::span<const std::uint8_t> ReadBytes(std::size_t count)
    {
        if (count > bytes_.size() - position_)
        {
            throw NavmeshParseError("read leaves the navigation container", position_);
        }
        std::span<const std::uint8_t> result = bytes_.subspan(static_cast<std::size_t>(position_), count);
        position_ += count;
        return result;
    }

    void Skip(std::size_t count)
    {
        static_cast<void>(ReadBytes(count));
    }

    [[nodiscard]] std::uint16_t ReadU16()
    {
        const std::span<const std::uint8_t> bytes = ReadBytes(2);
        return static_cast<std::uint16_t>(bytes[0]) |
               static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[1]) << 8U);
    }

    [[nodiscard]] std::uint32_t ReadU32()
    {
        const std::span<const std::uint8_t> bytes = ReadBytes(4);
        return static_cast<std::uint32_t>(bytes[0]) |
               static_cast<std::uint32_t>(bytes[1]) << 8U |
               static_cast<std::uint32_t>(bytes[2]) << 16U |
               static_cast<std::uint32_t>(bytes[3]) << 24U;
    }

    [[nodiscard]] float ReadF32()
    {
        return std::bit_cast<float>(ReadU32());
    }

    [[nodiscard]] std::string ReadTag()
    {
        const std::span<const std::uint8_t> bytes = ReadBytes(4);
        return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    }

private:
    std::span<const std::uint8_t> bytes_;
    std::uint64_t                 position_ = 0;
};

struct Section
{
    std::string   tag;
    std::uint32_t offset = 0;
    std::uint32_t size   = 0;
    std::uint32_t count  = 0;
};

struct ParsedTile
{
    std::int32_t                  x                        = 0;
    std::int32_t                  y                        = 0;
    std::uint32_t                 declaredPolygonCount     = 0;
    std::uint32_t                 declaredOffMeshLinkCount = 0;
    std::span<const std::uint8_t> bytes;
};

struct ParsedNavmesh
{
    NavmeshPoint            origin;
    float                   tileWorldSize = 0.0f;
    std::int32_t            maxTiles      = 0;
    std::int32_t            maxPolygons   = 0;
    std::vector<ParsedTile> tiles;
};

[[nodiscard]] bool IsFinite(const NavmeshPoint& point)
{
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
}

[[nodiscard]] const Section& RequireSection(const std::map<std::string, Section>& sections, const char* tag)
{
    const auto found = sections.find(std::string(tag, 4));
    if (found == sections.end())
    {
        throw NavmeshParseError("navigation container declares no " + std::string(tag, 4) + " section", 0);
    }
    return found->second;
}

void RequireRecords(const Section& section, std::uint32_t recordSize)
{
    if (static_cast<std::uint64_t>(section.count) * recordSize != section.size)
    {
        throw NavmeshParseError(section.tag + " section size does not match its record count", section.offset);
    }
}

[[nodiscard]] ParsedNavmesh ParseNavmesh(std::span<const std::uint8_t> bytes)
{
    // Format contract: bahamut-navmesh:docs/mesh-and-nav-files.md
    ByteReader                          reader(bytes);
    const std::span<const std::uint8_t> magic = reader.ReadBytes(kNavmeshMagic.size());
    if (!std::equal(magic.begin(), magic.end(), kNavmeshMagic.begin()))
    {
        throw NavmeshParseError("not an XIVNAV navigation container", 0);
    }

    const std::uint16_t versionMajor = reader.ReadU16();
    reader.Skip(2U);
    const std::uint16_t headerSize   = reader.ReadU16();
    const std::uint32_t sectionCount = reader.ReadU32();
    const std::uint32_t totalSize    = reader.ReadU32();
    reader.Skip(12U);

    if (versionMajor != kNavmeshVersionMajor)
    {
        throw NavmeshParseError(
            "navigation major version " + std::to_string(versionMajor) + " is unsupported",
            6);
    }
    if (headerSize < kHeaderSize)
    {
        throw NavmeshParseError("navigation header is too small", 0x0A);
    }
    if (totalSize != bytes.size())
    {
        throw NavmeshParseError("navigation total size does not match the file", 0x10);
    }

    const std::uint64_t tableEnd =
        static_cast<std::uint64_t>(headerSize) + static_cast<std::uint64_t>(sectionCount) * kSectionEntrySize;
    if (tableEnd > bytes.size())
    {
        throw NavmeshParseError("navigation section table leaves the file", headerSize);
    }

    std::map<std::string, Section> sections;
    reader.Seek(headerSize);
    for (std::uint32_t i = 0; i < sectionCount; ++i)
    {
        const std::uint64_t entryOffset = reader.Position();
        Section             section;
        section.tag    = reader.ReadTag();
        section.offset = reader.ReadU32();
        section.size   = reader.ReadU32();
        section.count  = reader.ReadU32();
        if (section.offset < tableEnd || section.offset > totalSize || section.size > totalSize - section.offset)
        {
            throw NavmeshParseError("navigation section leaves the file", entryOffset);
        }
        sections[section.tag] = section;
    }

    const Section& headSection = RequireSection(sections, "NHED");
    RequireRecords(headSection, kHeadRecordSize);

    reader.Seek(headSection.offset);
    reader.Skip(8U);  // reserved, name string index
    reader.Skip(24U); // agent profile
    reader.Skip(4U);  // reserved
    reader.Skip(8U);  // recast tuning
    reader.Skip(12U); // reserved
    reader.Skip(8U);  // detail tuning
    reader.Skip(8U);  // reserved
    reader.Skip(24U); // bounds
    reader.Skip(4U);  // bounds flags

    ParsedNavmesh parsed;
    parsed.origin.x      = reader.ReadF32();
    parsed.origin.y      = reader.ReadF32();
    parsed.origin.z      = reader.ReadF32();
    parsed.tileWorldSize = reader.ReadF32();
    reader.Skip(8U); // tile grid dimensions; NTIL iterates its own record count
    const std::uint32_t maxTiles = reader.ReadU32();
    const std::uint32_t maxPolys = reader.ReadU32();
    reader.Skip(8U);
    parsed.maxTiles    = static_cast<std::int32_t>(maxTiles);
    parsed.maxPolygons = static_cast<std::int32_t>(maxPolys);

    const Section& dataSection = RequireSection(sections, "NDAT");
    const Section& tileSection = RequireSection(sections, "NTIL");
    RequireRecords(tileSection, kTileRecordSize);

    reader.Seek(tileSection.offset);
    parsed.tiles.reserve(tileSection.count);
    for (std::uint32_t i = 0; i < tileSection.count; ++i)
    {
        const std::uint64_t recordOffset = reader.Position();
        ParsedTile          tile;
        tile.x = static_cast<std::int32_t>(reader.ReadU32());
        tile.y = static_cast<std::int32_t>(reader.ReadU32());
        reader.Skip(4U); // status
        const std::uint32_t dataOffset = reader.ReadU32();
        const std::uint32_t dataSize   = reader.ReadU32();
        reader.Skip(16U);
        tile.declaredPolygonCount = reader.ReadU32();
        reader.Skip(4U);
        tile.declaredOffMeshLinkCount = reader.ReadU32();
        reader.Skip(4U); // name string index

        if (dataOffset > dataSection.size || dataSize > dataSection.size - dataOffset)
        {
            throw NavmeshParseError("NTIL data range is invalid", recordOffset + 12U);
        }

        tile.bytes = bytes.subspan(static_cast<std::size_t>(dataSection.offset + dataOffset), dataSize);
        parsed.tiles.push_back(tile);
    }

    return parsed;
}

[[nodiscard]] std::vector<std::uint8_t> ReadFile(const std::filesystem::path& path)
{
    std::error_code     errorCode;
    const std::uint64_t size = std::filesystem::file_size(path, errorCode);
    if (errorCode)
    {
        throw std::runtime_error("cannot read file size: " + errorCode.message());
    }
    if (size > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max()))
    {
        throw std::runtime_error("navigation file exceeds the addressable size limit");
    }

    std::ifstream input(path, std::ios::binary);
    if (!input)
    {
        throw std::runtime_error("cannot open the navigation file");
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    if (!bytes.empty())
    {
        input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    }
    if (!input || input.peek() != std::ifstream::traits_type::eof())
    {
        throw std::runtime_error("cannot read the complete navigation file");
    }
    return bytes;
}

[[nodiscard]] dtQueryFilter WalkableFilter()
{
    dtQueryFilter filter;
    filter.setIncludeFlags(kWalkablePolygonFlag);
    filter.setExcludeFlags(0);
    return filter;
}

[[nodiscard]] bool ValidExtents(const NavmeshPoint& extents)
{
    return IsFinite(extents) && extents.x > 0.0f && extents.y > 0.0f && extents.z > 0.0f;
}

} // namespace

struct DetourNavmesh::Impl
{
    ~Impl()
    {
        if (query != nullptr)
        {
            dtFreeNavMeshQuery(query);
        }
        if (mesh != nullptr)
        {
            dtFreeNavMesh(mesh);
        }
    }

    dtNavMesh*      mesh  = nullptr;
    dtNavMeshQuery* query = nullptr;
};

bool NavmeshPolygonId::IsValid() const
{
    return value != 0U;
}

DetourNavmesh::DetourNavmesh()
: impl_(std::make_unique<Impl>())
{
}

DetourNavmesh::~DetourNavmesh() = default;

std::unique_ptr<DetourNavmesh> DetourNavmesh::LoadFromFile(
    const std::filesystem::path& path,
    std::string&                 error)
{
    error.clear();
    try
    {
        const std::vector<std::uint8_t> fileBytes = ReadFile(path);
        const ParsedNavmesh             parsed    = ParseNavmesh(fileBytes);

        std::unique_ptr<DetourNavmesh> navmesh(new DetourNavmesh());
        navmesh->impl_->mesh = dtAllocNavMesh();
        if (navmesh->impl_->mesh == nullptr)
        {
            throw std::runtime_error("could not allocate the Detour navigation mesh");
        }

        dtNavMeshParams params{};
        params.orig[0]    = parsed.origin.x;
        params.orig[1]    = parsed.origin.y;
        params.orig[2]    = parsed.origin.z;
        params.tileWidth  = parsed.tileWorldSize;
        params.tileHeight = parsed.tileWorldSize;
        params.maxTiles   = parsed.maxTiles;
        params.maxPolys   = parsed.maxPolygons;
        if (dtStatusFailed(navmesh->impl_->mesh->init(&params)))
        {
            throw std::runtime_error("Detour rejected the navigation parameters");
        }

        for (const ParsedTile& tile : parsed.tiles)
        {
            if (tile.bytes.empty())
            {
                continue;
            }
            if (tile.bytes.size() < sizeof(dtMeshHeader))
            {
                throw std::runtime_error(
                    "navigation tile " + std::to_string(tile.x) + "," + std::to_string(tile.y) +
                    " is smaller than its Detour header");
            }
            if (tile.bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
            {
                throw std::runtime_error("a navigation tile exceeds the Detour size limit");
            }

            unsigned char* copy = static_cast<unsigned char*>(dtAlloc(tile.bytes.size(), DT_ALLOC_PERM));
            if (copy == nullptr)
            {
                throw std::runtime_error("could not allocate a Detour navigation tile");
            }
            std::memcpy(copy, tile.bytes.data(), tile.bytes.size());

            dtTileRef      tileRef = 0;
            const dtStatus status  = navmesh->impl_->mesh->addTile(
                copy,
                static_cast<int>(tile.bytes.size()),
                DT_TILE_FREE_DATA,
                0,
                &tileRef);
            if (dtStatusFailed(status))
            {
                dtFree(copy);
                throw std::runtime_error(
                    "Detour rejected navigation tile " + std::to_string(tile.x) + "," + std::to_string(tile.y));
            }

            navmesh->tileCount_ += 1U;
            navmesh->polygonCount_ +=
                static_cast<std::uint32_t>(tile.declaredPolygonCount + tile.declaredOffMeshLinkCount);
        }
        if (navmesh->tileCount_ == 0U)
        {
            throw std::runtime_error("navigation file contains no built tiles");
        }

        navmesh->impl_->query = dtAllocNavMeshQuery();
        if (navmesh->impl_->query == nullptr ||
            dtStatusFailed(navmesh->impl_->query->init(navmesh->impl_->mesh, kQueryNodePoolSize)))
        {
            throw std::runtime_error("could not initialize the Detour navigation query");
        }
        return navmesh;
    }
    catch (const std::exception& exception)
    {
        error = path.string() + ": " + exception.what();
        return nullptr;
    }
}

bool DetourNavmesh::IsLoaded() const
{
    return impl_->query != nullptr && tileCount_ != 0U;
}

std::uint32_t DetourNavmesh::TileCount() const
{
    return tileCount_;
}

std::uint32_t DetourNavmesh::PolygonCount() const
{
    return polygonCount_;
}

std::optional<NearestNavmeshPolygon> DetourNavmesh::FindNearestPolygon(
    const NavmeshPoint& point,
    const NavmeshPoint& extents) const
{
    if (!IsLoaded() || !IsFinite(point) || !ValidExtents(extents))
    {
        return std::nullopt;
    }

    const dtQueryFilter filter     = WalkableFilter();
    const float         center[3]  = { point.x, point.y, point.z };
    const float         half[3]    = { extents.x, extents.y, extents.z };
    dtPolyRef           polygon    = 0;
    float               nearest[3] = {};
    if (dtStatusFailed(impl_->query->findNearestPoly(center, half, &filter, &polygon, nearest)) || polygon == 0)
    {
        return std::nullopt;
    }

    return NearestNavmeshPolygon{
        NavmeshPolygonId{ static_cast<std::uint64_t>(polygon) },
        NavmeshPoint{ nearest[0], nearest[1], nearest[2] }
    };
}

NavmeshPathCorridor DetourNavmesh::FindPathCorridor(
    const NavmeshPoint& start,
    const NavmeshPoint& end,
    const NavmeshPoint& extents) const
{
    NavmeshPathCorridor result;
    if (!IsLoaded())
    {
        result.error = "no navigation mesh is loaded";
        return result;
    }
    if (!IsFinite(start) || !IsFinite(end) || !ValidExtents(extents))
    {
        result.error = "path query coordinates are invalid";
        return result;
    }

    const dtQueryFilter filter           = WalkableFilter();
    const float         half[3]          = { extents.x, extents.y, extents.z };
    const float         startPosition[3] = { start.x, start.y, start.z };
    const float         endPosition[3]   = { end.x, end.y, end.z };
    dtPolyRef           startRef         = 0;
    dtPolyRef           endRef           = 0;
    float               nearestStart[3]  = {};
    float               nearestEnd[3]    = {};
    if (dtStatusFailed(
            impl_->query->findNearestPoly(startPosition, half, &filter, &startRef, nearestStart)) ||
        startRef == 0)
    {
        result.error = "the start point is not on the navigation mesh";
        return result;
    }
    if (dtStatusFailed(impl_->query->findNearestPoly(endPosition, half, &filter, &endRef, nearestEnd)) || endRef == 0)
    {
        result.error = "the end point is not on the navigation mesh";
        return result;
    }

    std::array<dtPolyRef, kMaxPathPolygons> polygons{};
    int                                     polygonCount = 0;
    const dtStatus                          pathStatus   = impl_->query->findPath(
        startRef,
        endRef,
        nearestStart,
        nearestEnd,
        &filter,
        polygons.data(),
        &polygonCount,
        static_cast<int>(polygons.size()));
    if (dtStatusFailed(pathStatus) || polygonCount == 0)
    {
        result.error = "no corridor connects the two points";
        return result;
    }

    result.partial = dtStatusDetail(pathStatus, DT_PARTIAL_RESULT) ||
                     dtStatusDetail(pathStatus, DT_BUFFER_TOO_SMALL);
    result.corridor.reserve(static_cast<std::size_t>(polygonCount));
    for (int i = 0; i < polygonCount; ++i)
    {
        result.corridor.push_back(NavmeshPolygonId{ static_cast<std::uint64_t>(polygons[static_cast<std::size_t>(i)]) });
    }

    float target[3] = { nearestEnd[0], nearestEnd[1], nearestEnd[2] };
    if (result.partial && dtStatusFailed(
                              impl_->query->closestPointOnPoly(
                                  polygons[static_cast<std::size_t>(polygonCount - 1)],
                                  nearestEnd,
                                  target,
                                  nullptr)))
    {
        result.error = "the partial corridor has no reachable endpoint";
        return result;
    }

    std::array<float, kMaxPathPoints * 3> straightPath{};
    int                                   pointCount         = 0;
    const dtStatus                        straightPathStatus = impl_->query->findStraightPath(
        nearestStart,
        target,
        polygons.data(),
        polygonCount,
        straightPath.data(),
        nullptr,
        nullptr,
        &pointCount,
        kMaxPathPoints);
    if (dtStatusFailed(straightPathStatus) ||
        pointCount == 0)
    {
        result.error = "the corridor could not be converted to path points";
        return result;
    }
    result.partial = result.partial || dtStatusDetail(straightPathStatus, DT_PARTIAL_RESULT) ||
                     dtStatusDetail(straightPathStatus, DT_BUFFER_TOO_SMALL);

    result.points.reserve(static_cast<std::size_t>(pointCount));
    for (int i = 0; i < pointCount; ++i)
    {
        const std::size_t offset = static_cast<std::size_t>(i) * 3U;
        result.points.push_back(
            NavmeshPoint{ straightPath[offset], straightPath[offset + 1U], straightPath[offset + 2U] });
    }
    result.found = true;
    return result;
}

std::optional<NavmeshPoint> DetourNavmesh::ClampStraightMovement(
    const NavmeshPoint& start, const NavmeshPoint& end) const
{
    if (!std::isfinite(start.x) || !std::isfinite(start.y) || !std::isfinite(start.z) ||
        !std::isfinite(end.x) || !std::isfinite(end.y) || !std::isfinite(end.z))
    {
        return std::nullopt;
    }
    const NavmeshPoint extents{ 2.0f, 2.0f, 2.0f };
    const auto         nearest = FindNearestPolygon(start, extents);
    if (!nearest)
    {
        return std::nullopt;
    }
    dtQueryFilter filter;
    filter.setIncludeFlags(kWalkablePolygonFlag);
    const float                             from[3]{ nearest->point.x, nearest->point.y, nearest->point.z };
    const float                             to[3]{ end.x, end.y, end.z };
    float                                   fraction = 0.0f;
    float                                   normal[3]{};
    std::array<dtPolyRef, kMaxPathPolygons> visited{};
    int                                     visitedCount = 0;
    const auto                              status       = impl_->query->raycast(static_cast<dtPolyRef>(nearest->polygon.value), from, to, &filter, &fraction, normal, visited.data(), &visitedCount, static_cast<int>(visited.size()));
    if (dtStatusFailed(status) || dtStatusDetail(status, DT_BUFFER_TOO_SMALL))
    {
        return std::nullopt;
    }
    const double       distance = std::hypot(end.x - start.x, end.z - start.z);
    const double       t        = fraction > 1.0f ? 1.0 : std::clamp(static_cast<double>(fraction) - (distance > 0.001 ? 0.10 / distance : 1.0), 0.0, 1.0);
    const NavmeshPoint candidate{ static_cast<float>(start.x + (end.x - start.x) * t),
                                  static_cast<float>(start.y + (end.y - start.y) * t),
                                  static_cast<float>(start.z + (end.z - start.z) * t) };
    const auto         floor = FindNearestPolygon(candidate, extents);
    return floor ? std::optional{ floor->point } : std::nullopt;
}

bool DetourNavmesh::HasLineOfSight(
    const NavmeshPoint& start,
    const NavmeshPoint& end,
    const NavmeshPoint& extents) const
{
    const auto nearest = FindNearestPolygon(start, extents);
    if (!nearest || !IsFinite(end))
    {
        return false;
    }
    // Resolve sight targets within one horizontal and eight vertical yalms.
    constexpr NavmeshPoint kSightTargetQueryExtents{ 1.0f, 8.0f, 1.0f };
    // Allow half a yalm of horizontal mesh-edge projection for sight.
    constexpr float kSightTargetProjectionToleranceYalms = 0.5f;
    const auto      target                               = FindNearestPolygon(end, kSightTargetQueryExtents);
    if (!target)
    {
        // Unresolved targets remain visible for playability.
        return true;
    }
    if (std::hypot(target->point.x - end.x, target->point.z - end.z) >
        kSightTargetProjectionToleranceYalms)
    {
        return false;
    }

    const dtQueryFilter                     filter = WalkableFilter();
    const float                             from[3]{ nearest->point.x, nearest->point.y, nearest->point.z };
    const float                             to[3]{ target->point.x, target->point.y, target->point.z };
    float                                   fraction = 0.0f;
    float                                   normal[3]{};
    std::array<dtPolyRef, kMaxPathPolygons> visited{};
    int                                     visitedCount = 0;
    const dtStatus                          status       = impl_->query->raycast(
        static_cast<dtPolyRef>(nearest->polygon.value), from, to, &filter, &fraction, normal, visited.data(), &visitedCount, static_cast<int>(visited.size()));
    return dtStatusSucceed(status) && !dtStatusDetail(status, DT_BUFFER_TOO_SMALL) &&
           std::isfinite(fraction) && fraction >= 1.0f && visitedCount > 0 &&
           visited[static_cast<std::size_t>(visitedCount - 1)] == static_cast<dtPolyRef>(target->polygon.value);
}

std::optional<float> DetourNavmesh::RaycastDistance(
    const NavmeshPoint& start,
    const NavmeshPoint& end,
    const NavmeshPoint& extents) const
{
    if (!IsFinite(start) || !IsFinite(end))
    {
        return std::nullopt;
    }
    const auto nearest = FindNearestPolygon(start, extents);
    if (!nearest)
    {
        return std::nullopt;
    }
    const float length = std::hypot(end.x - start.x, end.z - start.z);
    if (length <= 0.0f)
    {
        return 0.0f;
    }
    const dtQueryFilter filter = WalkableFilter();
    const float         from[3]{ nearest->point.x, nearest->point.y, nearest->point.z };
    // The end keeps the start height: the ray only decides where it leaves the mesh.
    const float               to[3]{ end.x, nearest->point.y, end.z };
    float                     fraction = 0.0f;
    float                     normal[3]{};
    std::array<dtPolyRef, 16> visited{};
    int                       visitedCount = 0;
    const dtStatus            status       = impl_->query->raycast(
        static_cast<dtPolyRef>(nearest->polygon.value), from, to, &filter, &fraction, normal, visited.data(), &visitedCount, static_cast<int>(visited.size()));
    // A full visited buffer only truncates the polygon list; the hit fraction stays valid.
    if (dtStatusFailed(status) || std::isnan(fraction))
    {
        return std::nullopt;
    }
    // An unobstructed ray reports a fraction past 1.
    return fraction >= 1.0f ? length : std::max(0.0f, fraction) * length;
}

std::optional<NavmeshPoint> DetourNavmesh::MoveAlongSurface(
    const NavmeshPoint& start,
    const NavmeshPoint& end,
    const NavmeshPoint& extents) const
{
    const auto nearest = FindNearestPolygon(start, extents);
    if (!nearest || !IsFinite(end))
    {
        return std::nullopt;
    }
    const dtQueryFilter                     filter = WalkableFilter();
    const float                             from[3]{ nearest->point.x, nearest->point.y, nearest->point.z };
    const float                             to[3]{ end.x, end.y, end.z };
    float                                   surface[3]{};
    std::array<dtPolyRef, kMaxPathPolygons> visited{};
    int                                     visitedCount = 0;
    const dtStatus                          status       = impl_->query->moveAlongSurface(
        static_cast<dtPolyRef>(nearest->polygon.value), from, to, &filter, surface, visited.data(), &visitedCount, static_cast<int>(visited.size()));
    if (dtStatusFailed(status) || dtStatusDetail(status, DT_BUFFER_TOO_SMALL) || visitedCount == 0)
    {
        return std::nullopt;
    }
    // getPolyHeight rejects some boundary points returned by moveAlongSurface.
    float projected[3]{};
    if (dtStatusFailed(impl_->query->closestPointOnPoly(
            visited[static_cast<std::size_t>(visitedCount - 1)], surface, projected, nullptr)))
    {
        return std::nullopt;
    }
    return NavmeshPoint{ projected[0], projected[1], projected[2] };
}

std::optional<NavmeshPoint> DetourNavmesh::SnapToGround(
    const NavmeshPoint& point,
    const NavmeshPoint& extents) const
{
    const std::optional<NearestNavmeshPolygon> nearest = FindNearestPolygon(point, extents);
    if (!nearest.has_value())
    {
        return std::nullopt;
    }

    const dtPolyRef polygon     = static_cast<dtPolyRef>(nearest->polygon.value);
    const float     position[3] = { point.x, point.y, point.z };
    float           height      = 0.0f;
    if (dtStatusFailed(impl_->query->getPolyHeight(polygon, position, &height)))
    {
        return std::nullopt;
    }
    return NavmeshPoint{ point.x, height, point.z };
}

} // namespace bahamut::common
