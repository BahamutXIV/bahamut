# Crafting, gathering, and fishing

These activities use client command events for presentation and server-owned
catalogs and transactions for results. Their formulas and catalog values are
server tuning, not a claim about retail probabilities or locations.

## Crafting

[`CraftCommand.lua`](../../scripts/commands/client/CraftCommand.lua) drives the
recipe and synthesis widgets. The recipe resolver supplies class and rank
requirements, ingredients, results, and recent or awarded recipe lists.
Selected ingredient stacks retain their exact server item identities through
the result transaction. A successful craft debits those stacks and adds the
result in one persisted inventory batch. Cancellation and failed synthesis do
not consume ingredients. Dyeing uses the selected item identity and preserves
its modifiers.
The `worldMaster` row 40111 result line for synthesis and dyeing uses log type
70, the player's synthesis type.

CALIBRATION: a recipe uses its exact rank where the Gamer Escape tables give a
single rank for the same class inside the ten-rank band of the recipe, and the
first rank of the band otherwise. The source is
`xivl-captures:studies/gamerescape-tables/derived/items.csv`. The quest recipes
keep their own ranks.

CALIBRATION: a declined confirm sends the recipe list again. A list the client
had shown reopens, and backing out of it returns to the start widget. The client
shows no list for a single candidate with nothing preselected, or when a
candidate is the recipe preselected from an earlier recent or awarded pick, and
then a declined confirm returns to the start widget. Each recent or awarded list
request is answered, also with an empty list.
CALIBRATION: a successful synthesis is what teaches a recipe, so the awarded list
holds only recipes the character has made and is otherwise empty. A local
levequest synthesis teaches nothing and records no recent recipe.

