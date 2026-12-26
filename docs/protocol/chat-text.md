# Chat text and Completion controls

Bahamut treats incoming chat messages as bounded bytes. Map `0x0003`, World
tell `0x00C8` and selected-group `0x00C9` read up to the first NUL or the end
of the 512-byte message field. Synthetic `0x00C9` bytes are in the
[party chat fixtures](../../src/test/tests/fixtures/world_party_chat_00c9/README.md).
A full field need not contain a NUL. Tell
targets have the same bounded rule over 32 bytes. An empty target is rejected,
but an empty message is accepted. Selected-group framing, entry-token authority
and recipient admission retain their existing owners.

The selected-group reply builder copies all admitted message bytes unchanged,
including a full 512-byte field. It rejects messages larger than that field or
containing an embedded NUL rather than splitting opaque controls. Sender names
retain the separate UTF-8 writer. Message bytes after the first incoming NUL
are outside the message and are not relayed. The transport does not validate
the whole message as UTF-8 because control payloads can contain other bytes.

## Relayed channels

Map `0x0003` lines are relayed to other players for say, shout and custom emote
(display types 1, 2 and 25). The sender is not echoed, since the client stores
its own line. Shout reaches the whole zone. Say and custom emote reach the area
of interest around the sender. The custom emote radius is a CALIBRATION value.

The display types come from `xivl-decomp:docs/resource/chat-display-types.md`.
The client's local line and send paths are in
`xivl-decomp:docs/net/chat-sent-line-local-log.md`, SL-03.

## Undelivered tells

World answers a tell to an offline or blocking target with an empty Chat
`0x00CA` to the sender. The client prints its own localized text and ignores the
packet string
(`xivl-decomp:docs/net/chat-clientbound-records.md`, 0x00CA: tell not
delivered). The line does not name the target. Using it for both cases is
INFERRED. A sender without a Chat connection receives nothing and World logs the
drop.

## Client evidence

The selected-record and chat contracts use `xivl-client-structs`:

- `xivl-client-structs:docs/autotranslate-selection-contract.md`, Recovered chat
  boundary and Selected candidate production.
- `xivl-client-structs:manifests/autotranslate_wire_format_study.json`,
  AT-COMP-007/010/011 and AT-CHAT-001/002/003.
- `xivl-client-structs:manifests/chat_wire_contract.json`, stringContract and
  validation.

AT-COMP-010 joins the selected Completion vector to its formatter. Normal
records pack a category byte in the low seven bits and a separate native key
in the upper bits. AT-COMP-011 recovers the Excel provider's index-to-key
mapping. The admitted row replaces the initial metadata byte with that mapped
key. External row identity depends on the selected family and backing source.
The category byte is separate from that row key.

AT-CHAT-001 joins extracted native chat arguments to the channel cleaner and
packet builders under their guards. AT-CHAT-002 establishes that an admitted
selector-0x2E control is copied byte for byte into the cleaner output. A complete
control included in the builder's copied prefix reaches the message field
unchanged. Plain segments have separate transformations. AT-CHAT-003's earlier
pronoun replacement depends on marker and needle positions, so it does not
guarantee preservation of every pre-conversion control.

The regression bytes `02 2E 04 02 F0 CF 03` and `02 2E 04 02 F1 01 03`
are AT-COMP-007's static literal examples, joined conditionally to native send
by AT-CHAT-002. They are not observed selections or verified table rows.
Tests cover bounded parsing and packet delivery, including a complete control
ending at byte 512. They do not establish phrase rendering or retail server
recipient policy.

## Conditional fixedPhrase keys

The conditional fixedPhrase row association is recorded in
`xivl-client-structs:manifests/autotranslate_wire_format_study.json`,
AT-COMP-016 and AT-ID-066, and
`xivl-client-structs:docs/autotranslate-selection-contract.md`, Native block
slots and conditional CSV keys. It uses the authenticated backing identities in
`xivl-client-data:manifests/fixed_phrase_backing_rows.json`, `locales` and
their source/anchor records.

