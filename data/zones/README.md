# Zone data

Each directory under `data/zones/` owns one zone's authored records, grouped by
record type. The directory name is free-form. The `id` inside `zone.yaml` is
the zone's identity. Loaders find a zone's files through that id, so a record
file never repeats the directory name.

| File | Record type | Consumers |
|---|---|---|
| `zone.yaml` | The zone's `zones` row: every column, `NULL` as `null`, `place_name` exactly as stored including client markup such as `[@1F]` | `data/codegen/zones.yaml` renders `sql/zones.sql` |
| `mobs.yaml` | The zone's mob templates and spawn homes | Map startup; see the [population guide](../../docs/gameplay/mob-population.md) |
| `entrances.yaml` | The zone's `zone_entrances` rows: arrival points keyed by explicit `id`; the zone is the directory's | `data/codegen/zone_entrances.yaml` renders `sql/zone_entrances.sql` |
| `private_areas.yaml` | The zone's `zone_private_areas` rows (the zone is the parent), keyed by explicit `id`; an optional `comment` is emitted above its row | `data/codegen/zone_private_areas.yaml` renders `sql/zone_private_areas.sql` |
| `aetheryte_landings.yaml` | The aetherytes that land a player in the zone: `id`, a `place` label, `position_x/y/z` and `rotation` | `data/codegen/aetheryte_spawns.yaml` renders `sql/aetheryte_spawns.sql` and `scripts/data/aetheryte_landings.lua` (`bahamut.aetheryte.teleportPositions`) |
| `zone_lines.yaml` | The loading-screen crossings that leave the zone (the directory is the source zone): `id`, a `source_bounding_box` with `x1 z1 x2 z2 height_min height_max` (null heights mean no band), the destination zone, `spawn_type`, landing `destination_x/y/z`, `destination_rotation` and `destination_lateral_spread` | `data/codegen/zone_lines.yaml` renders `sql/zone_lines.sql` |
| `seamless_bounds.yaml` | The same-region boxes whose `zone1_id` is the directory's zone: `id`, `region_id`, `zone2_id` and `zone1_bounding_box`, `zone2_bounding_box` and `merge_bounding_box`, each with `x1 z1 x2 z2 height_min height_max`; `z` is world z | `data/codegen/seamless_zone_change_bounds.yaml` renders `sql/seamless_zone_change_bounds.sql` |
| `spawns.yaml` | The zone's actor placements: `actor_spawn_locations` columns with the explicit `id` (its `zone_id` must equal the directory's zone), the matching `spawn_actor_replays` row as a nested `replay` record and the `actor_spawn_quest_gates` rows as a nested `quest_gate` record whose `quest_id` is one id or a list; a `#` comment above a record holds its rationale | `tools/codegen/build_zone_spawn_seeds.py` writes `sql/actor_spawn_locations.sql`, `sql/spawn_actor_replays.sql` and `sql/actor_spawn_quest_gates.sql` |

Every directory carries a `zone.yaml`. The other files are optional, and a
directory without one simply has no such records. `tools/codegen/zone_data.py`
is the shared loader: it keys directories by `id`, rejects duplicate or missing
ids and duplicate YAML keys, and rejects a record file in a directory with no
`zone.yaml`.

Each seed is a descriptor under `data/codegen/` that names the record file,
its columns and the template that renders it. After editing a record file that
a descriptor reads, run `python -m tools.codegen --family <descriptor>`.
`--check` compares the generated files byte for byte, and
`python -m tools.codegen --check` checks every seed and builder.

Each record file other than `zone.yaml` and `mobs.yaml` is a single list
named after the file, and the seeds order rows by `id`. In the private area and
crossing files, a record's optional `comment` is emitted above its row. A note
that covers several rows sits on the lowest-id row it covers, and table-level
contract comments stay in the generated SQL header. The entrance seeds take
their `@ZONE_*` constants from the zone pins in `data/enums/zone.yaml`, so a
record in a zone without a pin is rejected. In `aetheryte_landings.yaml`,
`place` is the trailing comment of the Lua row. Aetheryte link tables
(`parentLinks`, `childLinks`) are not landings. `data/aetheryte_topology.yaml`
generates them into `scripts/data/aetheryte.lua`. Placements whose `zone_id` has
no `zones` row, such as zone 1 which the native actor lookup skips, live in
`data/zones/unregistered_spawns.yaml`, which the spawn builder reads beside the
per-zone files.

## Sources and field notes

`region_id` and `zone_name` are client-validated against
xivl-client-data:manifests/zone_internal_names.json
and rows that depart from it say so in a comment beside the field.
`server_ip` and `server_port` are Bahamut deployment configuration.

A populace placement's `animation_id` is its idle motion pack. A nonzero value
also spawns the NPC with icon 1 and, for the captured populace classes, the
init tail `false,false,0,1,1`. Zero sends `false,false,0,1,"TEST"`. Every
script actor spawn repeats its position as a stationary `0x00CF` after `0x00CE`.
Retail captures: xivl-captures:sources/pcap-1.23b/manifest.yaml.

`load_nav_mesh` enables the 65 zone IDs with reconciled FFXIV 1.23b geometry
and staged runtime navmeshes. Unresolved MapLayout selections remain disabled.

Zones 238, 239 and 240 are secondary zone-group members used as InstanceRaid
duties. AreaBaseClass consumes the server-supplied isInstanceRaid constructor
field. Sources:

- xivl-client-data:manifests/tables.json (source path: csv/zoneGroupParam.csv)
- xivl-client-data:manifests/tables.json (source path: csv/xtx_raidDungeon.csv)
- xivl-client-scripts:manifests/scripts.json (source path: lua/scripts/area/areabaseclass.lua)
