# Data

The `data/` tree holds versioned inputs for Codegen, parity checks, and runtime
catalogs. Raw client files and other assets do not belong here.

## File index

Every top-level data input under `data/`. The sections below describe the entries
that need more than a line.

| Entry | Holds |
|---|---|
| `aetheryte_topology.yaml` | Aetheryte regions, links, gate pairs and city aetherytes |
| `client_quest_methods.json` | Method names of the client quest and default-talk classes, checked against delegated events |
| `codegen/` | Seed descriptors that render SQL tables and Lua tables from per-zone and other data |
| `combat_parameters.yaml` | Calibration for automatic attacks and spell MP |
| `content_mob_drops.yaml` | Kill drops by actor class for Behest and guildleve mobs |
| `consumable_effects.yaml` | Food and medicine effect catalog |
| `crafting_facility.yaml` | Crafting facility providers and tier prices |
| `display_names.yaml` | English display names by id, behind the `display_name` enum pins |
| `emotes.yaml` | Emote command ids, animation ids and description text ids |
| `enums/` | Append-only emitted-name pins for the generated enum tables |
| `fishing.yaml` | Fishing pools, bait rules and areas |
| `game_messages.yaml` | English game message text by id |
| `gathering.yaml` | Gathering node policy, pools and points |
| `gc_seal_shop_items.csv` | Grand Company seal shop rows |
| `guildleve_bonus_chests.yaml` | Guildleve completion chest odds, tiers, reward pools and captured positions |
| `guildleve_rewards.yaml` | Per-leve Guildleve completion gil |
| `guildleves/` | Per-region Guildleve definitions |
| `item_compatibility.yaml` | Class and job equipment eligibility matrix |
| `journal_markers.yaml` | Client-locked journal map-marker ids |
| `lua_bindings.json` | Lua binding descriptors for the generated LuaLS specifications |
| `materia_conversion.yaml` | Materia conversion host flags and rows |
| `mob_part_rules.yaml` | Part-break rules for mob skills |
| `mob_pools.yaml` | Globally reusable mob profiles |
| `mob_race_parts.yaml` | Race part masks and client part names |
| `monster_speeds.yaml` | Monster walk and run speeds by actor class |
| `opcodes.json` | Packet identifiers by connection and direction |
| `open_world_coffers.yaml` | Open-world coffer posts, keys, rewards and refill timers |
| `quest_enpc_conditions.yaml` | Event-condition table for starter-zone quest actors |
| `quest_texts.yaml` | English quest text by sheet and id |
| `quests.yaml` | Quest identifiers, actor names, display names, levels and groupings |
| `regions/` | Per-region records and weather schedules |
| `schemas/` | JSON schemas for the enum pins and the codegen seed descriptors |
| `spell_magnitudes.csv` | Spell magnitude values by action id |
| `starter_profiles.yaml` | Starter towns, class, guardian and tribe loadouts |
| `staticactor_class_paths.json` | Static script-actor identifiers and class paths |
| `status_effects.yaml` | Status effect rows and their loss flags |
| `traits.yaml` | English trait names by id |
| `ui_texts.yaml` | English UI text by id |
| `weather.yaml` | Weather ids and names |
| `zones/` | One directory per zone, described in [zones/README.md](zones/README.md) |

## Evidence

Every promoted table follows the [evidence standard](../docs/evidence.md).
Provenance belongs in the manifest source header. Consumer code links the
local manifest rather than repeating its external origin.

The evidence guide indexes the public reference tables and their tiers.
Individual manifests own their schema and values.

[`consumable_effects.yaml`](consumable_effects.yaml) owns the promoted food and
medicine effect catalog. Its Lua projection, `scripts/data/consumables.lua`,
carries the data to the runtime while preserving the calibration grade of the
eLeMeN effect values. Every medicine row states a `use_family`: the native use path that handles it,
or `none` when only the Lua handler applies. CMake generates the C++ per-item
rule table from the rows that name a path, and the generator checks their
effects, modifiers and caps against that path. The `rules` block also owns
the Medicated marker duration, read by both the C++ rule header and Lua.

[`status_effects.yaml`](status_effects.yaml) owns the status rows, and its `flags`
decide what a player loses on death, zoning and class or job change.

[`item_compatibility.yaml`](item_compatibility.yaml) owns the promoted class/job
eligibility matrix and the skills whose cell gives an item its full values.
CMake generates its C++ masks from this local source. The
source header records the retail table and equipment-reader findings.

[`aetheryte_topology.yaml`](aetheryte_topology.yaml) owns the aetheryte regions,
parent and child links, gate pairs and city aetherytes. It generates
`scripts/data/aetheryte.lua` and the C++ region tables.

## Mob population

[`mob_pools.yaml`](mob_pools.yaml) owns globally reusable mob
profiles. Each `zones/<place-name>/mobs.yaml` owns one zone's templates and
spawn homes. Map startup loads those typed YAML records directly.

[`zones/`](zones/README.md) holds one directory per zone. Each `zone.yaml`
owns that zone's `zones` seed row, and `sql/zones.sql` is generated from them.
Each zone directory also owns its non-mob records, such as entrances, private
areas, Aetheryte landings, zone lines and seamless bounds.
[`zones/README.md`](zones/README.md) lists the files and their SQL outputs.

