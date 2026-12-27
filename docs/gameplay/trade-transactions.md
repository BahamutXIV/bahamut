# Trade transactions

Trading crosses two service boundaries. World owns the pending relation
between players. Map owns the active item-offer session.

## World relation

A trade request creates a relation group with two members. The group records the
host, guest, trade command, and projected work values. The request starts one
transaction on map for each player. The host is told the request was sent and
the guest is told who wants to trade.

A refused offer creates no relation and tells only the offering player why:

| Row | Cause |
| ---: | --- |
| 25042 | The target is out of range, in another area, offline, or on another map |
| 25043 | The target is the player |
| 25044 | The target is already in a trade relation |
| 25045 | The player is already in a trade relation |
| 25038 | Any other relation failure |

Map checks area and range because world holds no positions. World decides the
rest. The rows come from
`xivl-decomp:docs/script/player-trade-refusals-and-gates.md#worldmaster-rows`.
That the server sends them, and which row answers which cause, is INFERRED.

The guest accepts through `ConfirmTradeCommand`. The script ends the ask dialog
and waits before asking world to accept, because the dialog and the trade
widget share a client widget slot. The retained partner handle binds the request
to the original relation across that wait. World removes the client relation
roster, retains the accepted relation, sends
both players an empty offer package for each trader, and kicks the
`TradeExecuteCommand` event on both clients. Accepting does not fix either
offer. A matching terminal cancel removes the retained world relation and closes
both map transactions. Other offers cannot replace either participant's accepted
relation. Scope transfer clears both offers and acceptance, sends the original
relation's cancel before session confirmation, and performs no saved transfer.

World relation behavior lives under
[`src/world/group/`](../../src/world/group/). Group identifiers and work values
remain wire contracts.

## Map transaction

An active transaction records the other trader, acceptance state, and a trade
offering package. Each offered entry links back to its source package and slot.

Adding an entry records the selected item and quantity. Removing an entry
restores that source item to normal offering state. Clearing the transaction
does the same for every entry.

Offer changes are projected to both players inside inventory change framing.
The owner receives linked offering rows. The other trader receives the trade
slot and offered quantity.

Editing an offer clears acceptance through the trade command flow. Finishing
the transaction clears the offering package, acceptance state, and peer link.

Map tells each trader once that a trade ended without a transfer. A player who
cancels the tray, withdraws the invitation, or declines it reads row 25041 and
the other trader reads row 25040. When distance, an area change, a KO, or a
session end closes the trade, both read row 25040. World sends no cancel text,
because it receives the same terminal cancel after a completed trade. Which
trader reads which row is INFERRED from the same evidence page.

The map state lives in
[`map_runtime_trade.cpp`](../../src/map/map_runtime_trade.cpp), together with the
offering cache rules. The inventory packet helpers live under
[`src/map/inventory/`](../../src/map/inventory/).

## Command event

The static `TradeExecuteCommand` actor selects
[`TradeExecuteCommand.lua`](../../scripts/commands/client/TradeExecuteCommand.lua).
The script opens the tray and handles add, remove, clear, accept, edit, and
finish operations.

Lua item references use the event parameter decoder. The coroutine bridge
resumes the active command with tray data and returns the script response to
the client.

The trade command starts as a type 0 `commandContent` kick, the same context a
client-started command uses. Each trader's coroutine polls the tray because the
client never pushes a widget operation. The script replies `targetfix` or
`reedit` only when the partner's acceptance changes, and it closes the tray
before leaving on cancel or when the partner's transaction ends.

`player:addTradeItem` returns whether the item can be offered. The script
answers `set` when it can and `cantset` when it cannot, for example when an
unfinished synthesis has claimed the item. Gear below full condition also gets
`cantset`, and the offering player alone reads row 25199. Items without
durability are unaffected. Settlement checks condition again, and gear that
wore after it was offered ends the trade with nothing moved. The client ships
the row and leaves the check to the server, so the refusal is INFERRED. Both
replies clear the client's reservation, as described in
`xivl-client-scripts:docs/player-trade-lifecycle.md#reply-and-readiness-ordering`.

