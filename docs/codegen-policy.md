# Codegen policy

Codegen removes drift when one named source owns values used by Lua, C++, or
both. Generators stay explicit and use few dependencies. They validate sources
before writing any output.

## Authored, pinned, and derived data

Sources written by maintainers and checked-in pin manifests are canonical. Pin
manifests live in `data/enums/*.yaml` and use a `values` mapping
with normal `NAME: id` entries and structured entries only when a pin must
bind an explicit source key, which defaults to the numeric id. Families whose
source key differs from both name and id keep a separate `source_ids` map.
Quest taxonomy paths use `categories`. A pin binds a stable source key to its
emitted name and numeric value. A family whose member names repeat across
groups pins the emitted path instead of a bare name, so the group segment is
part of the saved identity. Existing pins can only be appended. Removing a
source pin, changing its value, or reusing an emitted name is an error. A name
that differs from its derived candidate, including a candidate collision, is a
reviewed adjudication recorded by the pin itself. A citation worth keeping is a
manifest comment.

`battle_npc_spawn` pins use `ZONE.MOB_N` names,
where `ZONE` is the canonical zone enum name and `N` is the reviewed ordinal
for that mob within the zone. The registry owns symbolic scene and lookup
identities independently of world population. The generator validates unique
IDs and zone-qualified paths. Pins own the ordinals: additions receive an explicitly pinned
next suffix, and source row insertion, reordering, or deletion never renames
an existing path. Callers must use the nested Lua path and no flat aliases are
emitted.
For scripted or pre-observation placements, the stem is the actual actor-class
display identity after normal identifier normalization. Role labels such as
`ESCORT_` and reserve/fight suffixes are not part of the spawn identity. A
placement with no display name uses its actor-class identity instead.

Except for a documented subset of supported content, new source rows must receive
a reviewed pin before generation. Candidate name collisions are hard errors
and are never resolved by an automatic ordinal suffix.

`guildleve` is a subset of identities supported by evidence. SQL owns the complete
metadata catalog, while its pin manifest names only Guildleves whose identity
has been adopted. A pin does not claim a Director mapping or executable server
content. A new SQL row does not require a pin until its identity is adopted.

Generated Lua is committed and identifies its canonical source. C++ enum data
is generated only when C++ consumes that family. Those headers live under
`build/generated`, are created by CMake, and are never tracked.

## Enum authority registry

This table is the single authority registry for every `scripts/enum` module.
Every module is generated, which `Kind` records. A module that holds several
public tables has one row, and its `Authority verdict` names the tables and
gives the status of each. The verdict records the source or evidence status for
the family. `unknown` means no exact source was proven. Members whose wire
meaning is unknown are Lua-only and carry no C++ name.

Every enum file opens with a three-line title box with hyphen borders. The
box carries the exact `GENERATED` source-and-pins comment as its second comment
line, immediately after the title and before the closing border. Code follows
immediately after the closing border. A generator that needs extra explanatory
comments puts them inside the box too, after the `GENERATED` line and before
the closing border. Enum files do not carry `Authority:` comments in any Lua
comment form because this registry is the canonical authority record.

