# Character information

Character creation and the character list use separate binary layouts.
[`chara_info.cpp`](../../src/lobby/packets/support/chara_info.cpp) owns the
implementation.

## New character request

`ParseCharaInfoFromNewCharRequest` decodes the fixed `CharacterModifyPacket.characterInfoEncoded` string as URL-safe base64 by replacing `-` with `+` and `_` with `/`, then reads little-endian fields from the decoded bytes.

| Offset | Type | Field |
|---:|---|---|
| `0x00` | `uint32` | version, read but not stored |
| `0x04` | `uint32` | unknown, read but not stored |
| `0x08` | `uint8` | `tribe` |
| `0x09` | `uint8` | `appearance.size` |
| `0x0A` | `uint16` | `appearance.hairStyle` |
| `0x0C` | `uint8` | `appearance.hairHighlightColor` |
| `0x0D` | `uint8` | `appearance.hairVariation` |
| `0x0E` | `uint8` | `appearance.faceType` |
| `0x0F` | `uint8` | `appearance.characteristics` |
| `0x10` | `uint8` | `appearance.characteristicsColor` |
| `0x11` | `uint32` | unknown, skipped |
| `0x15` | `uint8` | `appearance.faceEyebrows` |
| `0x16` | `uint8` | `appearance.faceIrisSize` |
| `0x17` | `uint8` | `appearance.faceEyeShape` |
| `0x18` | `uint8` | `appearance.faceNose` |
| `0x19` | `uint8` | `appearance.faceFeatures` |
| `0x1A` | `uint8` | `appearance.faceMouth` |
| `0x1B` | `uint8` | `appearance.ears` |
| `0x1C` | `uint16` | `appearance.hairColor` |
| `0x1E` | `uint32` | unknown, skipped |
| `0x22` | `uint16` | `appearance.skinColor` |
| `0x24` | `uint16` | `appearance.eyeColor` |
| `0x26` | `uint8` | `appearance.voice` |
| `0x27` | `uint8` | `guardian` |
| `0x28` | `uint8` | `birthMonth` |
| `0x29` | `uint8` | `birthDay` |
| `0x2A` | `uint8` | `currentClass` |
| `0x2B` | `uint8` | initial equip set, read but not stored |
| `0x2C` | `uint32` | unknown, skipped |
| `0x30` | `uint32` | unknown, skipped |
| `0x34` | `uint32` | unknown, skipped |
| `0x38` | `0x10` bytes | unknown, skipped |
| `0x48` | `uint8` | `initialTown` |

### Validation

Bahamut's parser defaults `currentJob` to `0` and `currentLevel` to `1`. It rejects:

- short decoded payloads
- malformed base64
- non-ASCII `CharacterModifyPacket` name/info bytes
- unknown starter class ids
- tribe values outside `1..15`
- initial towns outside `1..3`
- guardians outside `1..12`
- birth months outside `1..12`
- birth days outside `1..32`

The character select screen raises client error `15000` on a guardian of `0`, a
birth month outside `1..12` or a birth day outside `1..32`. Its guardian table
holds twelve rows
(`xivl-decomp:docs/resource/character-select-status-block.md`, Status writer
and Static tables). The character list sends `1` for a stored guardian, month or
day outside the ranges listed above.

### Client behavior

The client builds this blob from individual appearance fields and sends them
unpacked in `CharacterModify`. The client sends `tribe`, and the server derives
the model.

The `GetTribeModel` map is authoritative:

| Tribe | Model |
|---:|---:|
| 1 (and default) | 1 |
| 2 | 2 |
| 3 | 9 |
| 4, 6 | 3 |
| 5, 7 | 4 |
| 8, 10 | 5 |
| 9, 11 | 6 |
| 12, 13 | 8 |
| 14, 15 | 7 |

## Character list response

`BuildCharaInfoForCharaList` writes a separate base64 blob for character-list entries.

### Round-tripped fields

The fields that round-trip from the make-character decode are:

