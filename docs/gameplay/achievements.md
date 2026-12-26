# Achievements

The map service owns achievement progress. Each character's counts and
completion times persist in `chara_achievements`.

## Category unlocks

Every category starts locked. Talking to a category's NPC unlocks it, stores
the category's own achievement row as completed and shows the unlock notice. The
Grand Company category needs enlistment and the NPC of the player's company.
Progress is counted and completions are recorded while a category is locked. A
locked completion pays no points, sends no `0x019E` and stays off the recent
list until the unlock pays it. The completed list in `0x019A` always holds every
recorded completion, and the client shows an entry as complete only when its
category bit is also set
(`xivl-decomp:docs/script/player-achievement-titles.md`, "Initializer category
and master rule"). That a
locked completion is recorded and paid later is INFERRED from the official 1.x
manual, which says locked achievements cannot be achieved and their progress is
still recorded. NPC assignments follow
`xivl-captures:studies/lodestone-manual/derived/tables/achievement-npcs.csv`.

## Rewards

A later talk grants one unclaimed reward of the category's completed
achievements, an item or a [title](player-titles.md), lowest achievement id
first, and records the claim. A bag that cannot take an item leaves it claimable
and does not block a pending title, which is a server choice. Collecting items
and titles from the NPC follows the official 1.x manual. A title claim adds no
points and does not select the title. An upgraded database counts the title of
every achievement it already records as completed as collected.

Talking to Terremiaux while wearing all of
the Templar, Buccaneer or Harlequin set completes its achievement.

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
