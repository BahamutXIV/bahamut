# Session flow

Bahamut keeps account login, character selection, client routing,
and map simulation in separate services. A session id connects those boundaries
without transferring an open client socket between services.

## Login and character selection

The launcher authenticates with the [auth service](auth.md). It passes the
returned login session to the client.

The lobby validates that session before reading the account's characters.
The client keeps the lobby connection alive with its own records, which get no
reply. The lobby does not limit how many packets one connection may send.
Character selection returns the world endpoint and the session information
needed for the next connection.

Deleting a character from the list removes it for good. The lobby deletes the
character and all of its dependent rows in one transaction, so the name can be
used again. See [schema.md](../database/schema.md#character-deletion).

## World entry

The world service authenticates the selected character and reloads the saved
profile. It then chooses the map service for that zone. A login whose character
the airship claim source reports as holding a Pending claim or refund after a
restart first waits for the [admission barrier](#admission-barrier). Other
logins do not. The barrier is inert until that source is registered with
World's admission registry. No shipped airship consumer registers it.

World sends `SessionBegin`. After a barrier it carries that Map's admission
grant, and Map checks the grant before loading the character or running
admission callbacks. Map creates its runtime session and replies with
`SessionBeginConfirm`.
Client packets can then pass through world to the assigned map service.

Production Map startup requires exclusive
[database writer ownership](../database/schema.md#map-writer-ownership) for its
logical endpoint. A duplicate writer refuses startup before runtime callbacks
or IPC registration, naming the holding database connection after a few
seconds of retries. A running Map that loses ownership stops itself. This
endpoint lock does not establish that every Map has closed a particular
character's retained work. A Pending airship claim or refund after a World
restart closes that through the [admission barrier](#admission-barrier).

On a map login while accrued play time is zero, `scripts/globals/player.lua`
grants the starter inventory for the character's class and tribe and equips a
main hand plus armor. The equipped weapon is required for active mode and the
combat tutorial. Session teardown persists elapsed whole seconds, so zero is a
gate rather than a saved once flag. A very short session can satisfy it
again.

The current capture catalog records no observed `0x0003` S2C inventory resync
packets (`observedIn: []`). This bootstrap must not be described as an
implementation of retail inventory resync behavior.

## Admission barrier

The barrier is a contract for the airship claim source that registers with
World. For a fresh login that source reports as holding a Pending airship claim
or refund after a restart, admission requires closure from every configured
Map endpoint, including Maps that have never hosted the character. World
freezes that membership for the barrier and retains it while admission waits.
Logins the source does not report never start a barrier or wait on one, even
when a Map is down. A Map can still refuse such a login's `SessionBegin` for a
character it holds under a barrier or a live grant, as described below.

1. World queries each Map for a challenge tied to its current incarnation.
   Querying does not revoke existing authority.
2. A matching confirm consumes the challenge and revokes older grants before
   Map starts draining. An accepted confirm can remain held while an operation,
   retained save or domain obligation is unknown.
3. After every member accepts revocation, World echoes exact closure of
   published requests. That closes transport ownership without establishing
   arrival, refund or successful persistence of a discarded snapshot.
4. Each Map closes the character's live, suspended, queued and retained writers
   before issuing Ready and a grant. Failed saves retain their frozen plan and
   completed progress. Unknown financial outcomes remain held. Map checks its
   database ownership again before publishing Ready.
5. Only every member's Ready permits World to reload routing and begin the
   new admission. A missing reply or dead peer does not remove a member or
   prove closure.

An incomplete barrier retries once a second until its admission expires, 30
seconds after the claim starts. World applies expiry before it handles any
reply in that pass, so a late reply advances nothing. It erases the barrier,
stops retrying and sends each Map that answered a release, and the waiting
claim fails like any other expired wait. A later claim starts a new barrier.

A Map that accepted a confirm refuses a normal `SessionBegin` for the
character while the barrier holds it, so a delayed normal login cannot
recreate a writer the Map already closed. The hold ends only when a Begin
carrying the grant is accepted, when World's release arrives, or when the Map
hears a different World process. Time never ends it, and the grant stays valid
because World keeps relying on an unused grant for later handoffs. A release
revokes a grant only while no session has used it.

A lost release leaves that character refusing normal Begins on that Map until
a later barrier or a World restart ends the hold. This is a documented gate.

A session that holds a grant refuses a normal Begin or End until it ends or
its World is replaced. Each confirm and heartbeat names the sending World
process, and a confirm that does not name one is ignored. World sends its
heartbeat to a Map before any other message to it, so a restarted World's first
Begin arrives after the Map has heard the new name. When a Map hears a
different World than the one that issued a grant, it ends that grant: the
session it backed continues as a normal session, and unused grants are
dropped. An End for a granted login also ends that login's initial Begin,
including when the session never loaded.

Map heartbeats name the Map's boot. When a heartbeat shows that a Map restarted,
World drops the grants it holds for that Map, so the next handoff to it is
normal. A handoff that races ahead of that heartbeat fails at the destination
after the source ended, and the character is recovered by the usual
disconnect path. This is a documented gate.

Exact active retries replay the same control result. Superseded confirms cannot
revoke a newer grant. A restarted Map has no grants, and a restarted World must
establish a new barrier. Lifecycle traffic for a granted session must match the
current grant and registration before it can reach a replacement session. A
session admitted without a barrier holds no grant, and its traffic carries
none.

Map reads its cached database-writer flag, refreshed by the writer's renewal
timer, before it publishes an admission reply or a granted session's lifecycle
message. A clear flag withholds them without a database call.

The initial login grant admits one logical login. Exact held retries can resume
it, but session end prevents the old login from recreating a session. New exact
zone requests can still return to a Map during the same World registration.

## Zone changes

A zone change within the same map service keeps the route and updates the map
session. A change to another map service begins a handoff.

World sends `SessionEnd` to the old map service. After
`SessionEndConfirm`, world sends `SessionBegin` to the destination. The route
changes only through this confirmed sequence.

Map assigns each zone request a nonzero identity before queuing it. The
source retains the request and its origin through publication and session
end. An identical retry reuses that request. A different request is
refused while its outcome is unknown. World validates the source and World
registrations, carries the identity through End and Begin, and sends an
exact terminal result after destination admission confirms. Same-endpoint
requests receive an explicit result. A source End confirmation alone does
not drop a request that can still admit a destination writer.

Map rejects a dropped request's delayed Begin before loading the character or
running admission callbacks. Dropped identities survive session removal.
Separate requests can return to a map during the same World registration.

A failed or held destination admission keeps an airship handoff unknown. For
any other request, the source has already saved and left and no Begin retry
exists, so World ends the session through the disconnect path and closes the
client connection. It then sends `SessionEnd` to the destination and, unlike a
normal disconnect, repeats it once per second on a healthy map until the exact
confirmation arrives. A normal disconnect retries only when its endpoint
recovers from silence, because a repeated End could discard a position save the
map still retains. The confirmation also answers the source request.

A position update inside a zone-line box starts a zone change in the same map
service and lands the player at the row's destination point.

## Logout

The Logout command asks whether to exit the game, return to the character
screen or stay. A player who is not engaged leaves at once. The server ends the
event and then sends the matching packet. Any other answer ends the event and
stays in game.

An engaged player, meaning auto-attack is on with a target, first sits out the
client's countdown through `delegateCommand` and `eventCountDown`. Only a
completed countdown performs the chosen exit. A cancel, or a widget that fails,
keeps the player in the game. The duration belongs to the client widget. Both
the engaged test and the use of the countdown are CALIBRATION. The method and
its results are described by
`xivl-client-scripts:docs/logout-command-contract.md#methods`.

Damage and a knockout during the count do not cancel it. A zone change ends the
event without a logout. A disconnect during the countdown follows the normal
session end.

## Disconnects

World removes the departing character's online presence and social authority
when its last current client channel closes or an authenticated replacement
arrives.
It retains the original map endpoint and registration generation until exact
session end or the all-map barrier closes that ownership.
Chat connections have no map route.

World sends `SessionEnd` to the owning map. If a zone handoff is already
pending, it preserves that handoff's destination in subsequent end requests.
Map cleans up the departing runtime session and saves its state before sending
`SessionEndConfirm`. A failed save or held transaction returns a nonzero error
and keeps the reservation. While a replacement waits, world retries the end
request at most once per second. When a map declared dead sends traffic again,
world probes every reservation routed to it at the same cadence until resolved,
including those without waiters.
A normal session end confirmation must match the original endpoint, ending
registration generation and expected destination. Complete all-map closure can
also end the reservation before a replacement starts.
Stale or mismatched confirmations cannot affect a later registration.

A retained reservation releases its character 60 seconds after the last client
packet World accepted on that session, even when the final save failed or the
owning Map is absent. A waiting replacement is admitted at that point by its
next retry or login. Admission first writes a fresh random key into the
character's [`chara_sessions`](../database/schema.md#character-sessions) row,
as every new zone registration does. The claim never waits on the row: while
an older transaction still holds it, admission keeps waiting. After the claim,
every write retained from an older registration is refused, including
inventory transactions, status effect, position, playtime, rested and
experience saves. World keeps the released End and retries it until a Map
confirms it. That Map discards the superseded saves instead of applying them.
Progress after the last successful save is lost rather than merged into the
replacement. A reload transaction the older login left unknown on a Map
still settles, so its saved outcome is kept. When a login ends, World
removes its row, and a writer that finds no row is refused.

Map retains an enforced End's immutable save plan after session removal.
Retries resume its remaining saves with the same absolute playtime and captured
placement. A failed save keeps session end held. If neither a session nor a
retained plan exists, Map settles remaining domain work and can discard a
queued position snapshot before confirming absence. This confirms no future
writer rather than successful persistence of that snapshot.

An airship position hold retains the authorized end request and remaining save
snapshot after a failure. An exact retry must complete those saves before map
confirms session end. New admission waits while that work remains. Session end
removes the registration's queued zone requests from pending and active send
buffers, then releases its position fence after rechecking ownership. A
suspended Guildleve session keeps its fence until its registration ends.
Teardown does not settle the airship booking or payment.

After World peer loss, map captures each airship teardown's registration and
travel context and retries held work at the heartbeat cadence. The retry also
covers retained saves whose session has already been removed. New World
traffic does not cancel that work or grant it authority over a replacement
registration. An unknown travel transaction keeps teardown held until its
outcome is resolved. Peer loss itself proves neither arrival nor refund.

The regular reload update reads back retained airship transactions under their
captured session ownership. A proven arrival or abort applies the stored
booking and placement together. A preparation that did not save releases
its hold without rewinding current movement. Saved preparation remains
pending until an authorized continuation. Failed or conflicting reads keep
the transaction and its position fence held.

A fresh login can claim its exact Pending booking under its current admission
grant. The claim advances the pending version and operation while preserving
the booking's payment, route and captured origin. Map retains the computed
result before COMMIT. An uncertain result requires exact fenced readback before
continuation. A claim that did not save keeps the Pending obligation held.

A source Map can confirm reload ownership while withholding gameplay
admission. World retains initial-login controls and preserves login mode across
the onward handoff. The source emits no zone-in gameplay stream. If that Map
also owns the quoted destination, it uses the local landing operation instead.
Otherwise its exact pending request reaches the destination through the
normal retained request, End and Begin owners.

Destination reload couples placement with Arrived before releasing login.
An authorized abort couples its reload placement with RefundDue. A recovered
admission resumes on its existing map registration. Reload-only Begin
confirmation binds native ownership, while completed admission releases queued
client controls. Reading a saved landing alone does not confirm admission.

While an admission barrier waits, the zone connection receives no handshake,
starts no map session, and cannot replay Login or relay gameplay. The zone
credential is consumed once. Another zone login is refused while admission
waits. A companion chat
connection is retained only when it uses the replacement's credential. This
chat connection receives its own handshake while the zone connection waits.

An unknown admission wait expires after 30 seconds. Expiry or a closed
waiting socket cancels that admission and its companion chat connection.
An incomplete barrier ends with its wait. World restart establishes a fresh
barrier against every configured Map before reopening a Pending airship claim
or refund.
A repeated session-ID frame on the current connection preserves its
registration. See [IPC and listeners](ipc-and-listeners.md) for connection
identity, liveness, relay, and listener contracts.

The handoff state machine lives in
[`session_handoff.cpp`](../../src/world/route/session_handoff.cpp). Map session
rules live in
[`session_lifecycle.cpp`](../../src/map/session_lifecycle.cpp).

## Party map markers

The party list send carries a `0x018D` marker for each member. Map then resends
the markers to every loaded player on the one-second maintenance tick, ten
seconds after the last tick send, or at once when the member list changes. A
content roster gets no resend before Map has sent its list, and a party with a
member Map cannot resolve gets none.

A member in any zone of the viewer's region carries its real position. A member
in another region keeps its slot and is counted, but its 0x28-byte record is all
zero, which the client does not draw. See
`xivl-decomp:docs/net/s2c-018d-client-consumer.md`.

CALIBRATION: the ten-second interval is a server choice. Retail captures show
consecutive `0x018D` packets mostly 5,000 to 29,999 outer-delta units apart,
without establishing the cadence rule. See
`xivl-captures:studies/party-marker-018d-chronology/derived/field-verdicts.md`,
Tuple repetition and capture correlation.

## Trusts

A trust is a client-less player session that Map loads for a leader. The
trust reads a template character row without writing to it and lives in memory
under a synthetic character id from 90000000 to 99999999. Nothing keyed by that
id reaches the database, and World knows the trust only as a party member the
leader owns. A leader that is ready, solo or leading its party, and has fewer
than seven trusts and eight party members can summon one.

Map queues `TrustAdd` and `TrustRemove` under the leader's session scope.
The trust's own output queue drops every client send. Its moves, state changes and
spawn packets reach other players through the usual peer paths.

A zone change in the same Map moves the leader's trusts to the leader's new area.
A session end for the leader, by logout or a transfer to another Map, despawns
the trusts and queues `TrustRemove` ahead of the end confirmation. A party sync
that no longer holds a trust or its leader despawns that trust. A trust World never
adds to a party is dropped after a short wait. Despawn removes the actor from
every viewer, clears mob enmity and claim references, and erases the session and
its side tables.

The range 90000000-99999999 is reserved for trusts. At service start, after the
database is ready, Map reads the highest `chara.id` and logs an error if it is
90000000 or more. A leader owns the block of seven
ids at `90000000 + leaderSessionId * 7`, so a leader session id above 1428570
cannot summon a trust. Party reconciliation uses the owner's confirmed World
snapshot, not a local content-boundary roster. A removed trust's id stays out of
the allocator until a party sync shows World dropped it, 30 seconds pass, or the
leader's session ends; a spawn with no free id is refused.

The roster rebind after a spawn is skipped when a party member is on another
Map, because Map cannot resolve that member's actor.

### Loadout

A spawn can carry a loadout: base class, optional job, level 1-50 and up to 24
gear item ids. Map applies it to a copy of the template's character in memory
and installs the copy only when the stats recalculate, before the first
visibility refresh, so the first spawn packets already show the class, job and
gear. The copy keeps the template's identity and look, drops its other class
levels, attribute points, inventory and worn set, and gets the acquired actions
of the class and job at that level, a rebuilt hotbar, and one bag row per worn
item (unique ids in a reserved high range, quantity 1, full durability). Each
gear item goes to the slot its catalog equip point names. An item the class
cannot wear, with no catalog row or with no free slot is skipped with a
warning. Archers need an arrow item in the list, since the shot actions check
the ammunition slot. HP and MP fill on a spawn or class change and keep their
fraction on a level or gear change.

`SetTrustLoadout` re-applies a loadout to a live trust. Viewers that already
know the trust receive its class and job, level, a new appearance packet and its
HP and MP bars; viewers that do not know it yet see the new state when it
appears. Nothing is saved.

### Owner orders and guard

`OrderTrust` gives one trust an order or a guard post. An order replaces any
earlier order, and a guard request clears any standing order so the post takes
effect at once. The guard post is separate and a release clears both.

| Order | Behavior |
| --- | --- |
| attack | Engages the named hostile mob even when nobody in the party is fighting it. The order ends when the mob dies, leaves the trust's view or an engage on it is refused. |
| heel | Sheathes, ignores every mob and runs to the leader. The order ends once the trust is within 3 yalms of the leader. |
| stay | Latches the spot the trust stands on at its next think, sheathes, ignores every mob and walks back to the spot when moved more than 1.5 yalms from it. It never warps to the leader. Out-of-combat healing and buffs continue. |
| guard | Latches the spot like stay and fights any hostile mob within the radius of it, nearest first, with the radius from 1 to 30 yalms and 12 by default. It walks back when more than 2 yalms from the spot, ignores the leader's target and never warps to the leader. |

A later attack, heel or stay order suspends the guard until it ends. There is
no retail capture of these radii, distances or the rule that a trust on stay
ignores mobs. They are DESIGN.

The template is named by account username and character name. Map looks up the
state-2 character row with that pair read-only on every spawn.

Scripts drive trusts through the player handle (`spawnTrust`,
`despawnTrust`, `clearTrusts`, `getTrusts`, `setTrustLoadout`, `orderTrust`).
The spawn, despawn, loadout and order actions apply on the caller's own trusts only.
Core scripts and the `!trust` command of the optional
[trust module](../../modules/trust/README.md) drive them through these methods.
Core never requires the module. The optional `globals/player` hooks
`onZoneInComplete` and `onClassLevelChanged` support them. [Lua runtime](../scripting/lua-runtime.md#player-hooks)
describes when each runs.

### Refused script actions

A script action aimed at a trust is refused with an action failure: every
`WorldManager` request (zone changes, jail and pardon, level, immortality, GM
badge, behests, guildleve and warp helpers, actor and mob spawns, linkshell,
party, group-invite and trade requests) and the targeted character variable and
quest writes. A trust has no client to receive them and no rows to save them to.