| Family | Kind | Authority verdict | Citation |
|---|---|---|---|
| `action` | generated | Tables `action` (typed action SQL definitions), `actionType` (server-internal), `actionProperty` (unknown), `commandType` (C++ `BattleCommandType`) | [action owners](../scripts/actions/README.md); `data/enums/action.yaml`; `src/map/battle/combat_status.h:DecoyForcedMissStatusId`; `src/map/battle/battle_command_request.h`; `scripts/enum/action.lua:1` |
| `actor_class_graphic` | generated | generated-from-sql/actor_class_graphic.sql | `sql/actor_class_graphic.sql`; `scripts/enum/actor_class_graphic.lua:1` |
| `actor_id` | generated | server-internal; names mirror the C++ constants | `src/map/actor/character_state.h` (`kCharacterScenarioQuest*`); `data/enums/actor_id.yaml` |
| `actor_state` | generated | client-evidenced; names mirror the C++ constants | `src/common/protocol/game/s2c/0x0134_set_actor_state.h:14-20`; `data/enums/actor_state.yaml` |
| `aetheryte` | generated | generated-from-data/enums/aetheryte.yaml | `data/enums/aetheryte.yaml`; `scripts/enum/aetheryte.lua:1` |
| `animation` | generated | generated-from-data/enums/animation.yaml | `data/enums/animation.yaml`; `scripts/enum/animation.lua:1` |
| `aoe` | generated | Tables `aoeType` and `aoeOrigin`; server-internal | `scripts/actions/abilities/rampart.lua:12-17`; `src/map/map_runtime_battle.cpp:collectAoeTargets`; `data/enums/aoe.yaml` |
| `battle_npc_spawn` | generated | pinned symbolic spawn identities | `data/enums/battle_npc_spawn.yaml`; `scripts/enum/battle_npc_spawn.lua:1` |
| `battle_param` | generated | unknown; every member is Lua-only | `data/enums/battle_param.yaml`. No reviewed evidence record. |
| `bnpc_class` | generated | YAML names and membership; SQL existence check | `data/enums/bnpc_class.yaml`; `sql/actor_class.sql`; `scripts/enum/bnpc_class.lua:1` |
| `chocobo` | generated | generated-from-data/enums/chocobo.yaml | `data/enums/chocobo.yaml`; `scripts/enum/chocobo.lua:1` |
| `class_name` | generated | generated-from-data/enums/class_name.yaml | `data/enums/class_name.yaml`; `scripts/enum/class_name.lua:1` |
| `command` | generated | generated-from-data/enums/command.yaml | client `command.csv` row ids; `data/enums/command.yaml`; `scripts/enum/command.lua:1` |
| `controller` | generated | unknown | `data/enums/controller.yaml`; `scripts/globals/widgets.lua` |
| `damage_taken_type` | generated | unknown | `data/enums/damage_taken_type.yaml`. No reviewed evidence record. |
| `default_actor` | generated | client-evidenced | `data/enums/default_actor.yaml`; `scripts/zones/Gridania/DefaultActions.lua:7` |
| `display_name` | generated | generated-from-data/display_names.yaml | `data/display_names.yaml`; `scripts/enum/display_name.lua:1` |
| `element` | generated | generated-from-data/enums/element.yaml | `data/enums/element.yaml`; `scripts/enum/element.lua:1` |
| `emote` | generated | Tables `emote` and `motion`; generated-from-data/emotes.yaml | `data/emotes.yaml`; `data/enums/emote.yaml`; `data/enums/motion.yaml`; `scripts/enum/emote.lua:1` |
| `enpc_class` | generated | supported event-NPC actor-class identities | `sql/actor_class.sql`; `data/display_names.yaml`; `src/map/actor/quest_enpc_registry.h`; `data/enums/enpc_class.yaml` |
| `equipment` | generated | Tables `equipmentSlot` (unknown), `equipmentParameter` (supported client equipment parameter IDs), `appearanceSlot` (C++ `CharacterAppearanceSlot`) | [equipment projection](gameplay/equipment-parameter-projection.md); `scripts/globals/equipment_parameters.lua`; `src/map/actor/character_state.h`; `data/enums/equipment.yaml` |
| `game_message` | generated | generated-from-data/game_messages.yaml | `data/game_messages.yaml`; `scripts/enum/game_message.lua:1` |
| `grand_company` | generated | client-evidenced | `sql/item.sql` (seal currency items); `data/enums/grand_company.yaml`; `scripts/globals/grand_company.lua:9-50` |
| `guildleve` | generated | evidence-supported identity subset from sql/guildleve.sql | `sql/guildleve.sql`; `data/enums/guildleve.yaml`; `scripts/enum/guildleve.lua:1` |
| `hit` | generated | Tables `hitEffect` (unknown; every member is Lua-only) and `hitDirection` (unknown; names bind `kHitDirection`, `NONE` is Lua-only) | `scripts/actions/weaponskills/sucker_punch.lua:21`; `src/map/map_runtime_internal.h`; `data/enums/hit.yaml` |
| `initial_town` | generated | generated-from-data/enums/initial_town.yaml | `data/enums/initial_town.yaml`; `scripts/enum/initial_town.lua:1` |
| `inv_error` | generated | unknown | `data/enums/inv_error.yaml`; `src/common/lua/lua_host.cpp`; `src/map/lua/lua_player_bindings.cpp` |
| `inventory_location` | generated | unknown; names mirror the C++ constants, `EQUIPMENT_OTHER_PLAYER` is Lua-only | `src/map/actor/character_state.h` (`kCharacterItemPackage*`); `data/enums/inventory_location.yaml` |
| `item` | generated | generated-from-sql/item.sql | `sql/item.sql`; `scripts/enum/item.lua:1` |
| `job_stone` | generated | generated-from-data/enums/job_stone.yaml | `data/enums/job_stone.yaml`; `scripts/enum/job_stone.lua:1` |
| `journal_marker` | generated | generated-from-data/journal_markers.yaml | `data/journal_markers.yaml`; `scripts/enum/journal_marker.lua:1` |
| `key_item` | generated | `Important/` view of sql/item.sql | `sql/item.sql`; `data/enums/item.yaml`; `scripts/enum/key_item.lua:1` |
| `message_type` | generated | client-evidenced for the C++-named members; the Lua-only members are unknown | `src/common/protocol/game/c2s/0x0003_chat.h:16-23`; `data/enums/message_type.yaml` |
| `mob_modifier` | generated | unknown | `data/enums/mob_modifier.yaml`. No reviewed evidence record. |
| `modifier` | generated | server-internal | `data/enums/modifier.yaml`; generated `k*ModifierId` constants used by `src/map/map_runtime_internal.h` and `src/map/map_runtime*.cpp` |
| `mount_state` | generated | generated-from-src/map/actor/character_state.h | `src/map/actor/character_state.h`; `data/enums/mount_state.yaml`; `scripts/enum/mount_state.lua:1` |
| `music` | generated | Tables `musicSong` (client-evidenced IDs, inferred names) and `musicMode` (client-evidenced; names bind `kSetMusicEffect`) | `xivl-decomp:docs/resource/music-song-names.md`; `src/common/protocol/game/s2c/0x000c_set_music.h`; `data/enums/music.yaml` |
| `npc_linkshell` | generated | Tables `npcLinkshell` (client `xtx_npclslist.csv` row numbering) and `npcLs` (names bind `kNpcLinkshell`) | `data/enums/npc_linkshell.yaml`; `src/map/actor/character_state.h`; `scripts/enum/npc_linkshell.lua:1` |
| `parley` | generated | pinned Parley protocol, topic, icon, and message IDs | `data/enums/parley.yaml`; `scripts/enum/parley.lua:1` |
| `quest` | generated | generated-from-data/quests.yaml | `data/quests.yaml`; `scripts/enum/quest.lua:1` |
| `quest_graphic` | generated | client-evidenced for the C++-named members; `MAP_ONLY` is Lua-only and unknown | `src/common/protocol/game/s2c/0x00e3_set_actor_quest_graphic.h:14-17`; `data/enums/quest_graphic.yaml` |
| `quest_icon` | generated | client-evidenced; names mirror the C++ enum | `src/map/actor/quest_state.h:15-23`; `src/map/actor/quest_broadcast.cpp:54-67`; `data/enums/quest_icon.yaml` |
| `quest_text` | generated | generated-from-data/quest_texts.yaml | `data/quest_texts.yaml`; `scripts/enum/quest_text.lua:1` |
| `spawn` | generated | unknown; some names mirror the C++ constants, the remaining members are Lua-only | `src/common/protocol/game/s2c/0x00ce_set_actor_position.h`; `data/enums/spawn.yaml` |
| `status_effect` | generated | Tables `statusEffect` (generated-from-data/status_effects.yaml) and `statusEffectFlags` (unknown) | `data/status_effects.yaml`; `data/enums/status_effect.yaml`; `scripts/enum/status_effect.lua:1` |
| `title` | generated | generated-from-data/enums/title.yaml | `data/enums/title.yaml`; `scripts/enum/title.lua:1` |
| `trait` | generated | generated-from-data/traits.yaml | `data/traits.yaml`; `scripts/enum/trait.lua:1` |
| `tribe` | generated | generated-from-data/enums/tribe.yaml | `data/enums/tribe.yaml`; `scripts/enum/tribe.lua:1` |
| `tutorial` | generated | unknown | `data/enums/tutorial.yaml`; `scripts/globals/widgets.lua` tutorial user-data operations |
| `ui_text` | generated | generated-from-data/ui_texts.yaml | `data/ui_texts.yaml`; `scripts/enum/ui_text.lua:1` |
| `weather` | generated | generated-from-data/weather.yaml | `data/weather.yaml`; `scripts/enum/weather.lua:1` |
| `zone` | generated | generated-from-data/zones/*/zone.yaml | `data/zones/*/zone.yaml`; `scripts/enum/zone.lua:1` |

## Enum manifest keys

An enum manifest in `data/enums/<family>.yaml` renders through the engine in
`tools/codegen/engine.py` when it declares `meta.targets`. Its schema,
`data/schemas/enums/_enum.schema.json`, is the key reference.

`meta.native` binds Lua keys to the names in a C++ header that owns the
numbers. Generation fails unless every C++ name under the bound prefix or enum
is bound or listed in `not_mirrored`, and every bound name exists. C++ native
tables hold names only. A number is never copied from a header into YAML. The
header stays the single owner of the value, and the Lua module is regenerated
from it.

`lua_only` holds members with no C++ name whose wire meaning is unknown. A
member without a C++ name never gains one without a research record.

## Zone seed descriptors

A descriptor in `data/codegen/<table>.yaml` renders one per-zone SQL seed
through the engine. `data/schemas/codegen/_seed.schema.json` is the key
reference. `--family <table>` selects one descriptor.

## Identifier rules

Keys follow `tools/codegen/enum_pins.py:spell_key`; text families record the
result as pins.

A family whose members carry metadata declares `meta.lua.records` and gives
each value a `record` mapping with the same integer or string fields. The Lua
output adds a `---@type table<integer, table>` table keyed by member value,
and a C++ target adds a record struct, a record array and a lookup by value.

## Naming for text-content families

`ui_text`, `game_message`, and `quest_text` promote thousands of rows of
client prose. Every row needs a pin in the family's `data/enums/*.yaml`
manifest, as in every other family: names are never derived from the text. An
id with no pin fails generation, naming the id, and a pin whose id is missing
from the YAML fails too (`meta.rows` with `match: id`). A pinned id keeps its
pinned name for as long as the pin exists.

- `quest_text` pins the emitted `<quest_seg>.NAME` path, because each sheet
  keeps its own id space and uniqueness is per quest segment.
- `ui_text` and `game_message` are flat namespaces, so a name is unique across
  the family.

The checked-in YAML is the canonical promoted source. Future additions arrive
through a bounded evidence lane and retain the same filtering contract. Rows
whose markup carries a dynamic substitution stay out because the client fills
those values at runtime. Each family uses its own conservative rule:

- `ui_text`: at least 3 words and ends in terminal punctuation (`.`, `!`,
  `?`). The sheet is mostly individual UI words such as button labels and stat
  abbreviations. This keeps promotion to plain sentences like the family's
  original seed rows.
- `game_message`: at least 2 words and ends in terminal punctuation. Keeps
  promotion to standalone system messages, not template fragments.
- `quest_text`: at least 2 letters of real English text. Rows made only of
  ellipses or markup are excluded. There is no minimum sentence length because
  dialogue legitimately includes short fragments and interjections.

The checked-in `level_req` and `eligibility` fields in `data/quests.yaml` are
canonical promoted data. Their evidence is the public
quest-gating record (xivl-client-data:docs/quest-gating-findings.md).
The structured eligibility record uses `all`, a discipline family, a named
class/job pair, or `unclassified` when the source label does not match a known
form. A `class` record may pair `secondary_class_id` with `secondary_level`, the
level that second class must also reach.

## Member comments

A generated enum member gets a trailing `-- "..."` comment in exactly two
cases:

- **Text content families** (`quest_text`, `ui_text`, `game_message`): every
  member always keeps a quoted preview of its client text. The preview
  identifies displayed text that the pinned name alone cannot convey.
- **Deviation pinned by hand**: a family that requires a reviewed pin for every
  row (`display_name`, `trait`, and similarly shaped families) gets a
  comment only when the pinned name is a real human choice that diverges
  from the client string, for example `TWO_X_TWO_EYES` pinned for the text
  `"2 x 2 Eyes"`. A pin that accepts the name `spell_key` derived from
  the client string gets no comment. A trailing `_<id>` appended only to resolve
  a collision between identical candidates (`PUK_3100103` for `"puk"`) is a
  mechanical disambiguation rather than a deviation. The canonical string's one
  home is the promoted `data/` YAML, so a member named automatically that echoes
  it back is noise.

`tools/codegen/enum_pins.py:pin_is_auto_named` is the shared check behind
the second case (`comment.form: preview_renamed`); the engine calls it.

## Generated surfaces

| Source | Pins | Output |
|---|---|---|
| `data/quests.yaml` | `data/enums/quest.yaml` | Nested `scripts/enum/quest.lua` catalog and its `_levelReqById` level-requirement table |
| `data/status_effects.yaml` | `data/enums/status_effect.yaml` | `scripts/enum/status_effect.lua` (status effects and the `statusEffectFlags` table), SQL seed, and build-only C++ identities plus the `PREVENT_*` control-status table and the effect-script table (`script:` rows) |
| `data/consumable_effects.yaml` | none | `scripts/data/consumables.lua` and build-only C++ attribute-medicine families, per-item medicine use rules, the Medicated marker duration, food percent and HQ multipliers |
| `data/enums/grand_company.yaml` | none (pin manifest is the source) | `scripts/enum/grand_company.lua` and build-only C++ promotion and seal-cap tables |
| `data/materia_conversion.yaml` | none | Build-only C++ materia conversion catalog |
| `data/crafting_facility.yaml` | `data/enums/class_name.yaml` | Build-only C++ crafting facility providers and prices |
| `data/zones/*/zone.yaml` | `data/enums/zone.yaml` | `scripts/enum/zone.lua` and `sql/zones.sql` |
| `data/zones/*/entrances.yaml`, `private_areas.yaml` | `data/enums/zone.yaml` | `sql/zone_entrances.sql`, `sql/zone_private_areas.sql` |
| `data/zones/*/spawns.yaml`, `data/zones/unregistered_spawns.yaml` | none | `sql/actor_spawn_locations.sql`, `sql/spawn_actor_replays.sql`, `sql/actor_spawn_quest_gates.sql` |
| `data/zones/*/aetheryte_landings.yaml` | `data/enums/zone.yaml` | `sql/aetheryte_spawns.sql`, `scripts/data/aetheryte_landings.lua` |
| `data/zones/*/zone_lines.yaml`, `seamless_bounds.yaml` | none | `sql/zone_lines.sql`, `sql/seamless_zone_change_bounds.sql` |
| `data/regions/*/region.yaml` fallback pools | none; names from `data/weather.yaml` | `sql/region_weather_pool.sql` |
| `sql/item.sql` | `data/enums/item.yaml` | `scripts/enum/item.lua`, its `key_item.lua` category view, and build-only C++ identities |
| `modules/<name>/module.yaml` of each listed module | none | Build-only C++ content module tables |
| `data/combat_parameters.yaml` | none | Build-only typed C++ auto-attack geometry, weapon reach, and normal-spell MP bands |
| `sql/actor_class_graphic.sql` | `data/enums/actor_class_graphic.yaml` | Lua actor-class graphic catalog |
| `data/enums/aetheryte.yaml` | none (pin manifest is the source) | `scripts/enum/aetheryte.lua` |
| `data/enums/animation.yaml` | none (pin manifest is the source) | `scripts/enum/animation.lua` |
| `data/enums/chocobo.yaml` | none (pin manifest is the source) | `scripts/enum/chocobo.lua` |
| `data/enums/class_name.yaml` | none (pin manifest is the source) | `scripts/enum/class_name.lua` and build-only C++ identities |
| `data/enums/command.yaml` | none (pin manifest is the source) | `scripts/enum/command.lua` and build-only C++ identities |
| `data/enums/initial_town.yaml` | none (pin manifest is the source) | `scripts/enum/initial_town.lua` and build-only C++ identities |
| `data/enums/job_stone.yaml` | none (pin manifest is the source) | `scripts/enum/job_stone.lua` with stone records and build-only C++ identities |
| `data/enums/npc_linkshell.yaml`; C++ `kNpcLinkshell*` constants name the `npcLs` numbers | none (pin manifest is the source) | `scripts/enum/npc_linkshell.lua` with the `npcLinkshell` and `npcLs` tables |
| `data/enums/parley.yaml` | none (pin manifest is the source) | `scripts/enum/parley.lua` |
| `data/enums/title.yaml` | none (pin manifest is the source) | `scripts/enum/title.lua` and build-only C++ identities |
| `data/enums/tribe.yaml` | none (pin manifest is the source) | `scripts/enum/tribe.lua` with sex and family records and build-only C++ identities |
| `data/starter_profiles.yaml` | identity manifests above | `scripts/data/starter_profiles.lua` and build-only C++ class loadouts |
| `data/display_names.yaml` | `data/enums/display_name.yaml` | `scripts/enum/display_name.lua` |
| `data/game_messages.yaml` | `data/enums/game_message.yaml` | `scripts/enum/game_message.lua` |
| `sql/guildleve.sql` | `data/enums/guildleve.yaml` | Evidence-supported IDs in `scripts/enum/guildleve.lua` |
| [Typed action SQL definitions](../scripts/actions/README.md); C++ `BattleCommandType` names the `commandType` numbers | `data/enums/action.yaml` | `scripts/enum/action.lua` with the `action`, `actionType`, `actionProperty` and `commandType` tables, and build-only C++ identities |
| `data/enums/battle_npc_spawn.yaml` | `data/enums/battle_npc_spawn.yaml` | `scripts/enum/battle_npc_spawn.lua` |
| `data/enums/bnpc_class.yaml`; `sql/actor_class.sql` validates IDs | `data/enums/bnpc_class.yaml` | `scripts/enum/bnpc_class.lua`; build-only `data/enums/bnpc_class.h` |
| `data/quest_enpc_conditions.yaml` | none | `src/map/actor/quest_enpc_registry_data.inc` |
| `data/quest_texts.yaml` | `data/enums/quest_text.yaml` | Nested `scripts/enum/quest_text.lua` catalog |
| `data/traits.yaml` | `data/enums/trait.yaml` | `scripts/enum/trait.lua` |
| `data/ui_texts.yaml` | `data/enums/ui_text.yaml` | `scripts/enum/ui_text.lua` |
| `data/enums/equipment.yaml`; C++ `CharacterAppearanceSlot` names the `appearanceSlot` numbers | none (pin manifest is the source) | `scripts/enum/equipment.lua` with the `equipmentSlot`, `equipmentParameter` and `appearanceSlot` tables; `scripts/data/starter_profiles.lua` reads the same manifest |
| C++ `kCharacterMountState*` constants | `data/enums/mount_state.yaml` | `scripts/enum/mount_state.lua` |
| `data/enums/music.yaml`; C++ `kSetMusicEffect*` constants name the `musicMode` numbers | none (pin manifest is the source) | `scripts/enum/music.lua` with the `musicSong` and `musicMode` tables, and the build-only `data/enums/music.h` song catalog |
| `data/enums/aoe.yaml` | none (pin manifest is the source) | `scripts/enum/aoe.lua` with the `aoeType` and `aoeOrigin` tables |
| `data/enums/hit.yaml`; C++ `kHitDirection*` constants name the `hitDirection` numbers | none (pin manifest is the source) | `scripts/enum/hit.lua` with the `hitEffect` and `hitDirection` tables |
| `data/enums/controller.yaml`, `tutorial.yaml`, `damage_taken_type.yaml`, `default_actor.yaml`, `enpc_class.yaml`, `battle_param.yaml` | none (pin manifest is the source) | The same-named `scripts/enum/*.lua` module |
| `data/enums/grand_company.yaml` | none (pin manifest is the source) | `scripts/enum/grand_company.lua` with the seal item, promotion, and rank seal cap fields |
| `data/enums/modifier.yaml`, `data/enums/mob_modifier.yaml` | none (pin manifest is the source) | `scripts/enum/modifier.lua`, `scripts/enum/mob_modifier.lua`, and build-only C++ `data/enums/modifier.h` and `data/enums/mob_modifier.h` constants |
| `data/enums/inv_error.yaml` | none (pin manifest is the source) | `scripts/enum/inv_error.lua` and build-only C++ `data/enums/inv_error.h` |
| C++ headers named by `meta.native` in `data/enums/actor_id.yaml`, `actor_state.yaml`, `inventory_location.yaml`, `message_type.yaml`, `quest_graphic.yaml`, `quest_icon.yaml`, `spawn.yaml` | the same manifests bind names | The same-named `scripts/enum/*.lua` module |
| Emote source manifest | `data/enums/emote.yaml`, `data/enums/motion.yaml` | `scripts/enum/emote.lua` with the emote and motion catalogs |
| Weather source manifest | `data/enums/weather.yaml` | Lua weather catalog and build-only C++ header |
| Opcode manifest and packet tree | none | `docs/protocol/opcodes.md` |

[data/README.md](../data/README.md#evidence) lists the outputs of
`aetheryte_topology.yaml` and `item_compatibility.yaml`.

Run the generators registered in `tools/codegen/cli.py` through:

```powershell
python -m tools.codegen
```

Check committed outputs without rewriting them:

```powershell
python -m tools.codegen --check
```

Sanity Checks runs the same aggregate check in CI. Generated Lua drift fails
the workflow.
The aggregate check also renders the status-effect and consumable-rule C++
headers into a scratch directory, so their validation errors fail it. Build-only
headers are untracked and are not compared.

## CMake C++ products

CMake invokes the enum build generator with the binary directory. It compares
all generator, source, and pin inputs against a stamp under
`build/generated`. Fresh inputs leave the generated header untouched. Stale
inputs regenerate the header and refresh the stamp. Missing outputs always
force regeneration.

The status-effect, action, command, and item families generate scoped C++ enums
from the same resolved members as their Lua tables. The inventory error and
music song families do the same through the engine, the music header adding a
record per song. The modifier and mob modifier families generate inline
`constexpr` constants through `constants.h.j2`. Consumers use the enum
members directly and convert explicitly at raw numeric ID boundaries. Their
build-only headers contain no second set of integer aliases.

Other families with C++ consumers have build-only headers. Other IDs driven by data
remain runtime values instead of growing unused C++ catalogs. Authored combat
parameters use the same build boundary for typed geometry, reach, and MP bands.

## Family boundaries

Quest constants are nested by root taxonomy (`mainScenario`, `class`, `job`,
`grandCompany`, `seasonal`, `side`, `trial`, `devDebris`, and `unknown`). Flat
compatibility aliases are not emitted.

Items use the full `sql/item.sql` catalog. Numeric catalog IDs are
authoritative. Display text supplies only the pinned identifier candidate.

Actor class graphic IDs use the full `sql/actor_class_graphic.sql` catalog. The
file header names the client table and the two rows that are not client rows.
The packed columns have no established semantic labels beyond the SQL schema,
so stable enum names remain numeric `ID_<id>` identifiers rather than guessed
actor vocabulary.

Status effects retain `data/status_effects.yaml` as authority. Command types
retain the C++ runtime enum as authority. Families that bind a C++ header keep
that header as the owner of every number they name. The registry above is the
authority record for every generated module. An `unknown` verdict means no
exact source was proven. The unknown members stay Lua-only and the family
makes no wire claim for them.

## Validation and CI integration

Validation rejects malformed rows, duplicate values where a family requires
uniqueness, duplicate emitted names, changed pins, and unpinned source rows.
Focused tests plant both passing and failing fixtures, including a new row
collision that must fail without renaming an existing constant.

The testing guide owns the complete suite commands. Generators live under
`tools/codegen/`. Retained parity checks live under `tools/ci/`.
