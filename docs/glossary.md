# Glossary

This page defines the internal terms that recur across Bahamut's source,
tests, and documentation, and lists the names Bahamut keeps in place of a
different 1.x client name. Each entry points to the page that owns the concept
when one exists.

## Project terms

**Admission.** Two related gates. Session admission is how World lets a login
reach a Map session through a one-use admission credential
([`world_admission_credentials`](../sql/world_admission_credentials.sql)). The
[admission barrier](server/session-flow.md#admission-barrier) is a stricter
all-Map contract that applies only to logins a registered claim source
reports. Rule
admission is the check that accepts or refuses an action before anything is
written, such as a battle command, a quest transition, or a reward grant. See
[player auto-attack admission](gameplay/combat-commands.md#player-auto-attack-admission)
and [completion rewards](scripting/quests.md#completion-rewards).

**Authority.** Two related uses. As session status, it is the
`AdmissionStatus` value in
[`ipc_structs.h`](../src/common/ipc_structs.h): the Map incarnation, admission
grant, and World and Map registration generations that a lifecycle message
names. A session admitted without the barrier carries an empty admission status. See
[session status](server/ipc-and-listeners.md#session-status). More
generally, a service or file is the authority for a fact when it is the
canonical owner that others defer to. Map is the gameplay authority, and the
[enum authority registry](codegen-policy.md#enum-authority-registry) records
the source of each Lua enum family.

**Fenced.** Describes a writer or a read that is held to current ownership.
A fenced Map database writer has lost or cannot prove its ownership claim. It
refuses every statement and Map shuts down. See
[Map writer ownership](database/schema.md#map-writer-ownership). A fenced read
or transaction, such as `LoadSynthesisCharacterFenced` or
`ReadAirshipOutcomeFenced`, runs under the character's row lock. Whether it
also rechecks the session key depends on its caller. See
[character sessions](database/schema.md#character-sessions).

**Lease.** A time-limited claim on one gathering point. A `TruthRevealLease` in
[`node_selection.h`](../src/map/gathering/node_selection.h) records which
player, zone, point, and actor a Truth reveal belongs to and when it expires.
Map publishes it only after the revealed actor's packets are pending. See
[gathering](gameplay/crafting-gathering-fishing.md#gathering).

**Before.** The stored state of a record captured before an operation changes
it. A writer compares the before state with the current rows before writing, so a
changed row refuses the operation instead of being overwritten. Examples are
the Bazaar repair plan, the status-effect transaction, and the raw inventory
before state that loot and materia conversion check under the character fence.

**Settle.** To bring an operation to its saved final outcome. A native quest
completion settles through `activeQuest:settle(spec)` in one transaction, and a shop purchase
settles as one atomic transfer. See
[native settlement](scripting/quests.md#native-settlement) and
[shop purchases](gameplay/trade-transactions.md#shop-purchases). Applied to a
whole session,
the `Settle...ForAdmission` functions in `src/map/` resolve every in-flight
operation of one kind before the session is admitted or torn down. In seamless
streaming, a box hit that changes no zone settles its point, so the scan does
not sweep it again. See [seamless streaming](server/seamless-streaming.md).

**Validation snapshot.** A snapshot captured when an operation is pending and compared
later, at save or while recovering an uncertain outcome. At save, a
mismatch refuses the operation. During reload, the comparison decides whether
the save took effect, did not take effect, or stays unknown.
`TonicStatusValidationSnapshot` in
[`medicine_types.h`](../src/map/session/medicine_types.h) holds the status rows
and registration generations a tonic use depends on. Airship transitions
retain an expected result before COMMIT, so an uncertain save can be
resolved by an exact fenced readback. See
[session flow](server/session-flow.md#world-entry).

## Kept names

Bahamut prefers the authentic 1.x client name, but keeps a widely known
established name over a less familiar client one. See
[identifier layers](conventions.md#identifier-layers).

| Bahamut name | Client name | Note |
|---|---|---|
| `mob` | `monster` | Server-owned combat actors, including hostile creatures, humanoids, and allied battle NPCs. Used in `src/map/mob/`, `data/mob_pools.yaml`, and `data/zones/<zone>/mobs.yaml`. See [combat actor terminology](conventions.md#combat-actor-terminology). |
| Parley | `negotiation` (client-internal) | The command, enum, scripts, and native actions use Parley (`bahamut::Command::Parley`, `scripts/globals/parley.lua`). Client-bound entry points keep the client spelling. See [negotiation judge](scripting/client-event-functions.md#negotiation-judge). |
| ENpc | `populace` | Quest event NPC state in `setENpc`, `updateENpcs`, and the quest ENpc registry. Actor templates keep the client class path under `scripts/actor_templates/populace/`. |
| hotbar | ready command | A class-specific set of command slots, numbered 1 to 30 and stored in `chara_hotbar`. See [setting actions](gameplay/combat-commands.md#setting-actions). |
| `ContentArea` | `PrivateAreaContent*` classes | A scripted content run that a zone creates for a player or party, as in `zone:createContentArea` and `MapContentAreaState`. See [instance scripting](scripting/instances.md). |
| `action` | `gameCommand` | A battle or gathering command definition in `sql/actions.sql` and `scripts/actions/`. The client delivers it through its game-command event path. See [discrimination](gameplay/combat-commands.md#discrimination). |
| Eorzea time (`EorzeaTime`) | Hydaelyn time (client-internal) | In-game clock derived from real time by `ToEorzeaTime` and exposed to Lua as `bahamut.toEorzeaTime`. One Eorzea day is 70 real minutes. |
| `UserData` | `GenericDataPacket` | Opcode `0x0133`. The server name is derived from the receiver. See [opcodes](protocol/opcodes.md). |
| `ChangeShadowActorFlag` | `SetActorIsZoningPacket` | Opcode `0x017B`, which carries the shadow actor flag. |
| `ChocoboGrade` | `SetCurrentMountChocoboPacket` | Opcode `0x0197`. |
| `AchievementAchievedCount` | `SendAchievementRatePacket` | Opcode `0x019F`. |
| `VehicleGrade` | `SetHasGoobbuePacket` | Opcode `0x01A1`. |
| `OrdinaryRetainer` | `OrdinaryRetainer` | The authentic client actor class name, kept as is in `sql/actor_class.sql`, `scripts/actor_templates/retainer/`, and the retainer roster. |