For a successfully constructed row from those fixedPhrase locale payloads,
with one CacheAll child pair `(100,N)` and `blockSlot < N`, storage index
`blockSlot` maps to native key and CSV row key `100 + blockSlot`. The pair
comes from child begin/count values. Enable words occupy a separate vector.
Block slots, enabled ordinals and merged CSV iteration indices are distinct:
row 974 has block slot 874 and enabled ordinal 278 in ja/en/de/fr or 247 in
chs. Row 3025 has block slot 2925, enabled ordinal 755 and merged CSV
iteration index 757 in ja/en/de/fr.

This association requires the named source, cache state and admitted row.
It does not identify an arbitrary received control's family or prove a
historical selection. The fixedPhrase descriptor rows 2104 and 2106 name
placeName and itemName, respectively. The descriptor names alone do not
establish selected target keys. Bahamut relays controls as opaque bytes and
does not use a fixedPhrase key as a zone or item ID.

## Conditional place selection

The place path is recorded in
`xivl-client-structs:manifests/autotranslate_wire_format_study.json`,
AT-COMP-017 through AT-COMP-024, and
`xivl-client-structs:docs/autotranslate-selection-contract.md`, Place descriptor
and target-key production, Place field selection and mode-zero callbacks, and
Alternative noun backend. AT-COMP-018 joins the named backing identities in
`xivl-client-data:manifests/place_name_backing_rows.json` to conditional native
target-key/CSV-row equality. This is a recovered conditional producer, not a
family assignment for an arbitrary received control.

English fixedPhrase descriptor row 2104 selects mode zero. Under matching
successful constructor inputs and retained initial state, the named placeName
definition leaves first fields ja0, en1, de4, fr6 and chs8. Its English NOUN
parameter does not supply a SHEET override. Output and normal-record
admission retain their parser, category, capacity and state guards. The
alternative noun path has concrete provider/type/output methods. AT-COMP-023
authenticates the named attributive backing rows and conditional `[n]` needle
initialization. Selected configuration/row inputs, actual payload delivery and
retained state still qualify its complete localized output. The source identity
is recorded in `xivl-client-data:manifests/attributive_backing_rows.json`.
The source rows do not establish an admitted native lookup or selected control.

AT-COMP-024 joins the alternative branch to the same retained provider. On a
cache miss with type 2 retained between reads, it constructs NounDe. The pinned
German placeName definition has an empty parameter, so that constructor supplies
no populated noun configuration. Admitted row lookups alone do not establish
valid configuration or output, and this finding does not prove safe refusal.
Cached objects, actual state and later operation remain separate conditions.

These joins do not identify a selected or received Limsa Lominsa control, make
a place key a unique zone ID, or recover the matching receive/render lookup.

## GM place selections

`!zone` accepts one complete auto-translate place selection in place of a zone
ID or name. The control grammar is recorded in
`xivl-tools:docs/formats/fixed-control.md`, Authenticated format, from AT-COMP-007:

```text
02 2E E(payload length) E(category) E(key) 03
```

`E` writes a value below 0xCF as one byte, the value plus one. A larger value
uses lead `0xEF + mask`, where mask bit i marks a nonzero byte bi. The selected
bytes follow from b3 to b0. The GM parser accepts short leads 01..D7 and
extended leads F0..FE. Leads 00, D8..EF and FF, a selected zero byte, a missing
or wrong terminator and an unused payload byte make the control malformed.
These bounds follow the diagnostic decoder and make no claim about client
handling of malformed input. The parser consumes a control by its declared
length, so payload bytes equal to spaces or quotes do not split it. A complete
control must be followed by whitespace or the end of the arguments.