Crafting facilities are offered by the relevant populace actors through
[`crafting.lua`](../../scripts/globals/crafting.lua).
The facility purchase validates its provider and tier, then saves the gil debit
and synthesis-support replacement in one transaction. Repurchase, upgrade,
and downgrade replace the one support status and restart its duration. A
failed or stale debit leaves both live state and client output unchanged. Recent and
awarded recipe lists last for the current server process.
The [local publisher flow](../scripting/guildleves.md#local-publisher-menus)
offers commissions for the validated crafting classes. An in-process zone transfer, or a new command
that replaces a parked craft, first closes any issued local synthesis receipt.
A failed close refuses the transfer or new command and retains synthesis
reload. Closing an issued receipt does not refund its attempt or debit crafting
materials.

An issued local Guildleve craft token supplies the selected recipe's materials
and crystals outside inventory. Requested Items can offer its owned variant's
recipes without inventory material matches. Only explicitly selected owned HQ
replacements are claimed and debited, once, in the successful result transaction.
An owned NQ material placed in a supplied slot counts as supplied and is not debited.
Paid Retry preserves the variant and resets attempts, so the next local craft
again needs no inventory materials or crystals. There is no supply grant or
leftover inventory state.

A successful local synthesis pays class EXP by the ordinary synthesis formula,
with the same rested and crafters' manual bonuses, in the save that records the
result. The EXP lines precede the appraisal and progress messages. When the
server cannot award EXP at that moment, the craft still earns its objective
credit and pays no EXP.

## Materia melding

The player's own meld command puts a materia into the first materia slot of a
piece of equipment. The client contract is
`xivl-client-scripts:docs/materia-meld-client-contract.md`. No client callsite
binds the command to a confirm callback, so the server's use of
`askJoinMateria` and `askJoinResult` is an inference. The second creation value
of the result's equipment item is passed as 1, the value the client uses for
the materia item.

The server admits a meld on the client's own requirements
(`xivl-client-scripts:docs/materia-meld-fit-and-fee.md`): unequipped equipment
with bind permission, a materia that fits it and is not above its item level,
the equipment's crafting class and level, and the materia's catalyst. Listed
stacks are refused.

The first meld always succeeds and charges no gil. It consumes one materia and
one catalyst in the same save that attaches the materia. The guaranteed success
and the consumed catalyst come from the client's materia book text
(`xivl-client-data:derived/materia_book.csv` rows 40 and 48). CALIBRATION: one catalyst is
consumed, and no melder item is required.

CALIBRATION: the stored grade is four times the materia item's tier plus its
quality less one.

A second materia is refused with `worldMaster` row 40238. The success rate
query and melding another player's equipment are not served.

## Self repair

The Repair command on a bag item restores it when the active class and level
meet the item's repair requirement and the bag holds the repair material. A
refusal sends one `worldMaster` row and changes nothing:

| Refusal | Row |
| --- | --- |
| The item data does not mark the item repairable | 40213, INFERRED |
| The active class is not the item's repair class | 40223, INFERRED |
| The class level is below the item's repair level | 40212, CALIBRATION |
| The item is at full condition | 40214, INFERRED |
| The bag holds too little normal quality repair material | 40241 |

The stock client disables the command for a wrong class. The rows
follow `xivl-client-scripts:docs/item-repair-eligibility-contract.md`, canRepair
and Self repair from the bag.

## NPC repair

An item repairer restores any damaged item that the item data marks repairable,
at every item level and quality, when it is equipped in one of the menu's 13
equipment categories. Items without a repair material in the item data are not
offered.

Choosing an equipped item that the item data does not mark repairable makes the
repairer say `worldMaster` row 40213, "That item cannot be repaired.", in the
talk window before the talk ends. Repair-all says it once when no item is
eligible and at least one such item has lost durability. Choosing a repairable
item at full condition says `worldMaster` row 40214, "That item is not in need
of repairs." An empty slot adds no line. The repairer's own text bank has
no row for this refusal. The client's
`NpcBaseClass.say` takes the text owner and row
(`xivl-client-scripts:docs/passivegl-craft-columns.md`, Supplied dialogue
consumer). Speaking a `worldMaster` row from an NPC is a server composition with
no retail capture.

The menu shows the condition of all 13 categories over three pages, including
equipped items that are not offered for repair. An empty category reads Empty,
following `xivl-client-data:docs/repair-menu-text-contract.md`. The percentage
is current over maximum durability, rounded down and capped at 100, and an item
with no durability reads 100 (both CALIBRATION).

The price is `ceil(level^2 / 10)` gil, at least 1, where `level` is the item's
equipment level. Quality and missing condition do not change it. The formula is
CALIBRATION. The six retail prompts in
`xivl-captures:studies/retail-repair-contract/` each quote 1 gil at item levels
15 to 30 and give no scaling rule, so the formula charges more than retail did
on those specimens.

| Item level | 1 | 10 | 15 | 20 | 30 | 40 | 50 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Gil | 1 | 10 | 23 | 40 | 90 | 160 | 250 |

The menu's repair-all answer asks one question that quotes the summed price of
every eligible equipped item and the gil held. Accepting it restores all of them
and charges that sum in one save, so either every item is repaired or none is.
Nothing is asked when no item is eligible, and repair-all is refused before the
question when the gil held is less than the sum. The question is a server
composition from the repairer's client text, with the answers in
`xivl-client-data:docs/repair-menu-text-contract.md`, rows 13 and 14. No retail
capture shows a repair-all confirmation. The up-front refusal is a server choice,
and the repair-all reading of the six retail prompts is an inference.

A saved repair sends `worldMaster` row 40125 for each restored item, with the
item, its quality and the percent of condition restored. Repair-all sends the
rows in menu order. CALIBRATION: the restored percent is 100 less the prior
condition rounded down, matching the menu. One row per item on repair-all is an
inference from single-item repairs. A refused or unconfirmed repair sends no
row.

## Gathering

[`gathering.yaml`](../../data/gathering.yaml) defines node positions,
classes, commands, grades, visibility flags, land reward pools and items.
Startup validates these definitions and the selected node policy once.
The official manual places the Miner's Crystallized Matter in Treespeak and the
Botanist's Decayed Matter in Humblehearth
(`xivl-captures:studies/lodestone-manual/derived/tables/materia-catalysts.csv`).
The node positions in those two areas are CALIBRATION.
Normal gathering nodes use a connected-session selection for each player and
zone. Startup policy in `data/gathering.yaml` caps each place, grade,
class and type group and applies spacing across all selected normal groups.
Stable fair rounds select existing point IDs. Spawn, surveys and node admission
share that membership. Class changes and zone returns retain the selection.
Private-area objective actors keep their director ownership. Depletion retains
the existing terminal closure path.
Startup assigns each usable point a zone actor ID and keeps its catalog point
ID separate. A place command must refer to that actor. The server checks its
zone, distance, class, rank, command, and pool before starting a session.

[`PlaceDrivenCommand.lua`](../../scripts/commands/client/PlaceDrivenCommand.lua)
hands the point to the ready command. The MiningPoint actor's normal click
uses this same validated handoff. Proximity notifications do not start a session. [`DummyCommand.lua`](../../scripts/commands/client/DummyCommand.lua)
runs Mine and Log widgets and the one-swing Quarry and Harvest paths. A
session advances with a one-use step token. The server selects the item and
quantity, checks inventory, and persists the reward before reporting success.
Hidden and Truth points are streamed according to the player's active Truth
status. Exhausted nodes are depleted for that player during the session.
An item gathered from a revealed Truth point is always high quality. A leve's private copy of one rolls quality normally.

### Quarry and Harvest attempts

A Quarry or Harvest point gives a player 6 attempts. Each command spends one,
and the point is depleted when none are left. The count is kept for that player
while connected. A harvest capture shows 5 attempts left and then 4 on one
point (`xivl-captures:derived/payload_samples.json`, samples.s2c 0x0167), so a
start of 6 is an inference. CALIBRATION: a miss spends an attempt, and a yield
that cannot be saved does not. A leve's private point gives one attempt.

After a swing that leaves attempts, `worldMaster` row 40345 sends the count with
log type 32. The same captures show it for Harvest. Using it for Quarry is an
inference. No line is sent for a count of zero.

### Mainhand strike presentation

An accepted Log or Mine swing sends a single targeted `CommandResultX01`
(0x0139). It addresses the node validated by the server. A miss still consumes
a swing; a rejected step or failed award save must not play another impact.
The separate generic motion is not needed. Do not mirror the result to a peer
who may not have the same personal node.

The [observed Logging rows](https://github.com/XIVLegacy/xivl-captures/blob/da54bfcf069cfa9166a20ccccd7483869a19451a/studies/battle-result-backfit/derived/battle-result-rows.csv#L41-L46)
show three mainhand motions and wood impacts. Bahamut rotates those motions and
uses the observed wood effect 0x680000CB. The 1.23b [hit dispatcher](https://github.com/XIVLegacy/xivl-decomp/blob/83432830ec5e42961ba875f8ef2c5ed417107a93/docs/actor/hit-damage-schedulers.md)
routes effect family 13 using material bits 7 through 10. Mining changes wood
(material 1) to stone (material 0), giving 0x6800004B. This selects the stock
stone impact; the exact effect variant a retail Mine command used is unknown.
The wire regression covers the result header and target. It cannot verify
audible feedback or contact timing in a running client.

### Offhand strike and node lifetime

Quarry and Harvest use the same targeted result as a mainhand swing, but
their action already includes the tool draw, contact and stow. Forcing the
primary gathering stance (state 50) can show a pickaxe or hatchet instead.
The two [retained Harvest results](https://github.com/XIVLegacy/xivl-captures/blob/da54bfcf069cfa9166a20ccccd7483869a19451a/studies/battle-result-backfit/derived/battle-result-rows.csv#L52-L55)
use 0x04FA1FAC. Neither observed attempt sends a separate stance, animation
or equipment appearance change. Both finish about 7.3 to 7.7 seconds after
the strike. That interval is an observation, not a universal retail timeout.

Quarry uses 0x04FA0FA2: the stock sledgehammer action (bank 4000) paired with
the stone effect (4002). Harvest uses banks 4001 and 4012. Their [bank routing](https://github.com/XIVLegacy/xivl-decomp/blob/83432830ec5e42961ba875f8ef2c5ed417107a93/docs/actor/animation-bank-routing.md)
and [clip timing](https://github.com/XIVLegacy/xivl-decomp/blob/83432830ec5e42961ba875f8ef2c5ed417107a93/docs/resource/cut-scheduler-clip-timing.md)
support the pairing, but no retail Quarry packet confirms this variant. Both
stock stow motions begin at tick 2,200,000 (7 1/3 seconds). The event waits
until then only for an accepted attempt. The last use spends the point
immediately but keeps the target visible through contact; spending a Truth
point does not spawn an ordinary replacement. Interrupting that event
clears its own timer without cancelling a separate duty wait.

In a 1.23b client, equip visibly different mainhand and offhand tools. Repeat
each command on an ordinary and a revealed point, through the final attempt:
check the tool shown, sound at contact, one stow and when the target vanishes.
Server tests cannot confirm any of those audiovisual observations.

### Obtain lines

A Logging or Harvest yield sends `worldMaster` row 40302 or 40303 with log type
72 and then row 25049 with log type 32
(`xivl-captures:derived/payload_samples.json`, samples.s2c 0x0169 and 0x0168).
The first row takes the player, the item and one integer. Sending the item
quality as that integer is an inference from the samples. A Ward bonus shard
adds no line. CALIBRATION: Mining uses row 40302 and Quarry uses row 40303, as
neither has a captured row. Mine and Log also show HarvestJudge row 25 on the
gauge.

### Mining and logging gauges

Mine and Log read two client values. An aim ask returns the slider, 0 to 100,
and each strike ask returns a fresh gauge: power for mining, angle for logging.
The client input flow is documented in
`xivl-client-scripts:docs/mining-felling-input-flow-contract.md`. It does not
say how a server combines the two values. The server reads power as 0 to 100
and angle as a whole number from -46 to 45, the range the client's rounding of
a -45 to 45 degree sweep produces.

A mining swing is one aim and one strike. A logging swing is one aim and every
strike after it until a strike yields an item or the node session ends. The
node bar and the strike count are the same for both.

CALIBRATION: each logging swing has a hidden target angle, a whole number from
-45 to 45 with every value equally likely. It is rolled at the first strike and
never sent to the client.

CALIBRATION: every strike scores two percentages and scales the main-hand
success chance by their sum.

- Aim accuracy is 100 minus the distance from the aim value to the nearest sweet
  spot among the pool rows the character can draw. Sweet spot `s` sits at aim
  value `50 + 10s`. A pool without sweet spots gives 100.
- The strike gauge score runs from 0 to 100. Mining uses the power as read.
  Logging scores 100 within 5 degrees of the target, falls linearly from there,
  and scores 0 from 45 degrees away.

```
chance = min(1, main-hand chance x (aim accuracy + gauge score)
                / (mean aim accuracy + mean gauge score))
```

Average play is the expected score when the aim value, the gauge reading and the
logging target are spread evenly over their ranges. Mean gauge score is 50 for
mining. For logging it is the average over every target and reading, which is
190825/4186 or about 45.59. Mean aim accuracy is the average over aim values 0
to 100, taken from the sweet spots of the same pool rows. It is 75 for one sweet
spot at aim value 50, 50 for one at either end, and 100 for a pool without sweet
spots. A strike whose two scores add up to the expected sum keeps the main-hand
chance. A better strike raises it, up to certainty, and a worse strike lowers
it. Because of that limit, the mean chance over all inputs can fall below the
main-hand chance when the latter is high.

A logging strike that yields nothing and leaves the node standing shows one line
from the client's `harvestJudge` text. CALIBRATION: the first row that applies
is used.

| Strike | Row | Client text |
| --- | ---: | --- |
| No reading | 42 | You feel nothing promising. |
| Within 5 degrees | 47 | You are close to something but cannot yet make the final cut. |
| Within 15 degrees | 45 | You feel something promising. |
| Nearer than the swing's last reading | 44 | You are getting closer to the mark. |
| Farther than the swing's last reading | 43 | You are getting farther from the mark. |
| Otherwise | 42 | You feel nothing promising. |

A mining miss shows row 42. A missing mining reading counts as power 50. A
missing logging angle is a miss whatever the aim. The aim value still picks
which pool row a successful strike yields. Quarry and Harvest have no gauges
and are unaffected.

## Fishing

[`fishing.yaml`](../../data/fishing.yaml) defines areas, rod and spear
pools, fish items and bait rules. Startup validates all four sections and
publishes one immutable native catalog. Rod fishing starts from a free
cast and selects the nearest usable area in the player's current zone. The
server has no water geometry or area radius check, so cast-location acceptance still depends on
the client. Spearfishing starts from a bound catalog point actor.
[`FishingCommand.lua`](../../scripts/commands/client/FishingCommand.lua)
drives the depth, wait, jig, and spear inputs. The server owns bait selection,
catch rolls, inventory changes, and one-use session tokens. Every completed
spear attempt at an ordinary point, caught or missed, depletes it for that
player. A leve's private source is not retired by a miss. A
cancelled attempt keeps it. A miss grants no item or EXP. Each jig prices its
tolerance and damage from the character's current stats. Rod fishing areas
remain reusable.

Land pool items and fish pool items may name `requiredQuestId` and an optional
`minPhase`. Such a row joins the weighted pick only while the character holds
that quest at that phase or later, so class quest finds and catches reach only
their quest holders.

Gathering and fishing ability scripts use
[`gathering.lua`](../../scripts/globals/gathering.lua) for statuses and
catalog-backed survey hints. Server sessions end on cancellation, zone change,
or disconnect.

## Rested experience

Synthesis and gathering EXP, fishing included, draw the rested bonus as kill
EXP does. The bonus is half the activity's base EXP, limited by the rested
pool. The award and the bonus round down together, so a fraction left by the
award counts toward the bonus. The bonus is added to the award and spent from
the pool. Synthesis base EXP excludes the quality bonus, and gathering base EXP
excludes gathering EXP status bonuses. A level 50 class neither receives nor
spends it, and an award spends no more than the experience left to level 50
can use. Quest and levequest completion EXP and repair EXP do not draw it.

The EXP line's `(+N%)` adds the chain, link, food and gathering EXP status
percentages, plus 50 when the award drew rested EXP, on kills, synthesis and
gathering (`xivl-captures:studies/battle-result-backfit/derived/battle-result-rows.csv`).

The official Patch 1.21 notes announced a 50 percent rested increase for combat,
synthesis and gathering, none at level 50 and none for quest or levequest
completion EXP (`xivl-client-scripts:docs/rested-experience-client-contract.md`).
The official manual counts fishing as gathering
(`xivl-captures:studies/lodestone-manual/derived/file-inventory.csv`). The
rounding and the stacking with other bonuses are CALIBRATION.
