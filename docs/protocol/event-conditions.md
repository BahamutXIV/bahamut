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
