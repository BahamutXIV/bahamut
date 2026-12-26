<p align="center">
    <img width="1086" src="res/bahamut_banner.png" alt="BahamutXIV banner">
</p>
<h1 align="center">BahamutXIV</h1>

<p align="center">
An asset-free preservation server for Final Fantasy XIV 1.23b.
</p>

<p align="center">
<a href="LICENSE"><img src="https://img.shields.io/badge/License-AGPLv3-blue.svg" alt="License: AGPLv3"></a>
<img src="https://img.shields.io/badge/C%2B%2B-20-blue.svg" alt="C++20">
<a href="https://github.com/BahamutXIV/bahamut/actions/workflows/build.yml?query=branch%3Amain"><img src="https://github.com/BahamutXIV/bahamut/actions/workflows/build.yml/badge.svg?branch=main" alt="Builds"></a>
<a href="https://github.com/BahamutXIV/bahamut/actions/workflows/test.yml?query=branch%3Amain"><img src="https://github.com/BahamutXIV/bahamut/actions/workflows/test.yml/badge.svg?branch=main" alt="Tests"></a>
<a href="https://discord.gg/eH7mw8JsAu"><img src="https://img.shields.io/badge/Discord-Join-5865F2?logo=discord&amp;logoColor=white" alt="Join Discord"></a>
</p>

**You must own the game.** BahamutXIV contains no client files. You supply
your own Final Fantasy XIV 1.23b client, global version `2012.09.19.0001`.
The server is under development and not feature-complete.

## Play

Download the [Bahamut Launcher](https://github.com/BahamutXIV/bahamut-launcher/releases)
and follow its
[getting started guide](https://github.com/BahamutXIV/bahamut-launcher/blob/main/docs/getting-started.md)
to select your client and connect to a server.

## Run a server

[Getting started](docs/getting-started.md) takes you from a clone to a running
server and a first login, on Windows or with Docker Compose.

- **Windows x64:** Visual Studio 2022 C++ build tools, CMake 3.21 or newer,
  Python 3.14 and a running MariaDB Server.
- **Docker:** Docker Engine with BuildKit and Compose 2.17 or newer. See
  [Docker](docker/README.md).
- **Linux:** build from source; [setup](docs/operations/setup.md) lists the
  requirements.

## Build from source

On Windows, from the repository root in PowerShell:

1. Clone to a short path, such as `C:\src\bahamut`. Deep paths can break MSVC
   builds.
2. Install the Python dependencies:

   ```powershell
   python -m pip install -r tools\requirements.txt
   ```

3. Build the Release services:

   ```powershell
   python tools\build.py
   ```

4. Create and seed the database, then start the services:

   ```powershell
   python tools\dbtool.py setup
   python tools\build.py --launch
   ```

[Setup](docs/operations/setup.md) covers build directories, dependency roots
and database tooling. [Testing](docs/testing.md) covers the test suites.

## Documentation

- [Getting started](docs/getting-started.md): first server and first login
- [Scope](docs/scope.md): what the server covers and the asset boundary
- [Evidence](docs/evidence.md): the standard behind retail behavior and data
- [Operations](docs/operations/README.md): setup, configuration, the live stack, deployment and GM commands
- [Client setup](docs/client/setup.md): connect a client to a running server
- [Modules](modules/README.md): optional features you can turn on
- [Testing](docs/testing.md): native, Lua and Python suites
- [Documentation home](docs/README.md): every guide, from operations to server internals

## Contributing

Bug reports, research findings and pull requests are welcome. AI-assisted work
is reviewed exactly like any other work: correct, tested changes that fit the
project get merged. Open pull requests against `develop`, keep each to one
concern, and never credit AI tools in commits.
[Contributing](CONTRIBUTING.md) covers the full process.

Join the [BahamutXIV Discord](https://discord.gg/eH7mw8JsAu) for questions and
design discussion. Use the [issue tracker](https://github.com/BahamutXIV/bahamut/issues)
for bugs and reverse engineering findings that need a durable record.

## Acknowledgements

- [LandSandBoat](https://github.com/LandSandBoat/server) for the server
  structure this project builds on.
- The XIVLegacy research repositories for the retail evidence behind the
  server's data and behavior.

## License

<a href="LICENSE"><img src="https://www.gnu.org/graphics/agplv3-155x51.png" alt="GNU AGPLv3 logo"></a>

BahamutXIV is licensed under the [GNU Affero General Public License v3](LICENSE).

BahamutXIV is an unofficial project and is not affiliated with or endorsed by
Square Enix.


# Bahamut Fork

Fork of [BahamutXIV/bahamut](https://github.com/BahamutXIV/bahamut) with local modifications.

## Excluded Files

The following files are **not** updated when syncing from upstream:

| File | Reason |
|------|--------|
| `src/common/service/service_descriptor.cpp` | Local modifications |

## Syncing from Upstream

```bash
git sync-upstream



##Build to transfer and docker load on a Server:
# 
# # Build
DOCKER_BUILDKIT=1 docker compose -f docker-compose.yml build

# Save
docker save \
  bahamut-auth:latest \
  bahamut-lobby:latest \
  bahamut-world:latest \
  bahamut-map:latest \
  bahamut-tools:latest \
  -o bahamut-images.tar

  Gotcha: docker compose build tags images as <project>-<service> (e.g. bahamut-auth). The db-init service gets tagged as bahamut-db-init, not bahamut-tools. If your compose references bahamut-tools for both db-init and tools, re-tag before saving:

docker tag bahamut-db-init:latest bahamut-tools:latest

2. Transfer to NAS
scp bahamut-images.tar admin@192.168.1.76:/volume1/docker/bahamut/

3. Load Images on NAS
sudo docker load -i /volume1/docker/bahamut/bahamut-images.tar
sudo docker images | grep bahamut