Category 20 selects `xtx/placeName` under the declared initial registry, and
the key is its row key. The selection is recorded in
`xivl-client-structs:docs/autotranslate-selection-contract.md`, Fixed-control
registry lookup and Conditional initial registry. Category 20 has object ordinal
20, descriptor 5 and metadata key 2104, whose mode-zero descriptor names
`xtx/placeName`. AT-COMP-018 supplies the key equality. The registry assumes
the authenticated executable, a fresh Completion module, ready backing
resources and an uninterrupted full load. Later dynamic additions, provider
changes and locale changes are outside it.

Place keys join zones through `_zoneParam` field 0, recorded in
`xivl-client-data:derived/autotranslate_name_crosswalk.json`, `zones`. Its zone IDs equal the
IDs in `sql/zones.sql`. `scripts/utils/autotranslate_places.lua` carries the
pairs for every zone except 0. A key shared by several zones is refused with
the candidate zone IDs. Place 1051, Limsa Lominsa, names zones 133 and 230.
Bahamut selects zone 133 for it as a calibration choice that matches the typed
Limsa Lominsa alias.

These constructed examples are regression inputs, not captured selections:

| Selection | Bytes | `!zone` result |
| --- | --- | --- |
| `[20,1051]` | `02 2E 05 15 F2 04 1B 03` | Zone 133 |
| `[20,1101]` | `02 2E 05 15 F2 04 4D 03` | Zone 131 |
| `[20,1001]` | `02 2E 05 15 F2 03 E9 03` | Refused, zones 128 and 141 |
| `[8,974]` | `02 2E 05 09 F2 03 CE 03` | Refused, not a place |

Dispatch refuses every other control in quoted-name GM arguments before Lua
runs. It also refuses a selection given to any argument other than the `!zone`
destination. Refusals use the `[command] ` sender, print decoded numbers where
they name a selection, and never echo control bytes.
Commands that do not use quoted-name parsing receive controls unchanged.

## World receive display boundary

The client's handling of a received World message is recorded in
`xivl-client-structs:docs/autotranslate-selection-contract.md`, Received World
chat handoff, and `xivl-client-structs:manifests/autotranslate_wire_format_study.json`,
AT-RECV-001 through AT-RECV-008. The static trace follows tell, selected-group
and CB messages into the client's history storage and Completion records. It does
not join a received control to an external family, table key or selected row. It
does not show whether the client renders or forwards one, and it does not
cover the Map receive lookup.

Bahamut's opaque transport therefore retains its existing contract. GM place
selections do not depend on this receive path.

## Remaining evidence

| Missing evidence | Behavior it prevents |
| --- | --- |
| Actual selected/received control family and locale joined to the named backing source, retained cache state, category and mapped key | Applying conditional fixedPhrase row-key equality to an arbitrary control or resolving its localized phrase. |
| Item selection producer joined to its exact key/serialization and to Bahamut catalog IDs | Accepting item selections in GM item commands, which refuse controls. |
| Client submission of a place selection in a GM command, with the live registry state when it is chosen | Treating GM place selections as verified client behavior beyond the declared initial registry. |
| A received place control joined to its locale, admitted output and matching receive/render lookup | Rendering a place control or relaying it as resolved text. |
| Valid selected noun configuration, retained cache/type state and admitted row data joined to remaining helper behavior | Reproducing complete localized noun output; the pinned German placeName parameter supplies no populated configuration on the fresh NounDe path. |
| Complete generic Lua argument packing and actual loaded UI/cache/source state and submitted bytes | Claiming an observed, unconditional UI-selection-to-wire result. |
| Pre-conversion control bytes and the actual pronoun needle, replacement and marker positions | Claiming universal preservation through earlier pronoun replacement. |
| Received controls joined to external rows, with the actual construction branch, retained history, callback and template state, and the separate Map lookup | Claiming client phrase rendering or implementing a semantic token decoder. History retrieval and local template preparation supply no external row identity. |
| Complete malformed, truncated and unknown-control grammar and fallback behavior | Validating or repairing every control, or safely truncating opaque messages as tokens. |

Transport preservation does not resolve these semantic and execution gaps.
