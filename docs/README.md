# BahamutXIV documentation

Pick the group that matches your task. New to the project? Start with
[getting started](getting-started.md). Project terms and kept names with their
client equivalents are in the [glossary](glossary.md).

## About Bahamut

Understand the server's purpose, boundaries, and standard of evidence. Read
[scope.md](scope.md), then [evidence.md](evidence.md).

## Running a server

Build, configure, and operate Bahamut. [Getting started](getting-started.md)
is the shortest first run on Windows or Docker. The
[operations index](operations/README.md) lists setup, configuration, the live
stack, navigation data, deployment, and GM commands. Also read
[logging.md](logging.md), [database/maintenance.md](database/maintenance.md),
and [database/schema.md](database/schema.md).

## Client setup

Connect a compatible client to a Bahamut server after the server is running.

- [client/setup.md](client/setup.md): the server-side facts and links to the launcher guides.
- [client/seasonal-weather.md](client/seasonal-weather.md): the Halloween and Christmas/Starlight weather bindings and launcher delivery.

## Contributing

Follow the repository's contribution and testing rules. Read
[../CONTRIBUTING.md](../CONTRIBUTING.md) first. These pages apply to every
contributor:

- [style-guide.md](style-guide.md)
- [conventions.md](conventions.md)
- [testing.md](testing.md)
- [ci.md](ci.md)
- [codegen-policy.md](codegen-policy.md)
- [database/schema.md](database/schema.md)
- [ai_agents/comments-and-prose.md](ai_agents/comments-and-prose.md)
- [ai_agents/evidence-and-claims.md](ai_agents/evidence-and-claims.md)
- [ai_agents/test-authoring.md](ai_agents/test-authoring.md)

Source directory guides: [data](../data/README.md),
[docker](../docker/README.md), [ext](../ext/README.md),
[modules](../modules/README.md), [scripts](../scripts/README.md),
[sql](../sql/README.md), [tools](../tools/README.md), and the
[test harness](../src/test/tests/harness/README.md).

## Server internals

Service boundaries and shared runtime design are in the
[server index](server/README.md).

## Gameplay

Gameplay runtime contracts are in the [gameplay index](gameplay/README.md).

## Scripting

The Lua runtime and content tree are in the [scripting index](scripting/README.md).
To add an NPC, quest, item, command, zone, mob, or test, start with the
[authoring guide](scripting/authoring-guide.md). The generated Lua API
reference is described in [lua-api.md](scripting/lua-api.md). Also read the Lua sections of [style-guide.md](style-guide.md) and
[conventions.md](conventions.md).

## Protocol

Wire behavior and reverse-engineering research are in the
[protocol index](protocol/README.md). Research follows [evidence.md](evidence.md).

## AI-assisted contributions

The same contribution and evidence standards apply regardless of the tools
used. Read [ai_agents/README.md](ai_agents/README.md) after
[../CONTRIBUTING.md](../CONTRIBUTING.md).