The Lua script is canonical for operation numbers and reply names.

## Completion boundary

Offer cache does not itself change saved ownership. A completed trade
must validate capacity, item restrictions, currency limits, and both players'
current offers before applying one atomic transfer. After the transfer each
player receives the inventory changes, the trade-complete message, and then an
empty offer package.

A failed settlement closes both trays. A trader who has no room for an offered
item or amount, or already holds a unique one, reads row 25102. A partner who
could receive reads row 25040. For every other failure that moves nothing, both
read row 25040. A save whose outcome is unknown closes the trays without a
result row, and the reloaded saved rows decide ownership. This use of row 25102
is INFERRED.

A traded item keeps the giver's current condition, quality, and materia. Its
spiritbond resets to zero for the recipient within the same transfer. The reset
is CALIBRATION.

Gear bought through a player Bazaar, or received as a Bazaar repair reward,
resets the same way. The owner's withdrawal of a listing or repair order and
retainer storage keep the spiritbond. The Bazaar reset is CALIBRATION.

Market, retainer Bazaar, and sale-history behavior are separate contracts. The
player Bazaar is described below.

## Shop purchases

The value returned by the client shop menu is a shop-item slot, not an item
catalog ID. `getShopItem` resolves that slot to the real item, quality, and the
retail buy price authored in `scripts/data/shops.lua`, grouped by shop package
and explicit client row key. The Lua shop helper validates stock before map
startup and provides a fresh mutable view for each global installation. The
normal item-table sell price is a separate value and is not a purchase fallback.

The client controls quantity. The script rejects values that are not numeric,
are fractional or non-positive, or overflow the total price before inventory or
currency changes.

The Black Marketeer holds a gil unit price and a seal price for each row
(`xivl-client-scripts:docs/npc-shop-transaction-contract.md`). The price values
come from an era wiki table
(`xivl-captures:studies/gamerescape-tables/derived/npcs.csv`). Every row is a
rare item, so both shops sell one item for each selection.
Buying a key item the character already holds is refused before any payment. The
unique item message used for it is not established by retail evidence.

Grand-company seal stock loads from `scripts/data/gc_seal_shop_items.lua`.
Generate it from `data/gc_seal_shop_items.csv` with
`python -m tools.codegen.build_gc_seal_shop_items`. The Lua shop helper validates
all nine record fields before map startup and provides a fresh mutable lookup
view for each global installation. Inventory and seal operations retain their
native transaction owners.

A gil, seal, or guild-mark purchase settles natively as one character
transaction through `itemPackage:purchaseItem`. The currency debit is required
and runs first, so package capacity is counted after the debit. A short
balance, a full package, or a unique-item conflict refuses the purchase with no
writes. A definite rollback keeps the old inventory and publishes nothing. A
saved purchase publishes its inventory update and message once. A lost
save reply leaves live inventory unchanged and holds further inventory writes.
The map runtime update retries the fenced resync each second and releases the
hold once it applies the saved rows.

## Shop sales

The sale window lists two packages. The client numbers them 1 and 100, which are
the normal inventory and the gil and crystals package. The price request names
the package and row, the server answers with the same package, and the confirmed
sale removes the rows from it.

The unit price is the item-table sell price, raised by 10, 25 or 50 percent for
qualities +1 to +3. Each materia attached to a piece of equipment adds 10
percent more. The result is rounded down. Gil and items whose sell price is zero get
no price, and the window stays open. A price request that names another package
or an empty row closes the window and ends the event. A sale is accepted only
for the package and row that were last priced, while that row still holds the
materia count the price used.

## Player Bazaar

A listing is a physical item in the seller's Bazaar package (package 7, ten
slots) plus an `item_instance_dealing` row. [CL] The client reads tag `0xc9`,
dealing mode 2, value 0, attached1 0, the price in attached2, the listed count as
the item quantity, and the listing kind as the Bazaar mode:

