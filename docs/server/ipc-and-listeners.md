# IPC and listeners

The world service owns client connections and routes session traffic to map
services through typed ZeroMQ messages.

## Service boundary

World is the ZeroMQ router and map services are dealer peers. A single I/O
thread owns the sockets. Channels are non-owning transport handles. Endpoint
registration is asynchronous, and startup waits for registered endpoints.

IPC uses the BIPC v1 envelope with a 48-byte header and one typed body. Its
little-endian header carries the scope, body length, session id, World
registration, attachment generation and a 16-byte peer incarnation.
Decoding rejects unsupported headers, mismatched identities or scopes,
trailing bytes and incomplete or oversized payloads. Both services require
this envelope. There is no compatibility mode.

Client packet streams cross the service boundary unchanged. Typed messages
carry routing and service control.

## Identity and liveness

A client connection establishes its session id in its session-ID frame. Later
packets must match that identity. Repeated session-ID frames cannot rebind the
connection, and a ping before the session-ID frame cannot create ownership.

Map establishes its configured World association through PeerHello,
PeerChallenge, PeerReady and PeerEstablished. World admits normal traffic
only after Established reaches the socket. A replacement association waits
for the previous owner's cleanup acknowledgement.
World refuses a zone-channel login with a retryable Map-unavailable error
only if the Map routed for the character's
zone has no established association. Other Maps do not gate the login.

Only validated traffic for the current association refreshes liveness.
Heartbeats cover idle periods. Boot grace lasts until the first validated
message. A silent peer loses its routed sessions and client connections.

## Session status

Every session envelope names its captured peer incarnation, session id, World
registration and Map attachment. Dispatch checks that tuple before looking up
a client, applying an operation or consuming a reply. Queued work retains its
original tuple through retries, handoffs and replacement registrations.

The [admission barrier](session-flow.md#admission-barrier) and the zone
lifecycle also carry admission status: the Map incarnation, admission grant,
World registration and Map registration. `SessionBegin`, `SessionBeginConfirm`,
`SessionEnd`, `SessionEndConfirm`, `WorldRequestZoneChange` and `WorldError`
carry it, because a barrier-admitted session's handoff must name the grant it
runs under. Every other per-session message, such as party, linkshell, trade,
social, relay, link-dead and drain traffic, relies on its envelope scope. A session admitted without a barrier holds no grant, and
its lifecycle messages carry an empty admission status that receivers accept.

Lifecycle messages retain their source and destination admission status alongside the
exact request identity. Begin confirms the new Map registration before its
client response can release queued gameplay. A source session end confirmation
does not grant destination admission.

A Begin confirmation's `reloadOnly` flag binds native source ownership without
releasing queued initial-login controls. The
[airship reload path](session-flow.md#disconnects) retains those controls
through destination admission.

Admission challenge, confirm, state, published-request closure and release
messages use Peer scope and retain their barrier and grant checks. Heartbeats
and player-search peer collection also use Peer scope. World's heartbeats and
confirms name its process so a Map can end grants a previous World issued,
and Map heartbeats name the Map's boot so World can drop grants a restarted Map
no longer honors. The
barrier section defines their closure and replay contract. Map sends an
admission reply, or a lifecycle message that carries a grant, only while its
cached database-writer flag is set. This covers failure confirmations too. That flag is refreshed by the writer's
renewal timer, so egress never queries the database.

## Trusts

A Map seats a client-less trust in its leader's World party with
`TrustAdd` and withdraws it with `TrustRemove`. Both use the leader's
session scope, and the body must name that leader. World keeps the trust as a
party member owned by the leader. It is never a registered session, never
elected leader, and never a promote or invite target. The roster shows it
online under the announced name.

World refuses an add when the leader is not registered, the leader is in a
party it does not lead, the trust id is a registered session or already seated,
or members plus open invitations would pass eight. A trust leaves through an
oust. World also drops every trust of an owner who leaves, is ousted, disbands the
party or unregisters. A Map lost to liveness unregisters its sessions, which
drops their trusts. `TrustRemove` is accepted from a retiring owner and does
nothing for a trust that is already gone.

## Client listener

The world TCP listener separates the first read from later reads. It retains
partial frames within a fixed buffer limit. The queued response limit excludes
the write in flight.

Deferred responses, peer closes, and shutdown run on the listener I/O thread.
Listener limits are defined in [configuration.md](../operations/configuration.md).

## Response balance

World counts one pending reply for each reply-bearing backend send actually
admitted to its outbound queue. Socket retries add no reply debt. Candidate
work held behind Begin admission owns queue capacity and gains reply debt only
when a matching successful Begin confirmation releases it. A matching empty
client burst balances one request but cannot admit a session. Stale replies
cannot debit a replacement registration. Admission controls and unsolicited
bursts do not add pending client replies.

Party group initialization owned by world can hold a client stream until its
initialization response arrives. Player work groups owned by map use the high
bit identity shape and pass through without that wait. World never sends their
group initialization. World party identifiers clear the high bit, so the two
ownership classes cannot overlap.

## Queue limits and faults

The `IpcPolicy` constants in `src/common/service/ipc_endpoint.h` are fixed in
code, not settings. They bound normal encoded bytes and message counts
independently in each direction, per peer and per process. Messages are at most
4194304 bytes. Each peer and direction holds up to 67108864 bytes and 65536
messages. Each process and direction holds up to 268435456 bytes and 131072
messages. A send may stall for 10000 ms. The limits bound logical encoded
queues, not total resident memory. Socket queues also use send and receive HWMs
of 16 messages and a maximum frame size of 4194304 bytes. A stall closes the
association at the deadline before another send attempt. Held and retained
messages keep their original reservation.
Router identity frames count toward the byte budget. Bootstrap has one
separate coalesced control slot per configured peer.

Publication is ordered across producers. A blocked send retains its exact
encoded head for retry. Router queues preserve each peer's order while other
peers continue. Socket acceptance releases the local reservation and does not
claim end-to-end delivery.

Queue pressure, an outbound stall or a terminal socket fault closes the
association's admission gate and notifies its owner independently of data
queues. The closure warning reports the outbound queue as `queuedBytes` and
`queuedMessages`. It reports the inbound charge of the peer, including
retained messages, as `incomingBytes` and `incomingMessages`. World closes
affected clients. Map settles session teardown and position persistence
before acknowledging closure. Uncertain multipart framing closes the socket,
including every association on a Router. The endpoint owner purges closed
work and reopens sockets after acknowledgement. Shutdown discards retained
work without waiting for delivery.
