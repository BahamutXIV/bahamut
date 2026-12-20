# AI-assisted contributions

AI-assisted work follows the same
[contribution policy](../../CONTRIBUTING.md) as any other work, including its
rule on owning and explaining every submitted change.

AI tool output is not retail evidence. Use
[evidence-and-claims.md](evidence-and-claims.md) when turning research into a
claim. State clearly in the pull request when a behavior change was not
verified against a source in the [evidence guide](../evidence.md).

Cite only tracked documents and public sources. Nothing else establishes
contribution policy or retail behavior.

Add the smallest check that catches a demonstrated defect. Prefer a product
test over a check that only enforces repository shape.

## Documentation policy

### Public contract

Write concise public prose in a human voice. Describe the current contract
only. Do not record dates, change history, branch state, progress,
completeness, or project status.

Leave out migration notes, old names, moved paths, prior behavior, and other
breadcrumbs. Do not name private repositories, refer to unpublished
material, narrate how the work was produced, or add AI callouts to normal
project pages.
Name reference server projects only in declared provenance headers, attribution
records, and the project acknowledgements.

### Tracked docs

README files and tracked documentation are public and stand alone in a bare
checkout. They never link ignored material. Promote a durable public fact to
its canonical tracked page and link that page.

### Shape

Write plain ASCII. Do not use em dashes, en dashes, smart punctuation,
bracketed asides, or dash asides. Avoid semicolons. Prefer short sentences and
one idea per paragraph.
These are length and punctuation defaults for new prose. Preserve technical
identifiers and provenance when needed for clarity or correctness.

Avoid stock AI phrasing and jargon. Name the actual hazard or dependency
instead.

Lead with the subject. Do not introduce documentation by describing its
contents or purpose.

Use lists for real sequences and tables for repeated mappings. Do not turn
normal prose into a large bullet inventory. Do not copy counts, file
catalogs, enum members, or other inventories owned by the source tree.

### Canonical sources

Link the canonical policy, source file, or technical guide instead of repeating
it.

Stable wire values and evidence locators belong in docs when they are part of
the current contract. Client version `2012.09.19.0001` is the only approved
date-form identifier in public prose. Source technical facts through the
[evidence guide](../evidence.md).

## Reading order

Read in this order:

1. [Evidence and claims](evidence-and-claims.md)
2. [Comments and prose](comments-and-prose.md)
3. [Test authoring](test-authoring.md)

Code style, test commands, and contribution workflow remain canonical in the
[style guide](../style-guide.md), [testing guide](../testing.md), and
[contribution guide](../../CONTRIBUTING.md).
