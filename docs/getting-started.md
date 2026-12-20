# Getting started

Run a local Bahamut server and connect a 1.23b client to it. Pick the Windows
build or Docker Compose. Both end at the same launcher step.

The repository ships no client files. See [scope.md](scope.md) for the asset
boundary and the client version the server accepts.

## Windows

Run every command from the repository root in PowerShell.

1. Install the prerequisites:
   - Git.
   - Visual Studio 2022 C++ build tools with an x64 toolchain and a Windows SDK.
   - CMake 3.21 or newer.
   - Python 3.14.
   - MariaDB Server, running, with an account that can create the database.

   The first CMake configure needs network access and Git to download Catch2.
   [Setup](operations/setup.md#requirements) lists the full requirements.

2. Clone to a short path, such as `C:\src\bahamut`. Deep paths can break MSVC
   builds.

3. Install the Python dependencies:

   ```powershell
   python -m pip install -r tools\requirements.txt
   ```

4. Build the Release services:

   ```powershell
   python tools\build.py
   ```

5. Point the tools and services at your database. The tracked defaults are in
   `settings\default\network.lua`. Override them with ignored
   `settings\network.lua` or with the `BAHAMUT_NETWORK_SQL_*` environment
   variables. See
   [server configuration](operations/configuration.md#sql-environment-and-logging-aliases).
   Then create and seed the database, and confirm it with a check. `check`
   fails on a database that does not exist yet, so run `setup` first:

   ```powershell
   python tools\dbtool.py setup
   python tools\dbtool.py check
   ```

6. Create the first account. The command prompts for a password:

   ```powershell
   python tools\dbtool.py create-account <username>
   ```

7. Build if needed, check the database, and start auth, lobby, world, and map:

   ```powershell
   python tools\build.py --launch
   ```

   Logs go to `logs\`. The [live stack runbook](operations/live-stack.md) lists
   the ports and how to confirm that each service started.

8. Connect with the launcher. See [Connect the launcher](#connect-the-launcher).

## Docker Compose

Install Docker Engine with BuildKit and Compose 2.17 or later. Run every
command from the repository root.

1. Optional: copy `.env.example` to `.env` and change the local passwords or
   settings. Keep `.env` untracked. Compose publishes the auth, lobby, and
   world ports on all host interfaces, and no setting restricts them to
   loopback. Only the MariaDB port is bound to `127.0.0.1`. On a machine that
   others can reach, block ports `8080`, `54994`, and `54992` in the firewall,
   or turn off the
   [local-testing defaults](operations/configuration.md#local-testing-defaults)
   in `.env` first.

2. Build and start MariaDB, a one-shot database seed, and the four services:

   ```text
   docker compose up --build
   ```

   Wait until the services report that they are running. The first build is
   slow.

3. In a second terminal, create the first account. The command prompts for a
   password:

   ```text
   docker compose run --rm tools python3 tools/dbtool.py create-account <username>
   ```

4. Connect with the launcher. See [Connect the launcher](#connect-the-launcher).

A build from a Git worktree needs two extra environment variables. See
[Docker](../docker/README.md) for those, for backups, and for stopping the
stack.

## Connect the launcher

1. Download the [Bahamut Launcher](https://github.com/BahamutXIV/bahamut-launcher/releases)
   and follow its
   [getting started guide](https://github.com/BahamutXIV/bahamut-launcher/blob/main/docs/getting-started.md)
   to install or select a 1.23b client.
2. Select the `Bahamut Local` server profile. It points at `127.0.0.1` with auth
   port `8080` and lobby port `54994`, which match both paths above.
3. Sign in with the account from the previous step and start the game.

For a client on another machine, see
[LAN clients](operations/live-stack.md#lan-clients). Server-side client facts
are in [client/setup.md](client/setup.md).

## Next steps

- Turn off the
  [local-testing defaults](operations/configuration.md#local-testing-defaults)
  before others can reach the server.
- Mobs walk in straight lines until navigation data is installed. See
  [navigation data](operations/navigation-data.md).
- Run the tests with [testing.md](testing.md).
- Operate and upgrade a deployed stack with
  [deployment](operations/deployment.md).