- `tribe`, through `GetTribeModel`
- `appearance.size`
- packed COLOR word: `skinColor` bits [0,10), `hairColor` [10,20), `eyeColor` [20,30)
- packed FACE word: `characteristics` (5 bits), `characteristicsColor` (3), `faceType` (6), `ears` (2), `faceMouth` (2), `faceFeatures` (2), `faceNose` (3), `faceEyeShape` (3), `faceIrisSize` (1), `faceEyebrows` (3), 2 unused
- packed HAIR word: `hairHighlightColor` (5 bits), `hairVariation` (5), `hairStyle` (22)
- `appearance.voice`
- `currentClass`, `currentLevel`, `currentJob`, `guardian`, `birthMonth`, `birthDay`, `initialTown`, and `tribe`

### Packed-word widths

The client stores each appearance word without applying a mask on receipt. A
component outside its range can overwrite a neighboring field during packing.

Every packer masks each component before shifting. `PackColorInfo`,
`PackFaceInfo`, and `PackHairInfo` own this behavior.

### Equipment order

Equipment presentation is written from the `Appearance` row in character-list responses, in this order:

```text
mainHand, offHand, five reserved uint32 values,
head, body, legs, hands, feet, waist, neck,
rightEar, leftEar, rightIndex, leftIndex, rightFinger, leftFinger
```

## Persistence

`bahamut::lobby::MakeCharacter` in
[`chara_make_handler.h`](../../src/lobby/character/chara_make_handler.h)
writes all character row groups in one transaction. Any failed group rolls
back the transaction.

- the core `chara` row
- `chara_appearance`
- `chara_class_levels`, using the starter class column from `GetClassNameForId`
- `chara_class_exp`
- `chara_parametersave`
- `chara_hotbar` defaults from the database or the level one fallback for each class

`ReserveCharacter` holds one connection across the conflict check and insert.
The `(server_id, name)` unique index is the race backstop. A duplicate maps to
`NameTaken`.

## Rejected create and rename replies

A character name is a forename and a surname separated by one space. Each part
is 3 to 15 English letters and there is no combined limit
(`xivl-decomp:docs/input/character-name-entry.md`).

A rejected reserve or rename that has a known text row answers with lobby
`0x0002`, carrying the request sequence, an error code, status `0` and the text
row.

| Rejection | Text row | Error code |
|---|---:|---:|
| name fails the forename and surname rules | `13004` | `1003` |
| name is already used on the world | `13005` | `1003` |

The text rows are recorded in `xivl-client-data:docs/boot-select-and-error-rows.md`,
Selected English error text. Both rows carry `Error Code:` and `Status:` labels.
The client passes the error code and then the status to the row.

The client requests the text row only for an error code outside `1002` to `1006`
and `3035`. For a code inside that set it shows a generic name refusal with the
code instead, which is what both rejections get. The routing is recorded in
`xivl-decomp:docs/net/lobby-reply-error-classification.md`.

The error code for an invalid name is CALIBRATION. It stays inside the set
because on a recompiled build of the client, accepting the row `13004` dialog
leaves the name screen background black.

A missing reservation, invalid character information, the character limit and
an unsupported command send no reply.

The client replaces a lobby connection older than 900 seconds before it sends a
request (`xivl-decomp:docs/net/lobby-client-timing.md`), so a make can arrive on
a connection that saw no reserve. It resumes the reserved row of the
authenticated account by character id. Only a make with no such row is a missing
reservation. INFERRED: the new connection logs in again before the make
(`xivl-client-structs:docs/login-state-boundaries.md`) and the make carries the
reserved id (`xivl-decomp:docs/net/lobby-character-operation.md`).

## Retainer list records

[`0x0017_retainer_list.cpp`](../../src/lobby/packets/s2c/0x0017_retainer_list.cpp)
writes one `0x30`-byte record for each retainer. The `uint32` at `+0x04` is the
owning character id. The `uint16` at `+0x08` is the retainer's number within that
owner, starting at `1`. The client keys a record on the owner id and the byte at
`+0x08`, rejects `0` and accepts `1` through `9` in its grouped result
(`xivl-decomp:docs/net/retainer-lobby-record-consumers.md`, Parser and
distribution).