- 11: one item at the stated price.
- 12: a stack at a unit price. The buyer takes any quantity up to the stock.
- 13: a count at one total price. The buyer takes the whole count.

The seller commands run in the seller's own session:

- Deal lists an item from the bag in one of those kinds. The quantity may be part
  of a stack. The Bazaar actor operand must be the player. Deal refuses another
  mode, an exclusive, equipped, or non-`Normal/` item, a quantity above the
  stack, a price or total above int32, gear below full condition, a partial
  stack that carries modifiers, and a full Bazaar. A damaged refusal reads row
  25115 here and for a retainer Bazaar listing (INFERRED). Repair requests
  accept worn gear.
- Deal and Undeal act on the item instance the client displayed. [CL] The client
  appends tag `09` with the first eight bytes of each referenced item record,
  which the server writes as the item's server id. The command is refused when
  the trailer is absent, zero, or not the id of the item now in that slot, so a
  replay after the bag compacted never lists or withdraws the item that moved in.
- Undeal returns the listed item to the bag. It refuses when the bag is full or
  a rare item would duplicate one already held.
- Check opens the seller setup for the player and the inspect list for another
  player in the same zone and area, and finishes with EndEvent after the client
  replies. The inspected list arrives through the client's item package request
  for that player, which the map serves for the Bazaar package (native id 7) only.

Each of Deal and Undeal is one database transaction (the dealing row and the
item rows together) with the saved, not-saved, and unknown outcomes of
other inventory writes. The map publishes only after the save. [CL] The update
starts in mode 0, because mode 2 would restage a package and drop rows omitted from a
delta. Each changed package among Normal, Bazaar, and currency gets a package
start, its full item records, removals for the tail slots it no longer fills, and
a package end. Linked-slot records do not materialize Bazaar items. A lost save
reply holds the session until the saved rows are applied, and that reload
publishes the same way (vacated slots and the seller sign included). A command dispatch acts
once: a repeated call with the same request returns the frozen outcome and a
different request is refused.

The seller sign is `charaWork.eventTemp.bazaarRetail`. It is sent to the seller
and to the zone when the first listing appears and cleared when the last one is
withdrawn or sold.

