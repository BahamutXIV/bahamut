# Achievements

The map service owns achievement progress. Each character's counts and
completion times persist in `chara_achievements`.

## Recent list

Login and zone-in send the newest completed achievements that award points in
`0x019B`, newest first. The packet holds eight ids and pads a shorter list with
zeros. The client replaces its eight-entry recent list with all eight values
(`xivl-decomp:docs/script/player-achievement-titles.md`, "The 0x019B vector").

## Progress reply

A `0x0135` request names one achievement. The `0x019F` reply carries its count
and a step mask. The detail window marks step `n` done from bit `n - 1`
(`xivl-client-structs:docs/achievement-rate-consumer.md`, "List-step consumer").

The server derives the mask from the character's saved achievements when it
answers, for the metas it awards:

| Meta | A step is done when |
|---|---|
| 226, 237, 238, 279, 295, 1073, 1081, 1089, 1090 | The step's achievement is complete |
| 1065 | The camp's Behest achievement is complete or counts at least one Behest |

Step order follows
`xivl-decomp:docs/script/achievement-reward-parents-and-list-steps.md`,
"Step lists". That a listed step names a requirement of its meta is INFERRED.
Other achievements send only the mask saved with their progress.
