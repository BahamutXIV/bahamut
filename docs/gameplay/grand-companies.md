# Grand Companies

This page covers how a character enters a Grand Company, advances in rank and
talks to company officers.
Seal balance, cap admission and seal grants are in
[`globals/grand_company.lua`](../../scripts/globals/grand_company.lua).

## Progression

Recruit induction on second-quest acceptance stores rank 127 while allegiance
remains zero. Coupled quest acceptance publishes the full company snapshot to
the owner and zone peers. Login and peer spawns also include unaffiliated
recruit ranks.

`grand_company.cpp` owns paid promotion from rank 11 through rank 31. It saves
the selected company's seal debit with the rank or medal in one guarded
transaction.
Promotion never switches company.

Advancement from 17 to 21 and 27 to 31 takes the seals first and then requires a
duty. The seals buy a medal key item and the rank stays unchanged until the duty
quest grants it. Rank 27 also requires the company's United We Stand quest
before any seals are taken. A character who holds the medal is not charged
again.

The duty quests are not playable, so both steps refuse and take nothing. At rank
27 the officer says which quest is required. A duty quest must grant the new
rank before it is marked playable.

Lua obtains a native quote, presents the officer menu and submits the quoted
company and rank after confirmation. Native code revalidates the request,
publishes the inventory plan and full GC snapshot, then returns the saved
rank and balance for the [officer callbacks](../scripting/client-event-functions.md#grand-company-officer).
An uncertain save fences inventory writes until a locked read restores both
inventory and GC state. Reload does not replay success presentation.

## Seal shop

The server refuses a chocobo issuance while the Chocobo Whistle is held and a
barding while it is not, matching the rows the client disables
(`xivl-client-scripts:docs/npc-shop-transaction-contract.md`).

## Sanction officers

A sanction officer serves members of their own company from rank 27 (Chief
Sergeant). Members of other companies are turned away. Choosing sanction plays
the bestowal scene and applies status 223992. Cancelling ends the event
silently.

Sanction lasts 3 hours of real time, so logging out does not pause it, and it
is lost on KO
(`xivl-captures:docs/sanction-published-rules.md`, documented intent).
Bestowing it again restarts the 3 hours. The grant itself is CALIBRATION.
The officer and the Sanction scroll grant the same status, which turns on the
bonuses of [Sanction gear](equipment-parameter-projection.md#combat-stats-and-conditional-bonuses).

## Supply officers

A supply officer serves members of their own company. Confirming an item in
the delivery window takes it from the inventory and pays seals. The item
removal, the seal grant and the weekly count are saved in one transaction. The
client flow is described by
`xivl-client-scripts:docs/company-supply-delivery-flow.md`.

The following rules are CALIBRATION.

- Each item pays the unit price the delivery window shows. Items above normal
  quality show and pay 1.5 times the normal price, rounded up.
- A character delivers up to the requested quantity of each request per week.
  A larger hand-in takes only what remains.
- A hand-in whose seals would pass the rank's seal cap is refused and takes
  nothing.
- Counts reset at the weekly boundary, Tuesday 02:00 at the fixed offset set by
  [`main.WEEKLY_RESET_UTC_OFFSET_MINUTES`](../operations/configuration.md),
  which is 08:00 UTC by default.
- The closing status line shows the filled requests out of the listed requests.

Equipped items and items offered for trade or bazaar are refused. Expeditionary
turn-ins take nothing.

## Achievement officers

Storm Private Rhof, Serpent Private Larke and Flame Private Nonoku Noku each
serve one company. A player in another company, or in none, hears
`eventNoGC`. A member unlocks the category or claims a reward, and hears
`defTalk` when there is nothing to do. This company check is INFERRED. The
client methods are described by
`xivl-client-scripts:docs/populace-achievement-talk-contract.md`.
[Achievements](achievements.md) describes category unlocks and rewards.
