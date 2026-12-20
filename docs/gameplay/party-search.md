# Player and recruitment search

World answers both searches: recruitment from its live party listings, players
from the rows the map services collect. An unset recruitment purpose, place or
text does not narrow the result, nor does a player filter the request omits.
The recruitment skill list is not unset in this sense, as described below.

Request offsets come from
`xivl-client-structs:docs/search-recruitment-wire-contract.md`. The matching
rules are server behavior built on the values the client sends.

## Recruitment search

Purpose and place match the listing when set. The text matches the recruiter
name or the comment, ignoring ASCII case.

The skill list and level come from the client's Find widget, recorded in
`xivl-client-scripts:docs/party-recruitment-search-filters.md`. The widget
script sends these values when its skill list is used or left alone.

| Search | Class mode | First id | Second id | Level |
| --- | --- | --- | --- | --- |
| Join a party, list untouched | 2 | own category | own class or job | own level in it |
| Join a party, class picked | 2 | category | class or job | own level in it |
| Find players, list untouched | 2 | 1 | 3 | 200 |
| Find players, class picked | 2 | category | class | 200 |

So a join search always filters on a class and level, and an untouched find
players search returns only listings with a slot that takes category 1,
class 3. The server cannot tell either default from a picked class.

The categories are 1 (war), 21 (magic), 29 (hand) and 39 (land). Two of them
share their number with a class. The script disables the category headers and
hides the empty row, so the list offers no control path to these encodings,
which the server also accepts.

| Script encoding | Class mode | First id | Second id | Level |
| --- | --- | --- | --- | --- |
| Join a party, category | 2 | category | 0 | 0 |
| Find players, category | 1 | category | category | 200 |
| Find players, empty row | 1 | 11 | 11 | 200 |

Mode 1 reads the category only.

A listing is returned when one open slot takes the search. A slot with category
0 or class 0 takes any. A level from 1 to 199 in mode 2 must lie inside the
slot's level range, where 0 leaves that end open. The client's own join check,
recorded on the same page, reads a slot the same way.

A listing made to find a party has purpose 99. The client stores the
recruiter's level plus 100 as its lower bound and 200 as its upper bound, as
`xivl-client-scripts:docs/party-recruitment-edit-flow.md` records, so a search
with a real level does not return it. Level bounds above 100 are accepted for
that purpose only.

## Player search

Alternatives inside one filter are combined with OR, and the filters with AND.

The language filter sends Japanese 0, English 1, German 2 and French 3. A
player matches when the session language is that value or the same-numbered bit
of the profile's language mask is set. The bit numbering is inferred from the
client's result rows.

The away bubble follows profile status 4. The `/away` command
(`xivl-client-scripts:docs/text-command-clause-census.md`) sets or clears that
status on the server. Sharing the status is a server choice.
