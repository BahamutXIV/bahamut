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
finishes the area without a completion reward. Session teardown removes
the actors, releases the instance slot and destroys the Lua run state.
Participant departures use the content area's existing detach and return
behavior. Only the owner can abandon the whole run through its private
manager.

All route placement, movement speed, waves, HP, warning thresholds, entry
rules and cargo quantities are CALIBRATION. The route table in
`scripts/data/caravan_routes.lua` owns the four short forward paths. The
population YAML owns the escort and attacker placements and parameters. Successful completion stores a pending result for each living
admitted player still in the run, then returns the participants. The guide
plays its reward dialogue for a player with a pending result. After that
dialogue, the native achievement owner records the protected cargo
(default 9) toward achievements 1558-1562 and clears the result. Completion
grants no EXP, items or seals. Escort mob kill EXP uses the normal combat owner.

Claims use absolute progress targets so a retry cannot count the cargo twice
after an uncertain save. Pending results last for the session and are lost on
disconnect. Claimed achievement progress persists in `chara_achievements`.
A later successful run adds its cargo to an unclaimed result. Failed and aborted runs
create no claim or cargo progress.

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
| 80 | Successful arrival, before the area closes | Completion banner of the route's town |
| 90 | Escort destroyed, timeout or owner KO, before the area closes | Failure banner |

Each loaded participant is sent the same steps, and one that loads after the
owner takes steps 40 and 70 with the next update. Abandonment and owner zone
exit send no closing step, so the client shows its own abandon banner. The
moment each step is sent is an inference from the client's handling, and no
retail packet capture covers it.

One era video shows the completion banner at arrival
(`xivl-captures:studies/grand-company-caravan-escort-video-breakdown/derived/evidence-map.md`,
Observed order). It also shows participants staying at the destination for the
reward talk and an optional return prompt. Bahamut closes the run and returns
participants at once.
