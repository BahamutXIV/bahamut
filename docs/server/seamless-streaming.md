# Seamless crossing and actor streaming

A seamless boundary crossing changes the active zone without pausing position
updates. It ends with a keep-list mass delete that deletes every client actor the
session no longer records.

Boundary rows contain one box for each zone and a neutral corridor. Entering a
zone box from its partner changes the zone. Entering or leaving the corridor
does not.

A row is evaluated only when the active zone is one of the two zones it names.
Each box may carry an inclusive height band. A box with either bound NULL has no
band and accepts every height. The band is tested on the current sample, so a
swept segment never fires a box whose band misses the current height.

Boxes of different rows may share the same ground. A box hit that does not
change the zone, the own zone box or the corridor, settles the point and the
scan continues to the next row, so a stacked box of another row that names the
active zone can still flip it. A settled point is not swept.

Rows are authored in `seamless_bounds.yaml` of the directory for the first zone
(`zone1_id`) under `data/zones/`, and `data/codegen/seamless_zone_change_bounds.yaml`
renders `sql/seamless_zone_change_bounds.sql` from them. The second horizontal
axis is world z and is named `z` in the table.

## Crossing bundle

The zone flip sends the destination environment, map, area master, and player
resynchronization, then the actors streamed by the same position update, then
the keep-list mass delete, all in one response.

The environment order is:

```text
ChangeShadowActorFlag
SetDalamud
SetMusic
SetWeather
SetMap
```

Captures establish this order. The server always keeps music in its captured
slot even though some observed crossings omitted it.

Music is present when the destination supplies it. Party projection is present
when the player belongs to a party.

The player resynchronization opens with self `AddActor` and closes with self
`ActorInstantiate`. These packets form a required rebuild bracket. Omitting the
closing packet leaves the client unable to accept normal actor updates.

The bundle restores command palettes, movement, appearance, name, actor state,
status, icon, inventory framing, and group state inside that bracket. The
crossing does not send a self position update because the transition keeps the
player in place.

After `SetMap`, restoring the anchor uses the stable core packet set recovered from
the crossing captures. `SetActorState` is emitted deterministically. The
`0x0137`, `0x0187`, and `0x0197`, each seen once, remain omitted
because the server has no owned model for them.

The keep-list mass delete is `MassDeleteActorStart`, the kept actor ids, and
`DeleteAllActors`. The client deletes every actor the list leaves out. Retail
sends this mass delete after the spawns that follow `SetMap` and sends no
`SetEventStatus` between `SetMap` and the mass delete. Evidence:
`from_gridania_to_blackshroud.pcapng` and `gridania_to_coerthas.pcapng` in
`xivl-captures:derived/sequences.json`.

The ids ship in the retail chunk shape. While more than 16 ids remain, the
server sends an uncounted `MassDeleteActorX32` block of 32 ids when at least 32
remain, otherwise an uncounted `MassDeleteActorX16` block of 16 ids. The rest
ship in counted `MassDeleteActorX11` chunks of at most 8 ids. The retail
mass delete in
`move_out_of_room.pcapng` (`xivl-captures:derived/sequences.json`)
has this shape, a `MassDeleteActorX32` block followed by two
`MassDeleteActorX11` chunks.

The server keeps every actor it still records for the session, because it
streams partner zone actors across the boundary and does not add kept actors
again. The keep list
names the player, the destination area master, the debug and world master
actors, every actor the session records as delivered, known peer players, the
session's directors, a spawned retainer, and the actors named by the current
target, event, and parked coroutines. The departed zone's area master is not
kept.

Event statuses and quest graphics produced by the crossing response are held
until after the mass delete, and those for deleted actors are dropped.

Keeping directors by id and the status resend below are server safeguards
with no capture behind them. A kept actor that the crossing did not add again
has its default event statuses, quest ENpc overlay, and director notice
statuses sent again ahead of the held packets. That resend returns each
condition to the default its definition declares, enabled unless the
definition disarms it. The crossing's own held statuses still follow it and
win, and a resent status identical to a held one is dropped. Director
statuses are resent only for directors bound to no zone or to either zone of
the crossing, and a director that cannot be projected is skipped.

`KickEvent` is deferred until the end of the combined send. The client ignores
it until the owner actor's spawn sequence marks the event as ready, so zone
spawn packets must arrive first.

## Proximity streaming

Position updates stream nearby actors after boundary evaluation. A crossing
can therefore stream destination actors in the same response, ahead of its
keep-list mass delete.

The search covers the active zone and partner zones in the same region. Actors are
filtered in the horizontal plane. An actor streams once it is within the radius
owned by `kActorStreamRadiusYalms`.

