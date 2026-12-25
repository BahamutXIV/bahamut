# Chocobo caravans

The caravan manager starts an owned content area through
`scripts/globals/caravan.lua`. The four configured managers use the shared
`scripts/caravans/Regional.lua` lifecycle and
`scripts/directors/CaravanGuard/CaravanGuardDirector.lua` Director, spawned
as the client `CaravanGuardDirector` class with the route arguments. A party
leader admits up to seven ready party members through the existing content
admission owner.

The escort advances by elapsed server tick time and stops for each ambush.
Destroying the escort, owner KO, abandonment, timeout or owner zone exit
before arrival finishes the area without a success reward. Session teardown
removes the actors, releases the instance slot and destroys the Lua run state.
Participant departures use the content area's existing detach and return
behavior. Only the owner can abandon the whole run through its private
manager.

All route placement, movement speed, waves, HP, warning thresholds, entry
rules and cargo quantities are CALIBRATION. Every successful run delivers 9
cargo packs. The route table in
`scripts/data/caravan_routes.lua` owns the four short forward paths. The
population YAML owns the escort and attacker placements and parameters.

## Success

Arrival stores a pending result for each living admitted player still in the
run and places the route's caravan leader at the destination. The area stays
open. The leader plays `caravanGuardReward` with the latest run's packs, then
the claim records the protected cargo (default 9) toward achievements
1558-1562 and pays the seals. Its closing prompt offers the return to the issuing NPC and
moves only the player who answers yes. A later talk repeats the reward lines
so the prompt stays reachable, and records nothing.

The area closes when the caravan clock runs out, returning everyone still in
it, or sooner once nobody is left in it. The owner leaving after success does
not move the other participants. The owner cannot start other exclusive content
while the area is still open.

The leaders are actor classes 1500290, 1500291 and 1500292, which carry the
names recorded as Chocobo Caravan Leaders
(`xivl-captures:studies/gamerescape-tables/derived/npcs.csv`). Binding them to
`PopulaceCaravanGuide`, the route each one serves, the leader's position and
the repeated reward lines are inferences.

The same claim pays company seals of the player's own current company, after
the return prompt is answered with either answer. A player with no company
gets cargo progress only. A payment that would pass the rank's seal cap is
refused whole and stays pending while cargo progress is saved. Caravans grant
no EXP. Escort mob kill EXP uses the normal combat owner.

## Rewards

| Route level | Seals for 0-2, 3-5, 6-8, 9 packs | Gysahl Greens on failure |
| --- | --- | ---: |
| Low (difficulty 35) | 15, 25, 35, 50 | 8 |
| High (difficulty 45) | 50, 75, 100, 150 | 12 |

The amounts are from the official 1.20 patch notes. The published rules
(`xivl-captures:docs/caravan-published-rules.md`) name the caravan NPC and the
player's own company for seals. Each eligible player receives the full amount,
once per run.

A destroyed escort, owner KO or timeout after the owner arrives is a failed
run. The owner and each loaded participant, downed ones included, are paid
Gysahl Greens as the run fails. Greens that do not fit stay pending, and the
issuing manager or a later caravan leader pays them. Abandonment, owner zone
exit, disconnect and a client that never arrived pay nothing. A payment that
cannot be made never keeps the failed area open.

The following are defaults without retail evidence: full payment to each
player, seals on the answer that declines the return, direct greens payment to
downed players, and collection of refused greens at the manager.

## Start frequency

A high-level route starts once every 15 minutes for all players, as the
official 1.20 notes give for the mission. Low-level routes have no limit. The
interval is `startInterval` on the route's reward table. That the limit is per
route, runs from a successful start whatever the outcome, and clears on a map
restart is CALIBRATION. A start inside the interval gets the manager's usual
join refusal, since no line for a caravan that is not ready is identified.

## Persistence

Seals, greens and cargo progress are saved in one transaction with the
`caravan.claim` character variable, so a retry after an unconfirmed save pays
nothing twice. Pending rewards last for the session and are lost on
disconnect. Later successful runs add their cargo and seals to an unpaid
result. Claimed achievement progress persists in `chara_achievements`.

Client presentation follows
`xivl-client-scripts:docs/content-director-ui-contracts.md` and
`xivl-decomp:docs/actor/map-marker-lanes.md`. The Director publishes the
retained caravan timer, progress, movement, HP and marker fields. Walking
and stopped statuses do not satisfy the client's escaped-marker gate. No
actor-attached circle or guildleve objective is synthesized for the route.

The Director's `step` work value drives the banners and the HUD
(`xivl-client-scripts:docs/director-duty-presentation.md`, Caravan escort
steps):

| Step | Sent | Client result |
| ---: | --- | --- |
| 40 | First update after the owner arrives | Commencement banner of the route's town |
| 70 | Right after step 40 | Caravan HUD |
| 80 | Successful arrival | Completion banner of the route's town |
| 90 | Escort destroyed, timeout or owner KO, before the area closes | Failure banner |

Each loaded participant is sent the same steps, and one that loads after the
owner takes steps 40 and 70 with the next update. Abandonment and owner zone
exit send no closing step, so the client shows its own abandon banner. The
moment each step is sent is an inference from the client's handling, and no
retail packet capture covers it.

One era video shows the completion banner at arrival
(`xivl-captures:studies/grand-company-caravan-escort-video-breakdown/derived/evidence-map.md`,
Observed order), with participants staying at the destination for the reward
talk and an optional return prompt.
