# Linkshells

Player linkshells are named groups of up to 128 characters. World owns the
membership, the roster projection, and every change to them.

The rules live in
[`linkshell_manager.cpp`](../../src/world/linkshell/linkshell_manager.cpp) and
[`group_relation_manager.cpp`](../../src/world/group/group_relation_manager.cpp).
The request handlers live in
[`client_session_linkshell.cpp`](../../src/world/client_session_linkshell.cpp).
Rank values and the member cap live in
[`linkshell_rank.h`](../../src/common/social/linkshell_rank.h).

NPC linkshells are a separate system with their own `chara_npc_linkshells`
table. See [quest rewards](../scripting/quest-framework.md#rewards) and the
`npcLs` enums in the [codegen policy](../codegen-policy.md).

## Ownership

World writes the `linkshells` and `chara_linkshells` tables and each
character's `current_active_linkshell` column on `chara`. The
[architecture page](../server/architecture.md#persistence) describes the
service persistence boundary. Lobby also writes membership for new characters,
and character deletion removes it. See
[character deletion](../database/schema.md#character-deletion).

Map holds no linkshell state beyond the active crest and the pending
operation. It forwards player
requests to World as IPC messages and applies the replies. World answers
create, modify, and disband with a `LinkshellResult` that resumes the waiting
NPC script. Other requests have no reply message.

A shell is identified by name. `chara.current_active_linkshell` stores that
name, and an empty string means no active shell.

## Ranks and limits

| Rank | Value | Allowed actions |
|---|---|---|
| Guest | `0x01` | No management actions |
| Member | `0x04` | No management actions |
| Leader | `0x07` | Invite members, and kick members of lower rank |
| Master | `0x0A` | Everything a Leader does, plus crest change, disband, and rank change |

| Limit | Value | Source |
|---|---|---|
| Members per shell | 128 | `kLinkshellMaxMembers` |
| Shells per character | 8 | `kLinkshellMaxAllowed` |

A new shell gets its founder as Master. A new member joins as Member. Roster
rows are sorted by character name. The shell projects the master id, crest
icon, and shell rank as group work values. Each member's rank is projected by
roster index as `work._memberSave[i].rank`.

## Create, modify, and disband

The linkshell NPC script
[`PopulaceLinkshellManager.lua`](../../scripts/actor_templates/populace/PopulaceLinkshellManager.lua)
sends each request and waits on the `ls_result` signal. Map allows one pending
linkshell operation per session. The reply must match the operation id, the
session generation, and the waiting event.

| Request | Result 0 | Result 1 | Result 3 |
|---|---|---|---|
| Create | Created | Name already in use | Any other failure |
| Modify | Crest changed | Not sent | Any failure |
| Disband | Disbanded | Caller is not the master, or the shell is gone | Any other failure |

Create returns 3 when the caller already has 8 shells.

Create inserts the shell, the founder row with Master rank, and the founder's
active selection in one transaction. After the commit World caches the shell,
sends the founder the roster, the `/_init` work values, the created text
`25123`, and the active selection. It then sends the crest plate to map and
the result.

Modify supports the crest argument only. The caller must be the master.
The name and master arguments return 3. The crest is saved before any
projection. Each loaded member then receives refreshed `/_init` work values,
and each session with the shell active receives a plate update.

Disband requires the caller to be the master. One transaction clears the active
selection of every member who has it set to the shell, removes all member rows,
and deletes the shell. After the commit World cancels pending invites to the
shell, clears retained tokens and active state in live sessions, and sends each
loaded member a refreshed list. A member whose list cannot be rebuilt loses its
retained slots. Disband still succeeds. The script shows
`M25_LINKSHELL_HAS_BEEN_DISBANDED` on result 0.

## Invite

[`LinkshellInviteCommand.lua`](../../scripts/commands/client/LinkshellInviteCommand.lua)
sends the shell name and either the target actor or the invitee character
name. The name form takes precedence when both are present. World resolves a
name against online sessions by exact, case-sensitive match, and a name that
matches no session takes the target-not-in-World row. That text for an unknown
name reuses the existing row and is not established by retail evidence. World
checks these in order. Each refusal sends the text shown to the inviter. No
refusal creates a relation.

| Condition | Result |
|---|---|
| Target is not in World | Text `30544` |
| Shell not found, or the sender is below Leader | Backend error, no text |
| Target is already a member | Text `25282` with the target name |
| Shell holds 128 members | Text `25158` |
| Target already has a pending linkshell invite | Text `25196` |
| Inviter already has a pending linkshell invite | Backend error, no text |

When all checks pass World creates a relation between inviter and target. The
relation is group type `50001` with command `10002` and the shell group as its
topic. Both players receive the relation roster and work values. The target
receives text `25150` and the inviter receives text `25151`.

[`LinkshellInviteCancelCommand.lua`](../../scripts/commands/client/LinkshellInviteCancelCommand.lua)
lets the inviter cancel. Only the host of the relation can cancel. Both players
receive text `25191` for the host and `25192` for the target, and the relation
is deleted. Disconnecting deletes the relation without text.

## Accept and decline

The target answers through a group invite result for type `50001`. Result 1
accepts. Any other value declines. The relation must exist and name the sender
as the target, and the shell must still exist.

Acceptance rechecks the issuer. If the inviter is no longer Leader or above,
World cancels the relation with texts `25191` and `25192` and adds no member.

| Condition on accept | Result |
|---|---|
| Target already has 8 shells | Text `25153` to the target |
| Shell holds 128 members | Text `25158` to the inviter |
| Otherwise | Member row inserted as Member |

After a successful insert World caches the new member. It sends the refreshed
roster to every loaded member and retains each roster token. The joiner gets
text `25157`. The other members get text `25284` with the joiner name. A
decline sends text `25189` to the target and `25190` to the inviter.

A completed answer deletes the relation group on both clients and frees both
players for a new invite. A backend error in the answer, such as a failed load
of the target's memberships or a failed member insert, returns first and leaves
the relation. The member row commits before the roster packets are built.

## Kick and resign

[`LinkshellKickCommand.lua`](../../scripts/commands/client/LinkshellKickCommand.lua)
and
[`LinkshellResignCommand.lua`](../../scripts/commands/client/LinkshellResignCommand.lua)
both send a leave request to World. Kick names a member. Resign applies to the
sender at any rank.

A kick is refused with a backend error and no text when:

- the shell is not found
- the sender is below Leader
- the named member is not in the shell
- the target's rank is not lower than the sender's

Removal deletes the member row and clears the member's active selection in one
transaction when it names the same shell. The cache and the live session
change after the commit. World then deletes the shell group on the removed
player's client and rebuilds the remaining list in retained slot order. If the
shell was active it sends a zero plate to map. Remaining loaded members get a
refreshed roster without the departed row. If the removed player's rebuild
fails, World clears that player's retained slots and ends the request with a
backend error, before the plate and the roster refresh.

## Rank change

[`LinkshellAppointCommand.lua`](../../scripts/commands/client/LinkshellAppointCommand.lua)
sets a member's rank. World refuses with a backend error and no text when:

- the shell is not found
- the sender is not the master
- the new rank is not Guest, Member, or Leader
- the named member is not in the shell
- the named member is the master

World saves the rank, then sends `/memberRank` work values to every loaded
member who holds a roster token.

## Active selection

[`LinkshellChangeCommand.lua`](../../scripts/commands/client/LinkshellChangeCommand.lua)
sets the active shell by name. An empty name clears it. A name that is not a
shell the character belongs to is refused with a backend error and no text.

World saves the selection on `chara`, then updates the session and sends the
client an active linkshell packet. It then sends map a plate with the crest,
or zero when cleared. Map rebroadcasts the crest properties to the zone.
World sends no confirmation text.

## Chat delivery

Player linkshell chat uses selected-group opcode `0x00C9`. When a player selects
an active linkshell, chat is delivered to the other live members in the same or
another zone. The sender receives no echo, and nonmembers are skipped. Queued
delivery is revalidated against current membership, that membership's
generation, and the exact recipient token, so a disconnect or leave revokes it
and a later rejoin cannot revive the old queued send. Sender membership and
active selection are checked when the message arrives. Membership generations
come from a registry-lifetime monotonic source, so replacing or ending a
session cannot make an old queued send current again. If a base packet later
fails after Login replay, the replay's party and linkshell delivery tokens and
generations are rolled back. Successful active-linkshell cleanup remains in
effect. Generation values consumed by a rejected replay are not reused.

## Login replay

Login replay rebuilds linkshell state after a client connects.

1. World loads every membership of the character.
2. It orders them by the session's retained slot order.
3. It builds each shell roster and records the roster token for each shell.
4. It checks the stored active name. If the character is no longer a member of
   that shell, World clears the stored name and the session state.
5. It adds the active linkshell packet and relays the login packet to map.
6. After the relay it sends map the crest plate when a crest is active.

World retains the new tokens, slots, and membership generations only after the
rest of the replay has validated. For a shell the session held no token for,
online members who hold one receive a refreshed roster. A repository or packet
failure ends the replay with an error.

A received linkshell line carries display type 5 plus the shell's position by
ascending group id among the recipient's shells, the number the client gives it
(`xivl-decomp:docs/net/named-group-apply-and-chat-type.md`). The retained slot
order does not change it.

Linkshell chat delivery and the lobby enrollment settings are described in
[configuration](../operations/configuration.md#files).
