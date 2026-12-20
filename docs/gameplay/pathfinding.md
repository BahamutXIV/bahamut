# Navmesh and pathfinding

Map exposes a zone navmesh provider and a state machine for following paths. The
provider may return a loaded mesh or the straight-line fallback.

## Zone loading

`LoadZoneNavmesh` calls the configured loader only when the zone enables
`loadNavMesh`. A disabled zone has no mesh handle and resolves through
`StraightLineNavmesh`. An enabled zone takes the same fallback when the
navmesh directory is absent, and the loader logs that once at info level. A
zone file that is missing or unreadable under an existing directory logs a
warning once per zone.

The 65 zone IDs with reconciled FFXIV 1.23b geometry enable navmesh loading.
Their runtime files use the internal `zones.zone_name` stem under the
ignored `navmeshes/` directory. [Navigation data](../operations/navigation-data.md)
says where the files come from and where to put them. Zones whose MapLayout
selection remains unknown keep the straight-line fallback.

[`navmesh_loader.h`](../../src/map/navigation/navmesh_loader.h) owns the loader
interface, handle, and zone provider. The Detour wrapper lives behind
[`detour_navmesh.h`](../../src/common/navmesh/detour_navmesh.h). Zone flags are
canonical in each zone's [`zone.yaml`](../../data/zones/README.md).

## Path following

[`navmesh_provider.h`](../../src/map/navigation/navmesh_provider.h) owns
`NavmeshProvider`, its `GetPath` and `GetPathInRange` requests, and the
straight line fallback.

The straight line provider returns a direct path. A provider backed by a mesh
may replace that path without changing its caller.

## Mob movement

Mob movement in
[`map_runtime_mob_combat.cpp`](../../src/map/map_runtime_mob_combat.cpp) requests
a path from the zone provider. Loaded zones use the navmesh provider. Zones
without a loaded mesh use the straight-line provider. Each step on a loaded mesh
stays on connected walkable polygons and takes its height from the final visited
polygon. Step distance is speed multiplied by elapsed time.

Partial paths are accepted when their endpoint is within the larger of one
horizontal yalm or the movement stop ring, and within one vertical yalm of the
goal. Helper linking also accepts near partial paths with the default one-yalm
horizontal tolerance. A clamped step that makes progress sends the stopped
movement state. A clamp within the stop tolerance of the step's starting position
restores that position and reports no path. Roam then abandons its destination,
and Returning takes its no-path despawn and respawn handling. Engaged retains its
target, except that an ambient mob on a loaded mesh gives up like a leash after six
seconds of blocked chase ticks, counted tick by tick while the target stays out of
attack reach. A tick is blocked when it finds no route to the target or the target
stands inside the stop ring, above attack height, with no mesh route to it. A tick
that ends before the chase, such as a stun, adds nothing; any other chase tick
restarts the count.
Exhausted, rejected, or clamped routes wait one second before retrying an
unchanged goal from the same position. A changed goal or position allows an
earlier retry.

With a loaded mesh, passive sight detection requires a clear walkability ray
from the mob's projected position to the player's projected position, ending on
the player's resolved polygon. Target resolution searches one horizontal yalm
and eight vertical yalms. A resolved target must project by at most half a
horizontal yalm. An unresolved target remains visible for playability. These
distances and the retry wait are calibration policies. Other passive senses
retain their own admission rules.
