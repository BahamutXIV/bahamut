# Trust module

Seven named adventurers wait in the Limsa Lominsa, Gridania and Ul'dah guilds.
Talk to one to hire it as a client-less trust that follows and fights
beside you, up to seven at once. The module is optional and off by default.

## Enable it

1. List the module in the ignored `modules/init.local.txt`:

   ```text
   trust
   ```

2. Apply the module SQL to the database:

   ```text
   python tools/dbtool.py update --force
   ```

   `update` applies the base and module SQL to an existing database and
   refuses a database that already has tables unless `--force` is given. Add
   `--backup` to dump the database first. The SQL adds the disabled account
   `trust_personas` (status 0, password hash `!`) with one character per
   persona on every server, plus the recruiter actor classes and their 21
   placements. It is safe to apply again. An existing account with that name
   is adopted only when it carries those two markers. Otherwise the persona
   statements leave its characters alone and the personas are missing. A
   server where a player already has a persona's name skips that persona. A
   server added later gets its persona characters at the next `update`.

3. Restart the map service. It reads a listed module once at startup. The
   module captures its helper tables at load, so a change to a module Lua file
   takes effect after a restart, not a hot reload.

## Using it

Talk to a recruiter to hire the persona as its default class. Talk again to
move it to the next class in the cycle gladiator, pugilist, marauder, lancer,
archer, conjurer, thaumaturge. Talk lines go to the chat log as the persona's
`/say`. Nothing opens a client window.

| Persona | Default class | Cities |
|---|---|---|
| Aldric Ironhand | gladiator | all three |
| Brakka Stonejaw | marauder | all three |
| Ysolde Thornmere | conjurer | all three |
| R'zhanna Qoht | archer | all three |
| Fufuzoro Nazoro | thaumaturge | all three |
| Gaspard Nightveil | lancer | all three |
| Liesl Brannagh | pugilist | all three |

Rules:

- A companion fights at your current class level, kept to 1 through 50, and is
  refitted when your class or level changes.
- Companions allowed by your class level: 1 at level 5, 2 at 20, 3 at 25,
  4 at 30 and 7 at 50. When a lower level cannot carry them, the newest hires
  leave the party with a notice and stay stored. They come back when the level
  rises.
- A party of you, other players and companions holds 8. Only a solo player or
  a party leader hires.
- Hires are stored in the character variables `Trust_Hire1` to `Trust_Hire7`
  and return when you finish zoning in.
- Oust in the party list dismisses a companion and forgets the hire. Breaking
  up the party dismisses and forgets every companion. Leaving the party sends
  them away but keeps the hires.
- Companions fight as the class of the hire below level 30. A job, hired only
  with `!trust`, applies from class level 30, and its level 50 gear from 50.
  Archers and bards carry arrows.

## GM command

`!trust` is a module GM command (`commands/gm/trust.lua`).

| Form | Effect |
|---|---|
| `!trust` or `!trust list` | Shows your hires and the available personas. |
| `!trust hire <persona> [class]` | Hires a persona, by first or full name, as a class or job such as `GLA`, `ARC` or `PLD`. |
| `!trust class <persona> <class>` | Moves a hired persona to another class or job. |
| `!trust dismiss <persona>` or `all` | Dismisses one companion or every companion. |
| `!trust order <persona or all> <attack, heel, stay, guard or release>` | Gives an order. `attack` uses your target. `guard` takes an optional radius from 1 to 30, such as `!trust order aldric guard 10`. `release` clears the order and the guard. |
| `!trust party` | Hires six companions as jobs. Refused while any companion is here: run `!trust off` first, wait for them to leave, then run it. |
| `!trust off` | Dismisses every companion. |

The first group of verbs is available to every player. The GM verbs need GM
level 3 and refuse a lower caller with `<verb> needs GM level 3.`:

| Form | Effect |
|---|---|
| `!trust spawn <account> \| <name> \| <class> \| <level> [\| <job>]` | Summons a trust built from a saved character, outside the persona hires. The fields are pipe separated because a character name holds spaces: the account username, the character name, a base class 1 to 255, a level 1 to 50 and an optional job 0 to 255. It sends the request of `player:spawnTrust`, so the map refuses it while the caller is not ready, is in a party of other players or already holds 7 trusts. |
| `!trust ids` | Prints the actor ids from `player:getTrusts()`. |
| `!trust clear` | Requests every dismissal, hires and saved-character trusts alike, and keeps the stored hires. |

A core GM command named `trust` cannot exist: the map service fails to start
when a module command repeats a core command name.

## Configuration

`trust_config.lua` holds the module switches.

- `useClientAsk` (default `false`) makes recruiters use the client menus for
  the class choice and the dismissal prompt. The three client calls are not
  verified against a retail client: the text rows they name are not retained
  in the evidence, and a long server string in the talk call has crashed a
  client. With the switch off, which is the shipped state, talking hires or
  cycles the class and dismissal is Oust or `!trust dismiss`.

## Known limitations

- A spawn is a recorded action, so `spawnTrust` cannot return the new trust's
  id in the same dispatch. The module finds its trusts again by persona name on
  later dispatches, which is why a persona name must be unique among the
  characters of the account `trust_personas`.
- The recruiter placements have not been checked in game. Several Gridania and
  Ul'dah placements stand within 2.5 yalms of an existing NPC.
- Rebuilding the base tables with `tools/dbtool.py reseed actor_spawn_locations`
  or `refresh` drops the recruiter rows until the next `update`.
- Recruiters use actor class ids 1099201 to 1099207 and spawn ids 90001 to
  90021.

## Files

| File | Purpose |
|---|---|
| `init.lua` | Module entry: recruiter talk, the two player hooks and the party command overrides. |
| `trust_rules.lua` | Personas, classes and jobs, limits, talk lines and the hire encoding. |
| `trust_gear.lua` | Loadout and gear selection. |
| `trust_gear_data.lua` | Gear rows by persona, class or job, level and equip slot. |
| `trust_service.lua` | Hire, class change, dismiss, restore and the `!trust` verbs. |
| `trust_config.lua` | Module switches. |
| `commands/gm/trust.lua` | The `!trust` command. |
| `sql/trust_personas.sql` | Account, persona characters, appearance, class levels and parameters. |
| `sql/trust_recruiters.sql` | Recruiter actor classes, looks and placements. |
| `tests/` | The `trust_rules` test, which runs the rules, gear, service and command verbs in a bare Lua state. |

## Tests

`trust_rules` is registered while `trust` is listed in the manifest and runs
with the other CTest cases.
