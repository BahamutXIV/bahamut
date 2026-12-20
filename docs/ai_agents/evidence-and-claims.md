# Evidence and claims

Contributors rank sources and resolve conflicts through the repository
[evidence guide](../evidence.md).

## What counts

A contributor may treat an identified source artifact as evidence when the artifact
fits the evidence guide and directly supports the claim. Repository code,
tests, and docs establish Bahamut's implementation contracts. They do not prove
retail behavior.

AI tool output, summaries, search snippets, and unattributed statements are leads,
not evidence. Inspect the underlying artifact before promoting a fact.

## Claims and names

Make the narrowest claim the evidence supports. State uncertainty when a value,
name, version, region, or interpretation is not resolved, and do not merge
conflicting possibilities into one assertion.

Choose conservative names that describe only the supported behavior. The
repository's naming rules remain in [conventions.md](../conventions.md).

## Numbers in prose

Every figure in authored prose has to carry its sentence's claim. Ask of each
one: is this number the finding, or is it merely setting the scene?

Figures needed to reproduce a result stay verbatim. Row counts, coverage
ratios, byte sizes and hashes for each file, offsets, and extraction diffs are
the claim. Removing one destroys evidence.

Incidental figures go and the claim stays. When the sentence is about
something else, a count is filler: it tells the reader nothing they
can act on, and it invites doubt when their own run differs by one. Keep what
was found. Drop the size of the haystack.

A useful rounded estimate may remain when precision does not affect
correctness. Label it as an estimate and name its source or method when that
context matters. Keep structural values, exact identities, and values needed
to reproduce a result exact.

This governs prose the repository authors. A figure inside a quoted or
transcribed source is source content and stays verbatim, hedge included.

## Citations

Cite promoted facts as the [evidence guide](../evidence.md#repository-data-index)
specifies. External sources' own revision identifiers and observation dates are
source metadata and stay verbatim.