The [population guide](../docs/gameplay/mob-population.md) owns authoring,
identity, validation, and the dataset source citation. The repository-wide
[position convention](../docs/conventions.md#position-coordinates) applies to
all authored coordinates and rotation.

[`content_mob_drops.yaml`](content_mob_drops.yaml) owns the kill drops of mobs
that a Behest or a guildleve spawns, keyed by actor class. Such a mob rolls
its class row when its own placement carries no loot. Each row is
`{item, quantity, chance}`, with `chance` a percent as in the zone loot lists.
Map startup loads it with the population and refuses an unknown class or item,
a chance outside (0, 100] or a repeated item. The values are calibration.

[`monster_speeds.yaml`](monster_speeds.yaml) owns monster walk and run speeds,
keyed by actor class. A listed class spawns with its row and moves its server
position at those speeds. An unlisted class uses walk 2 and run 5. An authored
run speed scales walk by the class ratio. An airborne class also lists `hover`
heights in yalms. Each actor keeps one of them, and an unlisted class uses 0.
Map startup loads the file with the population and refuses an unknown class or
a speed or height that is not positive.

[`mob_race_parts.yaml`](mob_race_parts.yaml) owns race part masks and client
part names. [`mob_part_rules.yaml`](mob_part_rules.yaml) owns part-break
weaponskills, keyword matching, break share and incapacitation duration. Map
startup validates both and precomputes each mob skill's required parts.

[`guildleve_bonus_chests.yaml`](guildleve_bonus_chests.yaml) owns guildleve
completion chest odds, tiers, lifetime, reward pools and captured positions.
[`guildleve_rewards.yaml`](guildleve_rewards.yaml) owns each leve's levequest,
completion, difficulty bonus and faction bonus gil. Map startup validates both
with the other static data.

[`regions/`](regions) holds one directory per client region. Each
`region.yaml` records the region id, name and zone-master patterns. Its place
names are reference only and never decide zone or weather membership. A
region's `weather_pool` list in `region.yaml` holds its fallback weather IDs,
from which `sql/region_weather_pool.sql` is generated. A region's
`weather_rotation.yaml` owns its weather schedule, described in
[Weather schedule](#weather-schedule).

[`open_world_coffers.yaml`](open_world_coffers.yaml) owns open-world keyed
coffer posts, keys, rewards and refill timers. Map startup validates it with
the other static data. Coffers use PublicTreasureBox with the calibrated
1200161 numeric class and appearance. The talkDefault interaction refuses
without a prompt when the key is missing, then asks askUseKey(key_item, 1)
on the coffer. Only numeric Yes (1) attempts the native opening transaction.
Guildleve bonus chests use GuildleveBonusTreasureBox.

[`fishing.yaml`](fishing.yaml) owns the fishing catalog: pools, pool items,
bait rules and areas. Map startup loads and validates it. A map restart
reloads it. Item and quest ids carry a trailing comment naming the enum.

[`gathering.yaml`](gathering.yaml) owns the gathering catalog: node selection
policy, pools, pool items and points. Map startup loads and validates it. A map
restart reloads it. Item and quest ids carry a trailing comment naming the enum.

[`guildleves/`](guildleves/README.md) holds the per-region Guildleve placement
and objective definitions. Its README owns the format.

## Weather schedule

Central Shroud (150/162) and Gridania (155/206) use the region-103 group in
[`weather_rotation.yaml`](regions/black_shroud/weather_rotation.yaml).
The loader scans every `data/regions/*/weather_rotation.yaml` and takes the
region from the file's `region` field. Resource membership in
`region_weather_pool` validates the group. It does not supply probabilities. A
missing, empty, unsupported, or zero-total-weight group logs an error and
supplies clear weather 8001.

The schedule changes at ET 00/08/16. Its block is
`floor(unixMillis / 1400000)`, and its roll is
`splitmix64(block * 65536 + 103) % totalWeight`, walked through cumulative
weights in file order. Gridania shares the field roll and maps rain 8007 and
storms 8010 to cloudy 8003. The weights and hash are reconstruction choices.
The data file records roster and resource provenance. Repeated outcomes send
nothing, and a restart recomputes the current block without persisted state.

In these zones, explicit content weather takes precedence over a zone
override, All Saints' Wake, `map.ARRIVAL_WEATHER_DALAMUD` (8030), and scheduled
weather, in that order. Public zone-wide weather requests hold an override
until `MapRuntime::ClearZoneWeatherOverride(zoneId)` or restart. The schedule
continues underneath every layer. Public changes and arrivals, including
teleports and seamless crossings, use five-second transitions. Private areas
and content retain their explicit weather and transition requests.

The GM `weather` command remains a personal preview. A public effective change
or zone change replaces it. Ambient spawn conditions use the published broad
weather, so a personal preview does not change eligibility.

## Changes

Edit hand-authored Codegen inputs at their source, then regenerate every
committed output. Do not edit a generated section by hand.

Derived manifests change only when their cited evidence changes. Runtime
catalog changes require focused loader or behavior coverage.

Read the [Codegen policy](../docs/codegen-policy.md) for generator ownership
and [conventions](../docs/conventions.md) for data placement.
