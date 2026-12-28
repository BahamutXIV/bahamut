GM commands are chat commands that start with `!`. Each is a script under
[`scripts/commands/gm/`](../../scripts/commands/gm/) that declares the GM
permission it needs. A number in parentheses after a command below is that
permission. A listed content module can add commands under
`modules/<name>/commands/gm/`; its README documents them. The `!trust` command
belongs to the [trust module](../../modules/trust/README.md#gm-command).

## Command reference

The header of each script under `scripts/commands/gm/` is the source of this
table. A script opens with a `func:` usage line and a `desc:` line, and its
`cmdprops.permission` field holds the level the caller needs. Some commands
check a higher level for one verb. A command with no usage takes no arguments.
Angle brackets mark a required argument and square brackets an optional one.

| Command | Level | Usage | Description |
|---|---|---|---|
| `!addactions` | 3 | `[job name, abbreviation, or id]` | Grants the caller's job actions without completing job quests. |
| `!addcurrency` | 3 | `<currency id or name> <amount>` | Adds currency to the caller. |
| `!addeffect` | 3 | `[player] <effect> [power] [duration] [tier] [tick]` | Adds a numeric status effect to the caller or named player. |
| `!additem` | 3 | `<item id or name> [quantity] [quality]` | Adds an item to the caller's inventory. |
| `!addkeyitem` | 3 | `<key item id or name>` | Adds a key item to the caller. |
| `!addsets` | 3 | `<job\|all>` | Adds a job's artifact armor and relic weapon to the caller's inventory. |
| `!animation` | 3 | `<animation id>` | Plays an animation on the caller. |
| `!behest` | 1 | `status \| signup \| start \| reset` | Runs a Behest verb at the caller's registered site, or at the nearest warden within reach. |
| `!bring` | 4 | `<player>` | Moves a connected player to the caller's position and zone. |
| `!bringparty` | 4 | `[leader]` | Moves each member of the leader's party, else the caller's, to the caller. |
| `!calamity` | 4 | `[on\|off]` | Reports or toggles Calamity mode for every player on this map process. The override lasts until a restart or a settings reload. `main.CALAMITY_MODE` is the persistent switch. |
| `!checkinstance` | 1 | `[player]` | Reports a player's content group, private area, zone and director. |
| `!checklocalvar` | 1 | `<name> [player]` | Prints one local variable from a named, selected, or calling player. |
| `!cutscene` | 3 | `<catalog-name>` | Plays an allowlisted cutscene. Interrupting a progressed event wedges the client event machine, `!release` does not clear it, and only a relog does. |
| `!dalamud` | 3 | `<0\|1>` | Selects Dalamud sky scene state 0 or 1. |
| `!delcurrency` | 3 | `<currency id or name> <amount>` | Removes currency from the caller. |
| `!deleffect` | 3 | `[player] <effect>` | Removes a numeric status effect from the caller or named player. |
| `!delitem` | 3 | `<item id or name>` | Removes one item from the caller's inventory. |
| `!delkeyitem` | 3 | `<key item id or name>` | Removes a key item from the caller. |
| `!despawnactor` | 3 | none | Despawns the selected generic NPC or content actor. |
| `!despawnmob` | 3 | `<bnpc id>` | Despawns an ambient mob by bnpc id. |
| `!director` | 1 | `status [path] \| signal <name>` | Reports a director's ids, or with `signal` (level 4) raises a signal the caller's content declares. |
| `!ferry` | 3 | none | Registers the caller at the ferry dock they stand on and sails as soon as they reach the waiting pad. |
| `!garuda` | 3 | `pull \| garuda damage <percent> \| garuda hp <permille> \| garuda move <move>` | Steers a running Garuda fight: pulls Garuda onto the caller, raises the damage she takes, sets her HP per mille or makes her use a move next. |
| `!geteffects` | 1 | `[actor]` | Lists the status effects of a named player, the selected target, or the caller. |
| `!getinfo` | 1 | none | Prints the selected target's position, actor id, class name and class id. |
| `!getlocalvars` | 1 | `[actor]` | Lists every local variable of a named player, the selected target, or the caller. |
| `!getvar` | 1 | `<name> [player]` | Prints one character variable from a named, selected, or calling player. |
| `!givexp` | 3 | `<amount>` | Adds experience to the caller. |
| `!goto` | 2 | `<player name>` | Teleports the caller to a named player's current position and zone. |
| `!gotoid` | 2 | `<actor id>` | Teleports the caller to any actor (player, npc, or mob) by numeric actor id. |
| `!guildleve` | 1 | `list [regional\|local] \| status \| accept <id> \| start <id> [difficulty] \| reset <id>` | Lists, accepts, starts or resets a regional guildleve without an aetheryte camp. See Testing commands. |
| `!hp` | 3 | `<amount> [player]` | Sets the health of the named player, else the caller's target (player or mob), else the caller. 0 knocks out a player and kills a mob outright, past damage-taken reductions and shields, with no enmity toward the caller. |
| `!ifrit` | 3 | `pull \| ifrit damage <percent> \| ifrit hp <permille> \| ifrit move <cyclone\|eruption\|incinerate\|vulcan\|plume\|sear\|hellfire> \| ifrit nails \| ifrit nailsink <seconds\|hold> [reverse] \| ifrit nailreset \| ifrit nailmode <mode> [quiet] \| ifrit nailtiming [<fade s> <remove s>]` | Steers a running Ifrit fight. See Ifrit fight commands. |
| `!immortal` | 4 | `[player]` | Toggles lethal-damage protection for the named player, else the selected player, else the caller. |
| `!instance` | 3 | `<catalog-name> \| <private-area-name> <type> \| status \| win \| fail \| reset \| cleanup` | Starts allowlisted content, warps into a private area, reports status, or resolves an outcome. `reset` needs level 4. |
| `!jail` | 4 | `<player>` | Sends a connected player to the jail zone. |
| `!mount` | 3 | `<chocobo\|goobbue\|dismount>` | Mounts a chocobo or goobbue, or dismounts the caller. |
| `!mp` | 3 | `<amount> [player]` | Sets the caller's, selected player's, or named player's mana. |
| `!nudge` | 2 | `[distance] [up\|down]` | Moves the caller along the current facing or vertically. |
| `!nudgenpc` | 3 | `[distance] [up\|down\|left\|right\|rotate]` | Moves the selected non-player actor relative to its current position. |
| `!online` | 1 | none | Prints how many players are on this map process, then the name and zone of up to 8 of them. |
| `!pardon` | 4 | `<player>` | Returns a jailed player to their saved origin. |
| `!party` | 3 | `invite <player> \| join <leader> \| kick <player> \| leader <player> \| leave \| disband \| form <leader> \| <member> \| <member>...` | Sends a party request to the world as the caller. `form` needs level 4. See Testing commands. |
| `!partystate` | 4 | `hp\|mp\|tp <amount> [leader] \| effect <effect> [power] [duration] [tier] [tick] [leader] \| deleffect <effect> [leader] \| raise [leader]` | Applies one state change to each member of the leader's party, else the caller's. |
| `!pos` | 2 | `[player] \| <x> <y> <z> [zone] [player]` | Moves a player to x y z, optionally in another zone. |
| `!quest` | 3 | `<quest> \| add <quest> \| complete <quest> \| remove <quest> \| reset <quest \| all> [phase] \| reset msq [city] \| get <quest> <field> [player] \| set <quest> <field> <value> [player]` | Reports, grants, completes, removes or resets quests, and reads or edits quest variables. See Quest command. |
| `!raid` | 3 | `<ifrit_normal\|ifrit_hard\|ifrit_extreme\|garuda_hard> \| list \| status \| reset` | Enters a raid with the caller's party, skipping the level, class, clear, quest and retry timer checks. A run it starts still sets the retry timer. Verbs are `list`, `status` and `reset` (level 4). |
| `!raidprep` | 3 | `<ifrit_normal> [maelstrom\|adder\|flames]` | Sets the caller up at a raid's quest step as if they had played to it. |
| `!raise` | 3 | `[player]` | Revives the caller or a named connected player. |
| `!release` | 2 | `[player]` | Releases the caller, or a named target, back to normal control. |
| `!reloadcontent` | 4 | `<catalog-key>` | Reloads the content script of an !instance or !raid catalog key, and a raid's director script, on this map process only. |
| `!reloadglobal` | 4 | `<global>` | Reloads one script under scripts/globals through the Lua reloader; `it_kills_with_fire` and `in_for_garuda_wakening` reload the Grand Company quest builders. |
| `!reloadquest` | 4 | `<quest>` | Reloads the script file that defines one quest, on this map process only. |
| `!resetrecast` | 3 | `[player]` | Clears the recasts of the caller or a named player on this map process. |
| `!return` | 0 | none | Releases the caller's KO'd corpse to its homepoint. |
| `!send` | 4 | `<target> \| <destination>` | Sends a player to another player or to a zone. |
| `!sendparty` | 4 | `<leader> \| <player\|zone\|to:shortcut>` | Sends each member of the leader's party to a player, a zone, or a named shortcut. |
| `!setgc` | 3 | `[<0\|1\|2\|3\|maelstrom\|adder\|flames> <rank> [player]]` | Sets the caller's or an online player's grand company and rank. |
| `!setjob` | 3 | `<class or job name, abbreviation, or id>` | Changes the caller's current FFXIV 1.x class or job. |
| `!setlocalvar` | 3 | `<name> <value> [player]` | Requests a local variable change on the named player, else the caller. |
| `!setmaxhp` | 3 | `<amount> [player]` | Sets maximum HP and heals the caller or named player to full. |
| `!setmaxmp` | 3 | `<amount> [player]` | Sets maximum MP and restores the caller or named player to full. |
| `!setmod` | 3 | `<modifier> <amount> [player]` | Sets a numeric modifier on the named player or the selected player. |
| `!setmodel` | 3 | `<model> <slot> [player]` | Sets one appearance slot on the caller or named player. |
| `!setmusic` | 3 | `<type> <song id>` | Changes the caller's music using a 1.x track mode and song id. |
| `!setnpcls` | 3 | `<index> <inactive\|active\|alert>` | Sets an NPC linkshell to inactive, active, or alert. |
| `!setplayerlevel` | 4 | `[player] <level>` | Sets a player's active class level. |
| `!setstate` | 3 | `<main state> <sub state>` | Sets the selected actor's main and sub state. |
| `!setvar` | 3 | `<name> <value> [player]` | Requests a character variable change on the named player, else the caller. |
| `!simulatekill` | 3 | `<battle npc actor class id>` | Sends a battle NPC class kill through active quest logic. |
| `!skiptutorial` | 3 | none | Ends the caller's starting-city tutorial as if it had been played through: completes the opener, grants the next main scenario quest and moves the caller to its private start area. |
| `!spawnactor` | 3 | `<actor class id>` | Spawns a known generic NPC or content actor at the caller. |
| `!spawnmob` | 3 | `<bnpc id>` | Spawns an ambient mob by bnpc id. |
| `!speed` | 2 | `<0-255\|reset>` | Sets your movement speed from 0 to 255. |
| `!togglegm` | 1 | `[player]` | Toggles the GM nameplate badge for the named player, else the selected player, else the caller. |
| `!tp` | 3 | `<amount> [player]` | Sets the caller's, selected player's, or named player's tactical points. |
| `!trust` | 3 | `spawn <account> \| <name> \| <class> \| <level> [\| <job>] \| list \| clear` | Summons a client-less trust built from a saved character, lists the caller's trusts, or dismisses them all. |
| `!weather` | 3 | `<weather id or name>` | Sets weather by FFXIV 1.x weather id or canonical name. |
| `!zone` | 2 | `<zone id or name> [x y z] \| to:<shortcut> \| locations` | Teleports to a zone, an explicit position, or a named shortcut. See Travel. |

## Travel

`!zone <zone id or name> [x y z]` uses the zone's database entrance when no
coordinates are supplied, falling back to zero if no entrance is registered.
An explicit move inside the current zone preserves facing and can run in a
duty. Other zone changes require leaving the duty first.

A name needs no quotes. The rest of the line is the name unless it ends in
three finite numbers, which are the position. `!zone Central Shroud 1 2 3` and
`!zone "Central Shroud" 1 2 3` give the same result. A line that ends in one or
two numbers and is not a known name is refused as an incomplete position.

`!zone to:<shortcut>` uses a named destination from
`scripts/data/teleports.lua`, which defines the available IDs. `!zone locations`
lists the destination names alphabetically. Names are case-insensitive.
Shortcuts keep their authored rotation and use a zone transition even inside
the current zone. They cannot be combined with explicit coordinates or used inside a duty. All forms require
GM permission 2.

## Command messages

Each script under `commands/gm/` opens with `func:` and `desc:` header lines.
Malformed arguments report a sentence that names the value, then a `Usage:`
line, both on the error channel with the `[command] ` sender prefix. Refusals
of well-formed input, such as an unknown zone shortcut, send only the sentence:

```text
[addcurrency] Unknown currency "fire_cristal".
[addcurrency] Usage: !addcurrency <currency id or name> <amount>
```

Dispatch uses the same shape for a name it does not know, a command above
the caller's GM level, and a script error:

```text
[fly] Unknown command.
[zone] You do not have permission to use this command.
[zone] Command failed: <error>
```

Commands send these through `bahamut.gmCommands`. `usageReporter(command, params)`
returns the reporting function for one command. `error` sends a refusal without
a usage line, and `info` sends success text on the system channel.

## Input names

The GM parser keeps `i` integer, `d` number, `s` string, and `b` raw-line inputs.
A leading `r` takes the rest of the line as one string. A leading quoted name or
one complete auto-translate selection stands alone, and any text after it
becomes the next argument. A selection reaches Lua as a `{ category, key }`
table. `!zone` declares `rs`.
The `q` string specifier opts a command into quoted-name parsing and strict
argument counts. Missing and invalid supplied arguments remain distinct.
Dispatch refuses a selection in any other position before Lua runs. It also
refuses any other control in quoted-name arguments. These refusals use the
`[command] ` sender and never echo control bytes. Commands without `q` or `r`
receive controls unchanged. The `audit_gm` row and the dispatch log escape control bytes and
malformed UTF-8 as `\xNN`.

`!zone` accepts numeric IDs and display names with spaces, underscores, or
quotes. Names match by `bahamut.nameKey`, which also drops apostrophes. A name
shared by several zones is refused with its sorted IDs, as in
`Zone "Gridania" matches IDs 155, 206. Use an ID.`
The one named alias is Limsa Lominsa, which selects zone 133.
`bahamut.nameKey(name)` returns the native lookup key: apostrophes dropped,
runs of spaces and underscores read as one separator, ends trimmed, uppercase.
`getWorldManager():getZoneIdByName(name)` returns the zone ID, 0 for an unknown
name, or nil and the sorted candidate IDs for a shared name.
`getPCInWorld(name)` matches a player name exactly, then by `bahamut.nameKey`
when one player matches. String arguments to `hasQuest` and `getQuest` match a
quest actor name exactly.
`!additem` accepts exact catalog names or IDs, with omitted quantity 1 and
quality 0. It retains normal-item, stack, permission, and inventory checks, and
refuses items whose client name row is the `[en]` placeholder.
`!setjob` does not teach job actions, which come from job quests or `!addactions`.
`!addactions` requires GM permission 3 and grants all 35 job actions.
An optional job name, abbreviation, or ID limits the grant to that job's five
actions. Base classes and unknown jobs are refused. The command reads command
rewards from loaded job quest definitions without completing the quests,
skips learned actions, and reports granted and already known counts.
`!addcurrency` and `!delcurrency` accept the same names or IDs, restricted to
the `Money/` category. Both resolve through `bahamut.itemLookup.resolveInCategory`,
which refuses an out-of-category item and lists only in-category candidate IDs
for an ambiguous name.
`!zone` also accepts an auto-translate place selection, category 20.
`bahamut.autoTranslate.placeZone` maps its place key to a zone. A key shared by
several zones is refused with the candidate zone IDs. Place 1051 selects zone
133 as a calibration choice that matches the typed Limsa Lominsa alias. Other
GM commands refuse selections. The
[chat text contract](../protocol/chat-text.md#gm-place-selections) owns the
evidence and its conditions.

`!speed <0-255>` sets an absolute movement override. Zero stops movement.
`!speed reset` restores the underlying normal or mounted profile. The override
is separate from that profile and does not change its configured bands.

`!resetrecast [player]` requires GM permission 3 and clears every saved recast
of the caller or of a named player on this map process. It does not touch status
effects. A cast in progress re-arms its own recast when it resolves. The native
owner saves first, then clears the memory and client state, and confirms with a
system line. A name not on this map process is refused.

`!reloadquest <quest>` and `!reloadcontent <catalog-key>` require GM permission 4.
A quest is an id, registry name or actor name, as for `!quest`. Its source is the
`scripts/quests` file that defined it. A failed reload unregisters the quest, so a
retry after fixing the file reloads the path of the last attempt. A catalog key is an
`!instance` entry or a `!raid` key, `ifrit_normal` included. It reloads that
content's `scripts/instances/quests` file and drops the loaded `require`d helpers in
that file's folder first, so the fight beside it loads again. For a raid it then
reloads its `scripts/directors` file, unless a quest file registers the director, as
for `ifrit_normal` and `garuda_normal`: an info line names that file and
`!reloadquest` reloads it. A tutorial entry's quest director belongs to a quest file
and is not reloaded. Modules outside that folder keep their loaded copy until they
are reloaded or the process restarts. Both commands go through `player:reloadScript`,
which GM commands alone may call. The explicit reload accepts a Lua file directly in
`scripts/globals`, or at any depth under `scripts/quests`, `scripts/instances` and
`scripts/directors`, with no link or junction at any level below that folder.
`player:reloadGlobal` reaches only a file directly in `scripts/globals`.

A reload covers the map process that ran the command and no other. It cancels every
parked event script on that process, so both commands are refused while any content
run is active there, naming the run, and nothing reloads. A failed reload says
`<path> did not reload on this map process` and why. A quest file that failed to
load leaves its quest unregistered until a good reload. A success names the file and
repeats that the reload covers this map process only. A map process clears its
resolved-hook cache on every reload, with or without the file watcher.

## Ifrit fight commands

`!ifrit` steers a running Ifrit fight and requires GM permission 3.
`pull` pulls Ifrit onto the caller. `damage <percent>` sets the damage he takes
up, from 0 to 100000. `hp <permille>` sets his HP from 1 to 1000. `move <name>`
makes him use that move next. Each queues for the next fight tick.

The infernal nail verbs work before the pull. `nails` raises the nails.
`nailsink <seconds|hold> [reverse]` sends their sunk pose and kills them after
that many seconds, or never with `hold`. `reverse` sends the no-op result
before the state. `nailreset` stands them up again. `nailmode <mode> [quiet]`
sets their 0x0144 sub-stat mode, and `quiet` leaves out the no-op result that
applies it. `nailtiming <fade s> <remove s>` sets when later nails fade after
their death and how long after the fade they go. With no arguments it restores
retail timing, 5 s and 3 s.

## Quest command

`!quest` requires GM permission 3 and acts on the calling player, except that
`get` and `set` take an optional `[player]`. A `<quest>`
is a numeric id or a name. Names resolve through
`bahamut.gmCommands.resolveQuest`, so `Sundered_Skies` and `sundered skies`
both work. Replies name the quest with its id, as in `Sundered Skies (110005)`.

- `!quest <quest>` reports the quest as active, completed or available.
- `!quest add <quest>`, `!quest complete <quest>` and `!quest remove <quest>`
  add the quest to the journal, complete it, and abandon it. `complete` and
  `remove` refuse a quest that is not in the journal.
- `!quest get <quest> <field> [player]` reads a held quest. `<quest>` is an id
  or a name without spaces. `<field>` is `phase`, `flag0` to `flag31` or
  `counter0` to `counter3`. `flag<n>` reads the quest's journal bits, not
  script-named flags. The rest of the line after the field names another
  player on this map process. One that is not here is refused.
- `!quest set <quest> <field> <value> [player]` requests a `flag<n>` (0 or 1) or
  `counter<n>` (0 to 65535) change on a held quest, the named player's when
  given. A write with no player acts on the caller, never on a selected target.
  `phase` is refused for every target. Use `!quest reset`. The quest's
  completion check runs after the write, so a flag or counter can raise the
  quest's completion attention, as play does.

`!quest reset <quest> [phase]` returns one quest to a clean state.
An active quest goes through the abandon path, which deletes its journal row
and clears the ENpc overlays it had on screen. A completed quest loses its
completion row through `player:removeCompletedQuest(questId)`. Both then clear
every CharVar under `Quest[<id>]` (Prog, Flags, Counter0..3, milestones) and
the `!instance` temporary-quest marker. With a phase, the quest is re-added and
moved to that phase through the same immediate transition `!instance` uses.
Phases above 0 need the quest's script. An active quest given a phase above 0
is cleared in place (`Quest:clearQuestData`) instead of abandoned, because a
quest abandoned and re-added in one command keeps its old handle and the
transition would be dropped. `!quest reset all` resets every quest
the caller holds or has completed (scripted quests plus the completion
bitfield range 110001-112048).

`!quest reset msq [gridania | limsa | uldah]` defaults to the caller's starting
city. It resets that city's four main scenario quests and the shared chain
(110013-110019), re-adds the city's opener at phase 0, and moves the caller to
the opener's start position in its zone, leaving any private area. The next
login there replays the opening (`bahamut.tutorial.onLogin`). It refuses
inside a duty.

`!skiptutorial` (GM permission 3) leaves the caller as if the starting city's
tutorial had been played to the end. It refuses when the opener (Shapeless
Melody, Sundered Skies or Flowers for All, from `bahamut.starterProfile`) is
already completed or is not in the journal, and inside any duty other than the
opener's tutorial content area. It completes the opener and adds the next quest
(unless it is already held or completed) as `Quest:beginNextQuest` does,
sends the same two instance notices, and moves the caller into that quest's
private area at the position and `warpIndex` the opener's `quest.nextQuest`
declares, skipping only the start cutscene. It also ends the
event in flight and clears what the opening sets: the opener's CharVars and
flags, the `MINIMUM_HP_LOCK` and `MINIMUM_TP_LOCK` mods, the tutorial widgets,
the `OpeningDirector` and its login director, the tutorial content area, and the
`!instance` temporary-quest marker when it names this opener. The home point is left as the login hook set
it, and the next login does not replay the opening.

## Testing commands

A result line that starts with `Requested` means the command handed the change
to the world or to a queued native action and nothing has confirmed it yet. The
owner can still refuse it. Lines that report a value read it back from the
handle.

Variables. A player argument names a player on this map process, spaces
allowed. One that is not on it is refused with `<name> is not on this map
process.` Writes with no player act on the caller, never on a selected target.
- `!getvar <name> [player]` (permission 1) prints a character variable of the
  named player, else the selected player, else the caller.
- `!setvar <name> <value> [player]` (3) requests a character variable change.
  The value is a whole number within 32-bit signed range; 0 removes the
  variable. Names starting `Quest[` are refused for every target: quest
  progress does not change through it.
- `!setlocalvar <name> <value> [player]` (3) requests a local variable change.
  The value is a whole number from 0 to 4294967295.
- `!checklocalvar <name> [player]` (1) reads one local variable.
  `!getlocalvars [actor]` (1) lists all of them, one `name = value` line each,
  for the named player, else the selected target, else the caller. A selected
  target that is not a player is refused with `<name> has no local variables to
  list.` The command does not fall back to the caller.
- `!geteffects [actor]` (1) lists status effects with the same target rule: one
  line each with storage ID, normalized ID, tier, magnitude, seconds remaining,
  seconds to the next tick and source actor. A selected player or monster
  shows its live effects.
- `!quest get` and `!quest set` read and change a held quest's variables. See
  the quest command above.

Party and movement.
- `!party invite <player> | join <leader> | kick <player> | leader <player> |
  leave | disband` (3) sends the matching request to the world as the caller,
  as the party menu does. The world validates and answers it.
- `!bring <player>` (4) requests a move of a connected player to the caller.
  It refuses yourself, either side being in a duty or private area, and either
  side not ready for a position change.
- `!party form <leader> | <member> | <member>...` needs GM level 4, while the
  other party verbs need 3. It requests an invite to each member and nothing
  more. The request is always sent as the caller, so the leader must be the
  caller. Each member must still accept, and may be on any map process.

`!trust` acts as the caller. `spawn` takes pipe-separated fields because a
character name holds spaces: the account username, the character name, a base
class 1 to 255, a level 1 to 50 and an optional job. It sends the same request
as `player:spawnTrust`, so the map still refuses it when the caller is not
ready or is in a party of other players. `list` prints the actor ids from
`player:getTrusts()` and `clear` requests every dismissal.

Party commands act on a roster read with `player:getPartyRoster()`, which is
nil in a content-only party. A player alone holds a one-member party. A member
on another map process shows by actor id only, and these commands report it as
`0x<id> is not on this map process.` without acting on it. Each command reports one line per member and ends with a count.
Every command takes an optional leader name and otherwise uses the caller's
party. A player alone in a party counts as having none. A member is not ready
for a move while zoning in, with updates locked or with a medicine save pending.
- `!bringparty [leader]` (4) requests a move of each member to the caller.
  It refuses the whole command while the caller is in a duty or private area or
  not ready, and refuses a member in a duty or private area or not ready.
- `!sendparty <leader> | <player|zone|to:shortcut>` (4) requests a move of each
  member. The destination is a `to:` shortcut as `!zone` reads it, else a player
  on this map process, else a zone number or name. A destination player in a
  duty or private area refuses the whole command. Members are refused as for
  `!bringparty`.
- `!partystate <hp|mp|tp|effect|deleffect|raise> <values> [leader]` (4) requests
  one state change for each member. The whole request is validated before any
  member changes, with the bounds of `!hp`, `!mp`, `!tp`, `!addeffect` and
  `!deleffect`, and `hp`, `mp` and `tp` stop at 4294967295. A dead member is
  refused for `hp`, `mp` and `tp`, and a living member for `raise`. A member
  holding 20 status effects, the wire limit, is refused an `effect` it does not
  already hold.

Content status.
- `!checkinstance [player]` (1) reports the caller's content group, private
  area, zone, content area run, director, and player and mob counts. With a
  player on this map process it reports that player's content group, private
  area, zone and director only.
- `!instance status` and `!raid list` / `!raid status` report the caller's
  private area and outcomes, the keys `!raid` accepts, and the caller's content
  state with party entrants or the refusal.
- `!director status [path]` (1) reports a director's actor id, run id and
  guildleve id, by script path or the caller's content director.
- `!director signal <name>` (verb needs GM level 4) sends a signal the caller's
  content declares and nothing else. A content declares it through
  `bahamut.gmCommands.contentSignals`: an instance row in
  `bahamut.instance.outcomes` declares `win` as its `winSignal`, and a
  `bahamut.instanceRaid.defs` raid declares `win` as the owner's own serial clear
  signal, the one its notice event waits on. Other content answers that it has no
  test surface, and an undeclared name lists the declared ones. The signal
  resumes the caller's own parked wait, so only the run's owner may send it.
  There is no `!director set`: no content declares a settable field.
- `!instance reset` and `!raid reset` (verb needs GM level 4) abort the caller's
  own run through the content's abort path (`zone:contentFailed()`), which runs
  its `onAbort` and never its finish or quest-completion hooks. `!instance reset`
  needs a `bahamut.instance.outcomes` row with `canFail`. `!raid reset` needs a
  raid, a `bahamut.instanceRaid.defs` row or the Lesser Ifrit route. Both are
  owner only: `player:ownsContentArea()` refuses a party participant, who owns
  no area, and an owner whose first unfinished area is not the one it stands in.
  The reply says `Requested`.
- `!guildleve list [regional|local]` and `!guildleve status` (1) list the loaded
  guildleve ids by category and report the caller's active regional guildleve.
  `accept <id>`, `start <id> [difficulty]` (3) and `reset <id>` (4) run a
  regional guildleve without the aetheryte camp, publisher or offer. The verb's
  level is checked after the command's permission, and local ids are refused.
  `accept` is the publisher's own acceptance: it charges one allowance, is a
  Retry on a finished entry, and refuses at no allowance, a full journal or a
  running attempt. `start` runs the camp's Director flow at difficulty 1 to 5
  (default 1). The marker zone, level and class checks still apply, it refuses
  while the caller is in other content, and it grants nothing. `reset` abandons the caller's running attempt as the
  aetheryte menu does and then restores the one allowance that attempt spent,
  up to the cap. It is not a way to refund an unstarted attempt, which has no
  abandon path and is refused, and it refuses a run with party participants,
  whose own paid attempts it would fail. The abandon and the restore are separate steps:
  a failed abandon restores nothing, and the attempt history stays as the
  abandon wrote it.
- `!behest status`, `signup`, `start` and `reset` (1, 3, 3 and 4) drive a Behest without the
  warden dialog. The verb's level is checked after the command's permission. They act on the caller's registered site, else the nearest
  warden in the caller's zone within 50 yalms. Reach, zone, window, roster,
  level, KO, class and cooldown checks are the warden's own. `status` reports
  the phase, cycle, seconds left, roster out of 32, and whether the caller is
  registered, in cooldown or eligible. `signup` keeps the entry and early
  sign-up windows: it opens no closed cycle, starts the 25-minute cooldown as
  the warden does, and names the reason it refuses. `start` starts the caller's
  registered Behest during entry as the schedule would, restoring the
  participants' cooldowns when the start fails.
  `reset` closes the site and tears down its encounter, and is refused while any
  other player is registered. It clears no cooldown, no schedule and no reward.
  Recruitment opens again with the next cycle.
