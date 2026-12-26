# Event conditions

An actor's push conditions come from its actor class JSON, the quest ENpc
registry, or content spawn code. The packet sources are
[circle](../../src/common/protocol/game/s2c/0x016f_set_push_event_condition_with_circle.cpp),
[fan](../../src/common/protocol/game/s2c/0x0170_set_push_event_condition_with_fan.cpp),
and
[trigger box](../../src/common/protocol/game/s2c/0x0175_set_push_event_condition_with_trigger_box.cpp).

## Push trigger height

| Shape | Default height |
|---|---|
| Circle | The condition's radius |
| Fan | 2.0 |

Both defaults are CALIBRATION. A condition's `height` field overrides its
default.

## Block type

A circle condition with `silent` false sends block type `3` at payload offset
`0x11`. A circle condition with `silent` true sends `0`. Retail condition
samples in `xivl-opcodes:data/vendor/captures/payload_samples.json` pair these
values with `0` and `1` at offset `0x12`.

## Server orders

A client that stages a block event sends `0x012D` with a server-order type and
holds the event pending until the server answers. The answer is a `0x0131`
EndEvent that names the player and echoes the order's type and event name.
Selector `2` admits the pending event and selector `3` removes it. Other
selectors do nothing
(`xivl-decomp:docs/event/server-order-talk-admission.md`, "EndEvent selector").

| Order | Type | No event wait held | Event wait held |
|---|---|---|---|
| Talk | `51` | Admit | Remove |
| Emote | `53` | Admit | Remove |

An admitted or removed order runs no script hook. After admission the client
sends the ordinary talk type `1` or emote type `3`, which dispatches the hook
(`xivl-decomp:docs/event/server-order-talk-admission.md`, "EndEvent selector",
and `xivl-decomp:docs/event/npc-emote-condition-wire.md`, "Admission"). A
removed order leaves the held wait and its current event unchanged. An ordinary
start dropped during the wait gets no reply. Admission applies to zone NPC
owners. A craft command wait does not count as held, because the order releases
it and is admitted.

Which answer retail's server chose is INFERRED from the client's handling.
