# Skirmish scripting

Skirmishes are party runs on two isles off Limsa Lominsa: Locke's Lie (zone
236) and Turtleback Island (zone 237). Each run is a private copy of the isle
built on the same party content area as an [instance raid](instances.md).

## Where Skirmish content lives

- `scripts/data/skirmishes.lua` holds the rules, the reward weapons, the exit
  landing and one row per isle: its `processWarpAsk` answer, zone, area name,
  content script, director, entry point, enemy groups and exit guide.
- `scripts/globals/skirmish.lua` owns the gate, the entry, the encounter, the
  outcome and both talks, exposed as `bahamut.skirmish`. It declares each
  isle's area name with `Content.declare`, so the area runs the script the
  row names.
- `scripts/skirmishes/Lockes_Lie.lua` and `scripts/skirmishes/Turtleback_Island.lua`
  return `bahamut.skirmish.newContent` for their isle.
- `data/zones/lockes_lie_236/mobs.yaml` and `data/zones/turtleback_island_237/mobs.yaml`
  hold the enemy rows, and `data/mob_pools.yaml` the `skirmish_<class>` pools.
- `scripts/actor_templates/populace/PopulaceNMRushGuide.lua` hands every talk
  with Storm Captain Loetahlsyn and with an isle's exit guide to
  `bahamut.skirmish.talk`.

The isles use the client's region 108 terrain, `sea_s1`. The zone rows name
the isle layouts `sea1Field04` and `sea1Field05`. No navigation mesh covers
them, so both zones load without one.

## Entry

The captain asks `processWarpAsk`: 1 declines, 2 picks Locke's Lie and 3
Turtleback Island. The gate then requires:

- the speaker leads the party
- four to eight members, counting the speaker, all ready for content entry
- every member at level 45 or above as a Disciple of War or Magic
- every member enlisted in a Grand Company, `gcCurrent`
- no member under the Skirmish lockout, `skirmishTimer`, a Unix second

A refusal plays the client's `processNotWarp` lines, which state the level,
Grand Company and party terms. A lockout names the member in a system line
instead, since the client has no text for it. An admitted party enters a
`RaidDungeonSimple` area with the isle's `QuestDirectorNMRush` director. The
members follow the leader natively.

## The run

CALIBRATION: the composition, HP, positions, timings and lockouts are
calibrated, not retail-sourced.

- Locke's Lie spawns its four fronts at once. The Great Elm appears when all
  have fallen.
- Turtleback Island deals its five landing points without repeats. One
  attacker lands at a time. The next comes when it falls or after 360
  seconds. The stone golem follows the fourth attacker.
- Every enemy is level 55. Unlike other content enemies, an isle's enemies
  detect entrants by sight within 30 yalms, and one pulled more than 50 yalms
  from its post gives up and walks back, as a field mob does.
- The limit is 30 minutes, with the shared reminders at 20, 10 and 5 minutes
  left.
- The director's `work.limitTime` and `work.directNumber` drive the client's
  duty timer: 1 starts it for each arrival and 3 ends it. The content sends
  them through `player:syncSkirmishDirector`, which answers false while an
  entrant is still loading. Those resends do not count.

## Outcome

`player:settleSkirmish` saves the lockout in `chara_timers.skirmish` for the
leader and every member ever admitted to the run, including one who has left
or logged out. A longer lockout already held is kept. A member online on
this server also gets the session copy and the client's retry timer, 0x0193
subop 0x16. Every completed zone-in sends that timer again while a lockout
runs, so a relog shows it.

- A win sets a 15-minute lockout and grants one Giantsgall weapon, chosen at
  random, to one living entrant chosen at random. When that entrant's bag is
  full, another standing entrant with room gets it. When nobody has room,
  the weapon is lost and each entrant sees "Your inventory is full." The
  isle's exit guide then appears. Its Yes, `processReturnAsk` answer 1,
  returns that player to the captain. The leader's exit closes the isle and
  returns the party. The isle also closes at the original limit.
- The limit running out fails the run at once.
- A wipe, every entrant knocked out for 10 seconds, fails the run and closes
  it 10 seconds later.
- A leader who leaves the isle or logs out fails the run. A leader who
  reaches another private area first keeps the isle open until they stand in
  none. The loss applies from the moment native admits the party and commits
  the isle, as `area.admitted` reports, even before the isle's first tick. A creation
  that rolls back is charged nothing.

A failure sets a 5-minute lockout and grants nothing. A knocked-out entrant
is detached where it fell when the isle closes, as in other content.

## Tests

- `scripts/tests/systems/content/skirmish.lua` covers the gate, both talks,
  the encounter steps and each outcome against stubs.
- `src/test/tests/map/map_runtime_tests_content_party.cpp` drives the entry,
  refusals, win, exit, timeout, wipe, a leaving leader or member, enemy
  sight, full bags and lockout persistence on the map runtime.
