# Lua behavior harness

The harness runs Lua and content behavior against repository fixtures. It does
not use a game client or an external service. Most helpers run in process
against fake databases. Two helpers differ:

- `test_char.h` seeds and removes character rows in the configured test
  database, and `character_interface_database.h` answers its own overridden
  queries and forwards the rest to that database, so tests that build a
  character need a reachable test schema.
- `scoped_ipc_fixture.h` connects a map peer and a world peer over an in-process
  ZeroMQ endpoint, with no network socket.

Focused packet and runtime tests remain the canonical home for their own
contracts. Harness helpers may compose those fixtures for broader script
behavior without inventing unavailable behavior.

Names, script paths, packet labels, and SQL shape follow
[conventions](../../../../docs/conventions.md). Test selection and verification
rules live in [testing.md](../../../../docs/testing.md).