The listing window shows a surcharge percent from
`charaWork.eventSave.bazaarTax`. Every arrival and peer spawn sends 5 for a
character in an inn room or a market ward and 10 for one elsewhere. The inn room
split is read from
`xivl-captures:studies/property-stream-hash-catalog/derived/property-records.csv`.
The ward value is CALIBRATION.
A sale debits the buyer the listed total and credits the seller that total less
the same percent, rounded down, taken from the zone the seller stands in. The
seller as payer rests on one 2012 player post
(https://forum.square-enix.com/ffxiv/threads/51072, post 2). The client halves
the displayed percent for an item of its market street, but market areas are
sent without a street, so no sale here is halved.

A purchase quotes and settles from live state. The native handler reprices the
listing and refuses a quote that no longer matches (`stale_quote`) before any
write. A mode 13 purchase must take the whole count at the listed total. A rare
item is refused when the buyer's bag or own Bazaar already holds it. Counting the
buyer's own Bazaar is CALIBRATION.
Settlement runs as one atomic transfer of item and gil between buyer and seller
and runs once per dispatch. A replayed start is a new dispatch, so it either buys
again from the remaining listing or fails. It never repeats the first purchase's
writes.

## Item search

[CL] The item search widget sends list, text, price, history and direct
purchase requests. Its layouts are in
`xivl-decomp:docs/net/item-search-exchange.md`. The market entrance menu offers
the widget, and the market ward search vendors call `eventSearchItemAsk`, which
opens it when the player accepts
(`xivl-client-scripts:docs/market-search-bazaar-client-contracts.md`).

The map serves a search only after one of those two scripts opened it, while the
player is alive and still in that zone. A zone change closes it. Any other
request is answered as a search with no listings, a purchase is refused and
`0x01D7` is ignored. This gate is server policy.

A search covers the player Bazaar listings of sellers standing in the public
market wards of the searcher's current city. The city is derived from the region
of the searcher's zone, and a request naming another city is answered with no
listings. A seller is listed under the district they last chose at a market
entrance, stored in the `marketDistrict` character variable. A seller with no
district, or with the twentieth district, which the client cannot name, is left
out. Sellers served by another map process and retainer listings are not
searched. The city scope and these exclusions are server policy.

| Request | Reply | Server policy |
| --- | --- | --- |
| List by district and item kind | Begin, item IDs, end | Each item once, in ID order, with a second value of 1. Districts 7 to 9 also test the item level |
| List by text | Begin, item IDs, end | ASCII case-insensitive substring of the English item name |
| Price | Begin, listing rows, end | Cheapest unit price first, at most 20 rows |
| History | One packet with no rows that ends the stream | Sales are not recorded |

Every request is answered to its end, including an empty result. A price row
carries the listing price and quantity, the set-sale flag of a whole lot, the
quality and the seller name. Row bytes `+0x00..+0x07` carry the listing's item
instance id, which the client does not display. The remaining row bytes are
zero.

### Retainer star

[CL] Confirming "Search for a retainer selling this item?" sends `0x01D7` with
the item ID. No reply is known and none is sent. The map ignores an ID that is
not in the item catalog. `0x018E` with 1 shows a star over a non-player
retainer and 0 clears it
([nameplate icons](https://github.com/XIVLegacy/xivl-decomp/blob/85a8f553aa37b95331252b0eaed620395a042492/docs/actor/player-nameplate-icons.md#other-controls-and-native-state-icons)).

A retainer is an actor only while its owner has summoned it, and only the owner
receives it. The star therefore goes to the asking player's summoned retainer
when that retainer lists the item in its Bazaar.

- INFERRED: the searched item is remembered for the session. A matching
  retainer summoned later is starred after its spawn packets.
- INFERRED: a new retainer search clears a star that no longer matches.
- INFERRED: listing the item adds the star and delisting the last listing of it
  clears it. No purchase path sells from a retainer's Bazaar.

### Direct purchase

[CL] The request echoes the chosen price row and adds the quantity to buy. It
carries no fee or total
([request layout](https://github.com/XIVLegacy/xivl-decomp/blob/85a8f553aa37b95331252b0eaed620395a042492/docs/net/item-search-exchange.md#direct-purchase-0x01de-request)).

The map trusts none of it. The instance id only picks among the listings a
search by the buyer would show at that moment. The item, price, listing
quantity, set-sale flag and quality must still match that listing. A set sale is
bought whole. The Bazaar purchase rules then check the gil, the bag, rare
ownership in the bag and the buyer's own Bazaar, and that the buyer is not the
seller, and the Bazaar purchase transaction saves and publishes both sides.

- A partial purchase costs the quantity times the listing price divided by the
  listing quantity, rounded down. Buying the whole listing costs its price.
- [CL] The buyer also pays 5 percent of that price, rounded down and at most
  4000 gil, which is the amount the client displays.
- CALIBRATION: the seller is paid the price less the Bazaar tax, as in a Bazaar
  purchase. For a 10,000 gil listing in a ward the buyer pays 10,500, the seller
  receives 9,500 and 1,000 gil is removed. No source shows what a seller
  received.
- CALIBRATION: a refusal changes nothing and shows the Bazaar trade line for too
  little gil or for a failed transaction.
- CALIBRATION: an unconfirmed save shows no line. The inventory reload shows
  what was saved.
- INFERRED: every answer ends with `0x01E1`, which closes the item search forms.
  The client waits for no reply, and closes by itself only in a private market
  area of the listing's district
  ([after the send](https://github.com/XIVLegacy/xivl-decomp/blob/85a8f553aa37b95331252b0eaed620395a042492/docs/net/item-search-exchange.md#after-the-send)).
  The market wards use one area type, so that case does not arise. No capture
  shows the reply.