An actor is removed with `RemoveActor` once it is past the wider radius owned by
`kActorStreamRemovalRadiusYalms`. The gap between the two radii keeps an actor
at the edge from spawning and despawning on alternate updates. The removal
radius is a server calibration, not a retail value. Removal checks every
delivered actor, including actors from zones the player has since left by a
seamless crossing. Only actors delivered before the current pass are checked, so
one pass never removes and respawns the same actor.

Removal waits while the session has an open event, a parked coroutine, or a
content group. It always keeps the current and locked targets, the event owner
and trigger actors, gathering and fishing sources, a mob in combat or holding
enmity on the player, and an actor whose push trigger reaches the removal
radius or uses a layout box. Private areas do not remove actors by range.

Ambient mobs are measured from their live position for both spawning and
removal. A mob that streams again takes its live position and HP, and a KO mob
is never streamed again. A script actor moved by Lua is measured from its moved
position.

Each session records actor ids already delivered to the client. Zone-in spawn
and proximity streaming share this record so they do not resend the same
actor. A range removal drops the id from the record, so the actor streams again
when it returns within the spawn radius. The crossing mass delete keeps every
recorded id, so the record and the client's actor table stay in step. A failed
streaming pass restores the prior record before returning.

A quest-gated placement (`actor_spawn_quest_gates`) is skipped by zone-in
spawn, proximity streaming, and partner streaming while the session does not
hold any of its quests as an in-progress scenario quest. Private areas apply the
same rule without a radius. Losing the last of them removes the placement with
`RemoveActor`, once the session has no open event, parked coroutine, or content
group, and never while the placement is the event owner or another pinned
actor. Gaining one of them streams the placement at the end of the request that
changed quest state. The removal wait is a server choice, not a retail value.

When a mob corpse or an ambient mob outside a content instance despawns, every
session that recorded it receives `RemoveActor` once. Sessions inside the despawn
broadcast's area of interest receive it from the broadcast and every other
session receives it directly. A mob in a content instance is removed only by
its instance scoped broadcast.

Private areas and active content instances do not use seamless partner
streaming.

Newly streamed actors receive the session's applicable quest state. This keeps
event enables and quest graphics consistent when an NPC enters range after
zone-in.

## Zone lines

A seamless boundary only joins zones in the same region. Two zones in different
regions do not share a coordinate space, so a crossing between them cannot flip
the map in place.

A zone line covers that case. Each row names a source zone, a box on the
horizontal plane, an optional height band, and a destination zone with a landing
point, a facing, and a lateral spread that fans arrivals out along the line
perpendicular to that facing.

Zone lines are evaluated on the position update, before the seamless check, and
a firing row ends the position pass. The row dispatches the normal transfer
zone-in, so the client receives a loading screen and answers with
`ZoneInComplete`. The arrival carries the fade value observed on an overland
crossing between regions, which is 15.

Zone line rows are authored in `zone_lines.yaml` of the source zone's directory
under `data/zones/` and written to `sql/zone_lines.sql` by the same builder.

A transfer straight back into the zone the session left last uses the
wipe-and-reload arrival instead, including a zone line back across a border
just crossed. The server deletes every actor first and sends the reload value
16 in place of the fade value, with no keep-list mass delete. The outbound crossing
keeps the plain arrival with the fade value 15.

A row is skipped while a zone-in is pending, inside a private area, and inside a
content instance. There is no cooldown: the pending skip is what keeps an
arrival from crossing straight back, and a landing point is also placed clear of
the opposite row's box.

## Event ownership

An event owner is valid when it belongs to the session, a known system actor,
the active content, the active zone, or the session's delivered actor set.
The delivered actor check permits interaction with an NPC streamed from a
partner zone.

NPC actor ids identify the zone that owns their script. Script lookup uses that
zone rather than the player's active zone.

If an event owner cannot be resolved, the runtime releases the event when the
owner type permits it. A queued Lua intent does not run after that release has
cleared the session event fields.

A quest-gated placement is an unknown owner while the session does not hold
its quest, even if the actor id belongs to the active zone.

## Ownership

Boundary and zone-line evaluation live in [`src/map/zone/`](../../src/map/zone/).
Session stream state lives in
[`session_lifecycle.h`](../../src/map/session_lifecycle.h). Crossing,
streaming, spawn and event resolution live in the `src/map/map_runtime*.cpp`
family.

These source files are canonical for packet composition, radius, filters, and
failure handling.

## Scope

Streaming distance uses each script actor's configured spawn position unless
Lua has moved the actor. Ambient mobs use their live position.

Boundary evaluation has no hysteresis. A position that alternates between both
zone boxes can trigger repeated flips.

Quest updates sent after an actor has streamed use the active zone's actor
lookup. Spawn-time quest projection covers partner actors as they enter range.
