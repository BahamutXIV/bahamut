# World party chat 0x00C9 synthetic fixtures

`c2s.bin` and `s2c.bin` are one client-to-server and one server-to-client
World chat-lane 0x00C9 subevent. Both are generated synthetic bytes. No retail
actor, name, message, endpoint, clock or raw payload value is present. Their
source, destination, token and counter values are arbitrary and establish no
actor, sender or Group allocation rule.

[`world_response_tests.cpp`](../../world/world_response_tests.cpp) reads them
directly from the project root. Test selection rules are in
[testing](../../../../../docs/testing.md).

## Source

- Study: `xivl-captures:studies/world-party-chat-00c9-contract/README.md`.
- Original file: `xivl-captures:studies/world-party-chat-00c9-contract/derived/normalized-fixtures.json`,
  format `xivl-world-party-chat-00c9-synthetic-v1`.
- Generator: `xivl-captures:tools/extractors/extract_world_party_chat_00c9.py`.
  It is provenance only. Nothing here runs it.
- Transformation: base64-decode the `subevent` of each fixture entry. The bytes
  are otherwise unchanged.

| File | Direction | Bytes |
|---|---|---:|
| `c2s.bin` | client to server | 552 |
| `s2c.bin` | server to client | 584 |

## Layout

Each file is a complete subpacket (subevent) and excludes the 16-byte outer
BasePacket header. Offsets are from the start of the file.

| Field | Offset | c2s | s2c |
|---|---:|---|---|
| Subpacket size, type | 0x00 | 0x0228, 3 | 0x0248, 3 |
| Source | 0x04 | 0x01020304 | 0x01020304 |
| Destination | 0x08 | 0x01020304 | 0x05060708 |
| Counter | 0x0C | 0x21222324 | 0 |
| Game header magic, opcode | 0x10 | 0x14, 0x00C9 | 0x14, 0x00C9 |
| Game header selector, reserved | 0x18, 0x1C | 10, 0 | 10, 0 |
| Token | 0x20 | 0x11121314 | 0x11121314 |
| Sender name (0x20 bytes) | 0x24 | none | `Synthetic Sender` |
| Message (0x200 bytes) | c2s 0x24, s2c 0x44 | `synthetic party message` | `synthetic party message` |
| Tail (4 bytes) | c2s 0x224, s2c 0x244 | A1 B2 C3 D4 | 00 00 00 00 |

The native application payload starts at 0x20. Name and message fields are
NUL padded to their full width.

## License

Data from `XIVLegacy/xivl-captures` is licensed under
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) per its
`LICENSE-DATA` in that repository. Copyright (c) 2026
XIVLegacy Dev Team. These two files are adapted from that data by base64
decoding only, with this attribution and the source links above.
