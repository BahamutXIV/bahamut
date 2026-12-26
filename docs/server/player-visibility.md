# Player visibility

Each map session tracks which other player characters its client has spawned.
The runtime diffs that set against the players currently visible to the
session and ships only the changes.

## Eligibility

Two players can see each other when every check passes:

- same current zone
- same private area name and private area type
- same content group when either session has one. The members of an in-place
  duty stand in the public zone and count as ungrouped
- within the area of interest radius on public zones

A session sends and receives visibility traffic only after its client
confirms the current arrival and while updates are unlocked. A real zone-in
clears the confirmation until the client acknowledges the new zone.

A trust sees and is seen like a player with one extra gate. Its viewer must
have confirmed its arrival at least five seconds ago, and each further trust of
the same leader waits one more second, in summon order. A real zone-in resets the
viewer's confirmation time, so the trusts disappear with the wipe and return
through the same gate. The one-second maintenance tick re-runs the diff for
trusts, because they send no position packets, and re-sends the leader's party
roster once the trust is visible to its leader.

## Spawn bundle

A peer spawn opens with `AddActor` and closes with `ActorInstantiate`, the
same rebuild bracket the self spawn uses. Between them the bundle carries
speed, position, appearance, display name, state, status, and icon packets,
plus grand company, title, job, and mount packets when the character has
them. The position packet targets actor `0` and does not mark the actor as
zoning. The instantiate binds the `Player` class with the non-self parameter
list. A `SetActorProperty` core snapshot follows the bundle so the viewer
sees correct parameters when targeting the peer. It includes the peer's bazaar
sign and surcharge percent, described under
[Player Bazaar](../gameplay/trade-transactions.md#player-bazaar).

A player with a target also ships `0x00D3` after the instantiate, because
`/assist` reads the target from that packet alone.

A player with a party sign also ships it, so a viewer who streams that player
in later still sees it. `/target-sign` self signs are written to the thousands
digits of `charaWork.parameterTemp.targetInformation` on the sender, and target
marks to the millions digits on the marked actor, as
`xivl-decomp:docs/actor/player-nameplate-icons.md` reads them. Each party holds
one actor per mark. A mark update goes only to party members whose client holds
the marked actor, and a marked player's self sign reaches other viewers without
the mark. A despawn or relog of the marked actor drops its mark, and a disband
drops the party's marks. The client draws a target mark only for members of a
content group of kind 30001, which the server does not publish.

Groups visible only to their owner never ship to a peer: command palette, achievements,
special event work, inn packets, hotbar, and quest properties.

## Hidden gear

`/display` sends command 12013 with a part, `1` for the head or `2` for the
main hand, and then `0` to show it or `1` to hide it. The choice is saved with
the character and applies to the player's own client and to every viewer.

A hidden head is an empty head slot in each `SetActorAppearance`. A hidden main
hand keeps its graphic and sends `0x00E4` kind `2` with value `1` after the
appearance. The client is INFERRED to apply that flag to a sheathed weapon only,
so the weapon shows while it is drawn. See
`xivl-decomp:docs/actor/weapon-slot-attach-and-sheathe.md#hide-gate`.

## Triggers

The diff runs when a client confirms zone-in, on every position update,
after a seamless crossing, and after a teleport within the same zone. Every visibility
delta routes through the receiving session's pending sends, which drain on
that session's next client packet. One queue per receiver keeps spawn,
movement, and removal packets for an actor in order.

Movement relays to exactly the sessions that hold the mover spawned, through
the same queue, so a move never reaches a client before the actor's spawn or
after its removal. A position report relays as `0x00CF`, which gives the
client a point to walk the actor toward. A teleport within the same zone sends
`0x00CE` spawn type 0, which places the actor at once, and then `0x00CF` with
state 0 at the same point, so the actor does not walk back to its earlier
target.

A player's own `0x00D0` goes out as a zone broadcast when a mount, a status or
a script changes its speed, because the client walks other actors at the speeds
of the last `0x00D0`.

Zone broadcasts originating from a session carry the sender's private area name and
type plus content instance identity. A receiver accepts the packet only when
those stamps match. This traffic also carries the content group and uses the
same group rule as peer visibility.

Engine ticks built with `PublicBroadcastScope` carry no private area, content
instance, or group stamp and are visible by zone. The actors of an in-place
Guildleve area tick with that public scope, so bystanders receive their
movement, combat and health updates.

Party members admitted into a leader's content area carry the leader's private
area, content instance and content group stamps, so they see the leader and
each other. A content tick also streams the area's actors to each arrived
member. Packets for the leader's quest, its waiter and its event replies
target only the leader.

## Content area actors

A content area's actors reach every session inside its instance, the owner
and each admitted party member alike. A forced zone-in spawns them. A
position update, and a content tick for the owner and its members, streams
any actor the session has not received yet. An owned guildleve area streams
on position updates only. Each session records the actors it was sent, so
none ships twice. Matching instance stamps alone admit no other session.

An actor ships from its area's curated spawn record. A battle NPC without
one, such as a `spawnBattleNpcById` mob in a quest trial, ships from its
catalog row: the actor class's path, display name, property flags and event
conditions. An actor with neither stays unshown and does not stop the rest
of the spawn. Guildleve battle NPCs ship only through the private ambient
spawn.

When the run finishes or its owner's session ends, every other session that
was sent an area actor gets its `RemoveActor` and drops it from its known
set. A member knocked out in place gets no warp to clear its client, so this
removal is its only one.

## Removal

`RemoveActor` ships to every client that knows a player's actor when that
player leaves the area of interest, changes zone or private area, starts a
real zone-in, or ends its session. A real zone-in also clears the arriving
session's own known set, because the transfer wipe rebuilds the client's
actor table. A seamless crossing does not clear the known set. Peers that
stay visible are named in its keep-list mass delete.
