#include "battle/battle_displacement.h"

#include "db/database.h"
#include "log/log.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace bahamut::map
{
namespace
{

double DistanceSquared(double x, double z)
{
    return x * x + z * z;
}

CharacterPosition along(const CharacterPosition& start, const CharacterPosition& end, double t)
{
    return { start.x + (end.x - start.x) * t,
             start.y + (end.y - start.y) * t,
             start.z + (end.z - start.z) * t,
             start.rotation };
}

bool clipSlab(double start, double delta, double minimum, double maximum, double& first, double& last)
{
    if (std::abs(delta) < 0.000001)
    {
        return start >= minimum && start <= maximum;
    }
    double enter = (minimum - start) / delta;
    double leave = (maximum - start) / delta;
    if (enter > leave)
    {
        std::swap(enter, leave);
    }
    first = std::max(first, enter);
    last  = std::min(last, leave);
    return first <= last;
}

std::optional<double> objectHit(const BattleObjectCollision& object,
                                const CharacterPosition&     start,
                                const CharacterPosition&     end)
{
    if (!object.enabled || (object.height > 0.0 &&
                            (std::max(start.y, end.y) < object.position.y - object.height * 0.5 ||
                             std::min(start.y, end.y) > object.position.y + object.height * 0.5)))
    {
        return std::nullopt;
    }
    const double cos   = std::cos(object.position.rotation);
    const double sin   = std::sin(object.position.rotation);
    const auto   local = [&](const CharacterPosition& p)
    {
        const double x = p.x - object.position.x;
        const double z = p.z - object.position.z;
        return std::pair{ x * cos + z * sin, -x * sin + z * cos };
    };
    const auto [sx, sz] = local(start);
    const auto [ex, ez] = local(end);
    const double dx     = ex - sx;
    const double dz     = ez - sz;
    double       entry  = 1.0;
    if (object.box)
    {
        const double hw     = object.width * 0.5;
        const double hd     = object.depth * 0.5;
        const auto   inside = [&](double x, double z)
        {
            return std::abs(x) <= hw && std::abs(z) <= hd;
        };
        if (inside(sx, sz))
        {
            const double before = std::min(hw - std::abs(sx), hd - std::abs(sz));
            const double after  = std::min(hw - std::abs(ex), hd - std::abs(ez));
            return !inside(ex, ez) || after <= before ? std::nullopt : std::optional<double>{ 0.0 };
        }
        double first = 0.0;
        double last  = 1.0;
        if (!clipSlab(sx, dx, -hw, hw, first, last) ||
            !clipSlab(sz, dz, -hd, hd, first, last))
        {
            return std::nullopt;
        }
        entry = first;
    }
    else
    {
        const double radiusSquared = object.radius * object.radius;
        const double before        = DistanceSquared(sx, sz);
        if (before < radiusSquared)
        {
            return DistanceSquared(ex, ez) >= before ? std::nullopt : std::optional<double>{ 0.0 };
        }
        const double a = DistanceSquared(dx, dz);
        if (a < 0.0001)
        {
            return DistanceSquared(ex, ez) >= radiusSquared ? std::nullopt : std::optional<double>{ 0.0 };
        }
        const double b    = 2.0 * (sx * dx + sz * dz);
        const double c    = before - radiusSquared;
        const double disc = b * b - 4.0 * a * c;
        if (disc < 0.0)
        {
            return std::nullopt;
        }
        const double first  = (-b - std::sqrt(disc)) / (2.0 * a);
        const double second = (-b + std::sqrt(disc)) / (2.0 * a);
        entry               = first >= 0.0 && first <= 1.0 ? first : second;
        if (entry < 0.0 || entry > 1.0)
        {
            return std::nullopt;
        }
    }
    const double length = std::hypot(end.x - start.x, end.z - start.z);
    return length < 0.0001 ? 0.0 : std::max(0.0, entry - 0.08 / length);
}

} // namespace

bool IsFiniteBattlePosition(const CharacterPosition& position)
{
    return std::isfinite(position.x) && std::isfinite(position.y) &&
           std::isfinite(position.z) && std::isfinite(position.rotation);
}

std::optional<CharacterPosition> ClampBattleBoundary(
    const BattleMovementBoundary& boundary,
    const CharacterPosition&      start,
    const CharacterPosition&      requested)
{
    if (!IsFiniteBattlePosition(start) || !IsFiniteBattlePosition(requested) ||
        !std::isfinite(boundary.x) || !std::isfinite(boundary.z) ||
        !std::isfinite(boundary.a) || !std::isfinite(boundary.b))
    {
        return std::nullopt;
    }
    const double dx       = requested.x - start.x;
    const double dz       = requested.z - start.z;
    double       fraction = 1.0;
    switch (boundary.kind)
    {
        case BattleBoundaryKind::None:
            break;
        case BattleBoundaryKind::Circle:
        {
            if (boundary.a < 0.0)
            {
                return std::nullopt;
            }
            const double sx            = start.x - boundary.x;
            const double sz            = start.z - boundary.z;
            const double radiusSquared = boundary.a * boundary.a;
            if (DistanceSquared(sx, sz) > radiusSquared + 0.0001)
            {
                return std::nullopt;
            }
            if (DistanceSquared(requested.x - boundary.x, requested.z - boundary.z) > radiusSquared + 0.0001)
            {
                const double a     = DistanceSquared(dx, dz);
                const double b     = 2.0 * (sx * dx + sz * dz);
                const double inset = std::max(0.0, boundary.a - 0.1);
                const double c     = DistanceSquared(sx, sz) - inset * inset;
                if (a < 0.000001)
                {
                    return std::nullopt;
                }
                const double discriminant = b * b - 4.0 * a * c;
                if (discriminant < 0.0)
                {
                    return start;
                }
                fraction = (-b + std::sqrt(discriminant)) / (2.0 * a);
                if (fraction < 0.0 || fraction > 1.0)
                {
                    return start;
                }
            }
            break;
        }
        case BattleBoundaryKind::Rectangle:
        {
            const double minX = std::min(boundary.x, boundary.a);
            const double maxX = std::max(boundary.x, boundary.a);
            const double minZ = std::min(boundary.z, boundary.b);
            const double maxZ = std::max(boundary.z, boundary.b);
            if (start.x < minX || start.x > maxX || start.z < minZ || start.z > maxZ)
            {
                return std::nullopt;
            }
            double first = 0.0;
            if (!clipSlab(start.x, dx, minX, maxX, first, fraction) ||
                !clipSlab(start.z, dz, minZ, maxZ, first, fraction))
            {
                return std::nullopt;
            }
            break;
        }
        case BattleBoundaryKind::Line:
        {
            const double before              = (start.x - boundary.x) * boundary.a + (start.z - boundary.z) * boundary.b;
            const double after               = (requested.x - boundary.x) * boundary.a + (requested.z - boundary.z) * boundary.b;
            const double normalLengthSquared = DistanceSquared(boundary.a, boundary.b);
            if (normalLengthSquared < 0.000001)
            {
                return std::nullopt;
            }
            if (after >= -0.0001)
            {
                break;
            }
            if (before < -0.0001)
            {
                return std::nullopt;
            }
            const double inset = 0.1 * std::sqrt(normalLengthSquared);
            fraction           = before <= inset ? 0.0 : std::clamp((inset - before) / (after - before), 0.0, 1.0);
            break;
        }
    }
    return along(start, requested, fraction);
}

std::optional<CharacterPosition> ResolveBattleDrawInEndpoint(
    const CharacterPosition&               start,
    const CharacterPosition&               origin,
    const BattleMovementBoundary&          boundary,
    const NavmeshProvider&                 navmesh,
    std::span<const BattleObjectCollision> collisions)
{
    CharacterPosition candidate = origin;
    for (int pass = 0; pass < 3; ++pass)
    {
        const auto bounded = ClampBattleBoundary(boundary, start, candidate);
        if (!bounded)
        {
            return std::nullopt;
        }
        const auto floor = navmesh.ClampStraightBattleMovement(start, *bounded);
        if (!floor || !IsFiniteBattlePosition(*floor))
        {
            return std::nullopt;
        }
        CharacterPosition grounded = *floor;
        double            earliest = 2.0;
        for (const BattleObjectCollision& object : collisions)
        {
            const auto hit = objectHit(object, start, grounded);
            if (hit && *hit < earliest)
            {
                earliest = *hit;
            }
        }
        if (earliest <= 1.0)
        {
            grounded = along(start, grounded, earliest);
        }
        const auto checked = ClampBattleBoundary(boundary, start, grounded);
        if (!checked)
        {
            return std::nullopt;
        }
        if (std::abs(checked->x - grounded.x) <= 0.001 && std::abs(checked->z - grounded.z) <= 0.001)
        {
            grounded.rotation = start.rotation;
            return IsFiniteBattlePosition(grounded) ? std::optional{ grounded } : std::nullopt;
        }
        candidate = *checked;
    }
    return std::nullopt;
}

std::vector<BattleObjectCollision> LoadBattleObjectCollisions()
{
    auto table = db::PreparedStmt("SELECT COUNT(*) AS count FROM information_schema.tables "
                                  "WHERE table_schema = DATABASE() AND table_name = 'server_object_collision'");
    if (!table || table->Type() != db::ResultSetType::Select || !table->Next())
    {
        throw std::runtime_error("object collision table discovery failed");
    }
    if (table->Get<std::uint32_t>("count") == 0)
    {
        ShowInfoFmt("object collision: optional server_object_collision table absent");
        return {};
    }
    auto columns = db::PreparedStmt("SELECT column_name FROM information_schema.columns "
                                    "WHERE table_schema = DATABASE() AND table_name = 'server_object_collision'");
    if (!columns || columns->Type() != db::ResultSetType::Select)
    {
        throw std::runtime_error("object collision column discovery failed");
    }
    bool hasShape = false;
    while (columns->Next())
    {
        hasShape = hasShape || columns->Get<std::string>("column_name") == "shape";
    }
    const std::string shapeColumns = hasShape ? "shape, width, depth, rotation" : "'circle' AS shape, radius * 2 AS width, radius * 2 AS depth, 0 AS rotation";
    auto              rows         = db::PreparedStmt("SELECT id, uniqueId, zoneId, privateAreaName, privateAreaLevel, "
                                                      "positionX, positionY, positionZ, radius, height, enabled, " +
                                                      shapeColumns +
                                                      " FROM server_object_collision ORDER BY id");
    if (!rows || rows->Type() != db::ResultSetType::Select)
    {
        throw std::runtime_error("object collision rows failed");
    }
    std::vector<BattleObjectCollision> result;
    while (rows->Next())
    {
        BattleObjectCollision row;
        row.id               = rows->Get<std::uint32_t>("id");
        row.uniqueId         = rows->Get<std::string>("uniqueId");
        row.zoneId           = rows->Get<std::uint32_t>("zoneId");
        row.privateAreaName  = rows->Get<std::string>("privateAreaName");
        row.privateAreaLevel = rows->Get<std::uint32_t>("privateAreaLevel");
        row.position         = { rows->Get<double>("positionX"), rows->Get<double>("positionY"), rows->Get<double>("positionZ"), rows->Get<double>("rotation") };
        row.box              = rows->Get<std::string>("shape") == "box";
        const double radius  = rows->Get<double>("radius");
        const double width   = rows->Get<double>("width");
        const double depth   = rows->Get<double>("depth");
        const double height  = rows->Get<double>("height");
        if (!std::isfinite(radius) || !std::isfinite(width) ||
            !std::isfinite(depth) || !std::isfinite(height))
        {
            throw std::runtime_error("object collision row has non-finite geometry");
        }
        row.radius  = std::max(0.05, radius);
        row.width   = width;
        row.depth   = depth;
        row.width   = std::max(0.05, row.width > 0.0 ? row.width : row.radius * 2.0);
        row.depth   = std::max(0.05, row.depth > 0.0 ? row.depth : row.radius * 2.0);
        row.height  = std::max(0.0, height);
        row.enabled = rows->Get<std::uint32_t>("enabled") != 0;
        if (!IsFiniteBattlePosition(row.position) || !std::isfinite(row.radius) ||
            !std::isfinite(row.width) || !std::isfinite(row.depth) || !std::isfinite(row.height))
        {
            throw std::runtime_error("object collision row has non-finite geometry");
        }
        result.push_back(std::move(row));
    }
    return result;
}

} // namespace bahamut::map
