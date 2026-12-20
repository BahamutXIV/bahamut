# Evidence

Bahamut targets retail Final Fantasy XIV 1.23b behavior. Evidence is evaluated
in this order:

1. Retail captures
2. Decoded client data
3. Era videos
4. Era wikis, including Elemen

## Evidence tiers

### Retail captures

Packet captures and direct observations show what the retail client and servers
did in a specific situation. Use them for wire order, timing, and concrete
state transitions.

### Decoded client data

Decoded tables and structures describe facts shipped with the client, such as
identifiers, class paths, names, and static relationships. Use them for data the
client owns, while keeping server behavior claims separate.

### Era videos

Videos recorded during the 1.x era show sequences, timing, UI, and text visible to players,
and world behavior. Use them when the behavior is visible but no packet capture
or decoded client table answers the question.

### Era wikis

Contemporary public references such as Elemen are useful for names, progression,
requirements, and behavior visible to players that may not appear in a capture or
client table. Treat their summaries as lower priority than direct retail or
client evidence.

## Resolving conflicts

Prefer the highest available tier that directly addresses the claim. More
specific evidence beats a broad summary within the same tier, and evidence for
the target client version beats material from another patch or region. Record
remaining uncertainty instead of combining incompatible claims.

## Where research lives

The research behind the data is kept in the XIVLegacy repositories. A locator
in this repository, such as `xivl-client-data:manifests/tables.json`, names the
repository before the colon and a path inside it.

| Repository | Holds |
|---|---|
| `xivl-client-data` | Decoded client tables, manifests and derived data |
| `xivl-client-scripts` | Client Lua scripts and their call records |
| `xivl-client-structs` | Client structure and contract documents |
| `xivl-captures` | Retail captures, their catalog and derived studies |
| `xivl-decomp` | Client decompilation documents |
| `xivl-opcodes` | The packet opcode catalog |

The server cites only part of each repository. A document with no citation
here usually has no server consumer, as with widget and native contracts.

## Repository data index

The files under [`data/`](../data/README.md) are inputs owned by the repository and
derived tables. Tables that define repository behavior rather than retail facts
are marked as such.

Retail facts derived outside this repository cite their source in one stable
line: a `repository:path` locator for a public XIVLegacy evidence record or a
launcher document (`bahamut-launcher:path`), a Bahamut wiki page, or a video. Add a record ID, row, section, or timestamp when
the source holds more than one claim. The citation goes in the file's opening
header or at the use site. For example:

```text
xivl-opcodes:opcodes.json
```

Citations carry no commit hashes or byte digests. Byte identity stays in the
evidence repository's own records. The owner or reviewer who merges a change
vouches for its sources. Local absolute paths and sibling-checkout paths are not
citations. If the source corpus is not public, publish a durable derivation
record in the appropriate public evidence repository and cite that record. Bahamut's
checked-in data and code must remain sufficient to build and understand the
consumer without the source corpus. Legal attribution, dependency
documentation, project links, and other non-evidence references are reviewed
separately by their path and purpose.

| File | Evidence tier | Purpose | Provenance class |
|---|---|---|---|
| [`lua_bindings.json`](../data/lua_bindings.json) | Not retail evidence | Lua binding descriptors for generated LuaLS specifications. | bahamut-authored content |
| [`emotes.yaml`](../data/emotes.yaml) | Decoded client data | Emote command ids, animation ids, and description text ids. | XIVLegacy-owned evidence + bahamut-authored content |
| [`enums/*.yaml`](../data/enums) | Not retail evidence | Append-only emitted-name pins for generated enum tables. | bahamut-authored content |
| [`opcodes.json`](../data/opcodes.json) | Retail captures | Packet identifiers grouped by connection and direction. | XIVLegacy-owned evidence |
| [`quests.yaml`](../data/quests.yaml) | Era wiki | Quest identifiers, actor names, display names, levels, and groupings. | allowed contemporary community references |
| [`staticactor_class_paths.json`](../data/staticactor_class_paths.json) | Decoded client data | Static script-actor identifiers and class paths. | XIVLegacy-owned evidence |
| [`zones/*/zone.yaml`](../data/zones/README.md) | Decoded client data and repository configuration | Per-zone server fields behind the generated SQL seed. | XIVLegacy-owned evidence + bahamut-authored content |
| [`regions/*/region.yaml`](../data/regions) | Not retail evidence | Repository region names, reference place groupings, and zone-master patterns. | bahamut-authored content |
| [`status_effects.yaml`](../data/status_effects.yaml) | Not retail evidence | Repository definition for the Lua status-effect table and SQL seed. | XIVLegacy-owned evidence |
| [`weather.yaml`](../data/weather.yaml) | Era wikis | Weather ids and names behind the packet constants and region pools. | XIVLegacy-owned evidence + bahamut-authored content |

Rows marked XIVLegacy-owned evidence are adapted from the XIVLegacy research
repositories, Copyright (c) 2026 XIVLegacy Dev Team, whose evidence data is
licensed under
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).

The status effect identifiers target XIVLegacy-owned evidence. Seeded gameplay
parameters are server calibration, not established retail values.
