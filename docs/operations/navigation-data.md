# Navigation data

Navigation meshes are optional. The server runs without them and does not ship
them. The `navmeshes/` directory is ignored and absent from a fresh clone, so
create it at the repository root before adding files.

## Without meshes

Map takes the straight-line fallback in every zone. Mobs path directly toward
their goal and ignore walls and slopes that a mesh would route around. The
loader logs one info message when the directory is absent and one warning per
zone when a file under an existing directory is missing or unreadable. Neither
stops startup. [Pathfinding](../gameplay/pathfinding.md#zone-loading) describes
the loader and the fallback.

## Where meshes come from

The [bahamut-navmesh](https://github.com/BahamutXIV/bahamut-navmesh) tool builds
`.nav` files from a Final Fantasy XIV 1.23b client installation you are
entitled to use. Its
[navigation workflow](https://github.com/BahamutXIV/bahamut-navmesh/blob/main/docs/navmesh-consumer.md)
covers building, checking, and staging them under the names the server loads.

## Where to put them

Copy the runtime-named files into `navmeshes/` at the repository root. Map
reads `navmeshes/<zone_name>.nav` relative to its working directory. The name
is the zone's `zone_name` in `data/zones/<zone>/zone.yaml`, for example
`fst0Office01.nav`. It is not the enum-style name used inside the navmesh
repository.

Only zones with `load_nav_mesh: 1` in their `zone.yaml` read a file. Restart map
after adding or replacing files.

The Docker images do not contain `navmeshes/`, and the Compose files define no
mount for it.
