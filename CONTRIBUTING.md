# Contributing

Bug reports, research findings, documentation fixes and code are all welcome.
A change is judged on what it does and how well it fits the project, not on
who or what wrote it. Contributions are licensed under the repository's AGPLv3
license.

## Ways to help

- **Report a bug.** Open a
  [bug report](https://github.com/BahamutXIV/bahamut/issues/new?template=bug_report.md)
  with reproduction steps, or ask on
  [Discord](https://discord.gg/eH7mw8JsAu) first.
- **Share a finding.** Reverse engineering results that need a durable record
  go in the [issue tracker](https://github.com/BahamutXIV/bahamut/issues) with
  the evidence behind them. The [evidence standard](docs/evidence.md) says what
  counts.
- **Suggest a feature.** Open a
  [feature request](https://github.com/BahamutXIV/bahamut/issues/new?template=feature_request.md).
  Say what problem it solves. Check the [project scope](docs/scope.md) first.
- **Fix the docs.** Small corrections can go straight to a pull request.
- **Send code.** For a large or risky change, ask on Discord or open an issue
  first. Agreeing on the approach early saves a rewrite.

Report suspected security problems through private vulnerability reporting
under the repository Security tab. Do not open a public security issue.

## Branches

Development lands on `develop`. `main` changes only through a pull request
from `develop`, and that merge runs the deploy chain described in
[deployment](docs/operations/deployment.md). The tracked hooks refuse a commit
made directly on `main` and a push to `main`; a merge commit on `main` is still
allowed. Enable them once per clone:

```text
git config core.hooksPath .githooks
```

## Pull requests

Open pull requests against `develop`. Keep each one to a single behavior,
documentation update or tool change. Unrelated cleanup belongs in its own pull
request. Use a draft pull request for work that is not ready for review.

Before you open one:

1. Read the [project scope](docs/scope.md) and the
   [evidence standard](docs/evidence.md) if the change touches retail behavior
   or data. Durable facts carry their evidence in the code, manifest or document
   that relies on them; pull request prose alone is not a citation.
2. Add a focused regression check for changed behavior. See
   [test authoring](docs/ai_agents/test-authoring.md).
3. Build and run the tests. [Testing](docs/testing.md) has the complete local
   suite and focused runs.
4. Run `python -m tools.ci.sanity_checks`. It covers formatting, lint,
   generated files and documentation links.

Complete the [pull request template](.github/pull_request_template.md): what the
change does and the evidence a reviewer needs. If it closes an issue, write
`Closes #123` so GitHub links them.

After review begins, add follow-up commits instead of rebasing or
force-pushing. This keeps review comments attached to the code they discuss.

### What not to submit

- Client files, captures, packet dumps or anything else from your game copy.
  The [scope](docs/scope.md) defines the asset boundary.
- Credentials, local settings or database dumps.
- Generated build output. Change the generator inputs instead; see the
  [codegen policy](docs/codegen-policy.md).
- Private working material or local machine paths.

### Code expectations

Use the guide for the area you are changing:

| Area | Guide |
|---|---|
| Architecture | [C++ architecture](docs/server/architecture.md) |
| Code style | [Style guide](docs/style-guide.md) |
| Names and placement | [Conventions](docs/conventions.md) |
| Database ownership | [Schema guide](docs/database/schema.md) |
| Generated files | [Codegen policy](docs/codegen-policy.md) |
| Public prose | [Documentation policy](docs/ai_agents/README.md#documentation-policy) |
| Comments and prose | [Comments and prose](docs/ai_agents/comments-and-prose.md) |
| Evidence and claims | [Evidence and claims](docs/ai_agents/evidence-and-claims.md) |
| Tests | [Test authoring](docs/ai_agents/test-authoring.md) |

## AI-assisted contributions

AI-assisted work is reviewed exactly like any other work. If the change is
correct, tested and in line with the project, it is welcome however it was
written. You are its author: be ready to explain what it does, why it is
appropriate and how you verified it.

Coding agents follow [the agent guide](docs/ai_agents/README.md).

## What slows a review down

Reviewers ask for these to be fixed before merging:

- Non-ASCII prose, such as em dashes and curly quotes.
- Comments that narrate history, such as "this used to do X, now it does Y".
  Git keeps that. [Comments and prose](docs/ai_agents/comments-and-prose.md)
  covers what a comment should record.
- Retail behavior claims without evidence.
- AI tools listed as co-authors, or "generated with" lines in commits or pull
  requests.
- Unrelated reformatting mixed into a functional change.

## Pull request titles and commits

The pull request title uses the form `type: imperative summary`: one line, 50
characters or fewer including the type, a single type from the list below, a
lowercase first word in the summary, and no parentheses. The sanity check
validates the title, not each commit, and reruns when the title is edited.

```text
core: retry regional leves from the journal
```

- `core` C++ services, engine, and shared libraries.
- `lua` script tree behavior and native Lua bindings.
- `sql` schema, migrations, and seed data.
- `content` zones, NPCs, quests, mobs, drops, and items.
- `tools` build, audit, and repository tooling scripts.
- `docs` documentation and agent guidance.
- `ci` CI workflows and gate config.
- `chore` repo housekeeping with no single code area.
- `refactor` behavior-preserving restructuring spanning areas.
- `test` test fixtures and harness.

Each type names the subsystem touched, so history greps cleanly by area. Do not
add `feat` or `fix`. When a change fits both an area and a kind type, prefer the
area type. Reserve `chore`, `refactor`, and `test` for changes with no single
code area or changes that span several.

Commits carry no AI attribution. A `Co-authored-by` trailer may credit a human
contributor whose work the change carries, such as the author of a port:

```text
Co-authored-by: Name <id+username@users.noreply.github.com>
```
