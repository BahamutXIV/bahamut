# Comments and prose

The [style guide](../style-guide.md) remains canonical for code style.
This doctrine covers comments and authored prose in every file type, including
C++, Lua, SQL, CMake, YAML, Python, configuration, and workflows.

Delete explanatory comments unless they meet the keep criteria.
These are defaults. Clarity, correctness, provenance, source identifiers, and
runtime behavior take precedence over length or punctuation preferences.

Deletion is the default. Keep a comment only when it records one of these:

- a current invariant
- a client quirk
- a wire fact
- an evidence citation
- a safety constraint
- an API contract not inferable from types and names

Header Notes in NPC scripts follow these criteria like any other comment.

Values, placements, rates and timings are server-authored unless a comment
cites a source. Do not label them as calibration or as not retail; comment a
value only to cite its source, to name an opaque ID or to explain a choice the
data does not show.

Describe current behavior without validation labels, work-session narration,
or implementation and verification dates. Keep that history in the pull request
description, not in the file.

Keep source and evidence identifiers verbatim, including external provenance
dates and capture identifiers. They are exempt from shortening.

Evidence citations must identify a durable source. A disposable local log,
build output, ignored file, or scratch path is not a public citation. Retain
the supported behavior in the comment and leave local validation history out of
the file.

Surviving comments live in one of three homes:

- The opening header of the file holds evidence citations and the file
  contract. A public API declaration holds the contract for its symbol.
- The use site holds one line for an opaque choice value or content ID.
- The `README.md` of the script directory, or a page under `docs/scripting/`,
  holds a convention shared by several files.

Delete step-by-step narration of what the code does. Longer contracts leave a
short pointer to their home. Prose about branch history is scaffolding and is
removed before merge.

When unsure, keep one line and flag it in review notes.

Treat generated comments as generated output. Preserve them exactly or update
the owning generator and regenerate. Validate restored numeric labels against
the current canonical table or manifest rather than trusting the old comment.

Runtime strings shown to users are behavior, not comments. Command help,
error text, operator-facing messages and logs, and visible interface text are
reviewed as behavior. Comment cleanup does not remove or change them.

Python docstrings and command help are public contracts. Tighten one rather
than deleting it, and keep any pointer to the file or symbol it mirrors.

Bulk SQL seed files use named constants and zone section headers so their rows
remain readable. Keep generator and table-wide notes in the file header.
Normal comments may delimit generated sections. A trailing comment that
names an opaque ID stays. Put individual row rationale and evidence in the
owning manifest or documentation. Do not use executable no-op statements as
comment markers.

For Lua, opaque choice values and numeric content IDs count as API contracts.
Keep their meaning at the branch or lookup:

```lua
-- Show faction standings.
elseif choice == -3 then

-- Trait 27121: Enhanced Blindside.
if caster.hasTrait(27121) then
```

Lua text comments use `-- <text>` with one space after the marker. Decorative
header rulers are not text comments.

## Examples

Keep a wire fact:

```cpp
// The client sends the empty roster before the zone header.
```

Tighten a long explanation:

```cpp
// Keep the session alive until the queued acknowledgement is written.
```

Move a lifecycle description with multiple steps to the public header contract:

```cpp
// See SessionHandoff for ownership and shutdown ordering.
```

Delete narration that repeats the code:

```cpp
// Increment the index.
++index;
```

## Authored public prose

Public prose follows the [documentation shape rules](README.md#shape). In
addition:

- Prefer plain noun phrases over hyphen chains. Keep established technical
  terms, but rephrase invented compound modifiers.
- A rule gets one line of practical justification, then stops.
- "Footgun" and the metaphor "load-bearing" never ship in docs or comments. Name the
  actual hazard or dependency: "pitfall guard", "required order",
  "X relies on Y".

Work history does not belong in tracked files. These rules govern the public tier.
