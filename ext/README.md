# External dependencies

The `ext/` tree contains tracked third-party source and binary drops used by
the build. Client files do not belong here.

Bahamut code reaches these libraries through project-owned targets and
wrappers. Keep license files and notices with every dependency.

## Build roots

`BAHAMUT_EXT_DIR` selects the dependency root. Individual cache variables can
replace a dependency without changing the repository tree.

| Dependency | Default root | CMake variable |
|---|---|---|
| MariaDB Connector/C | `ext/mariadb` | `BAHAMUT_MARIADB_ROOT` |
| LuaJIT | `ext/luajit` | `BAHAMUT_LUAJIT_ROOT` |
| sol2 | `ext/sol` | None; tracked headers only |
| Asio | `ext/asio` | `BAHAMUT_ASIO_ROOT` |
| OpenSSL | `ext/openssl` | `BAHAMUT_OPENSSL_ROOT` |
| PCG | `ext/pcg` | `BAHAMUT_PCG_ROOT` |
| fmt | `ext/fmt` | `BAHAMUT_FMT_ROOT` |
| spdlog | `ext/spdlog` | `BAHAMUT_SPDLOG_ROOT` |
| yaml-cpp | `ext/yaml-cpp` | `BAHAMUT_YAML_ROOT` |
| ZeroMQ | `ext/zmq` | `BAHAMUT_ZMQ_ROOT` |

The [setup guide](../docs/operations/setup.md) lists the roots commonly needed for a local
build. CMake and the owning find modules define the complete lookup order.

## Dependency index

| Root | Source reference | License file | Bahamut use |
|---|---|---|---|
| `alpaca` | [alpaca](https://github.com/p-ranav/alpaca), commit `83a592f0c3807500f1aaf3b07fd48105a01e2780` | `LICENSE` | IPC serialization |
| `argon2` | [Argon2](https://github.com/P-H-C/phc-winner-argon2) source snapshot | `LICENSE` | Password hashing |
| `asio` | [Asio](https://github.com/chriskohlhoff/asio) `1.36.0`, commit `231cb29bab30f82712fcd54faaea42424cc6e710` | `LICENSE_1_0.txt`, `COPYING` | Networking |
| `concurrentqueue` | [concurrentqueue](https://github.com/cameron314/concurrentqueue) `v1.0.4` | `LICENSE.md` | IPC queues |
| `cpp-httplib` | [cpp-httplib](https://github.com/yhirose/cpp-httplib) `v0.46.0` | `LICENSE` | Auth HTTP |
| `cpptrace` | [cpptrace](https://github.com/jeremy-rifkin/cpptrace) `v1.0.4` | `LICENSE` | Crash reporting |
| `efsw` | [efsw](https://github.com/SpartanJ/efsw), commit `22f17a0bcdf3a4edf61f8b14328391463389e548` | `LICENSE` | Lua file watching |
| `fmt` | [fmt](https://github.com/fmtlib/fmt) `12.2.0` | `LICENSE` | Formatting |
| `luajit` | [LuaJIT](https://github.com/LuaJIT/LuaJIT) `2.1.0-beta3`, commit `1d7b5029c5ba36870d25c67524034d452b761d27` | `LICENSE` | Lua runtime |
| `mariadb` | [MariaDB Connector/C](https://github.com/mariadb-corporation/mariadb-connector-c) `3.2.8` | `COPYING.LIB` | Database access |
| `nlohmann` | [JSON for Modern C++](https://github.com/nlohmann/json) `3.11.3` | `LICENSE.MIT` | JSON parsing |
| `openssl` | [OpenSSL](https://github.com/openssl/openssl) `3.1.1` | `LICENSE` | Cryptography |
| `pcg` | [pcg-cpp](https://github.com/imneme/pcg-cpp), commit `428802d1a5634f96bcd0705fab379ff0113bcf13` | `LICENSE-APACHE.txt`, `LICENSE-MIT.txt` | Lua gameplay random stream |
| `recastnavigation` | [Recast Navigation](https://github.com/recastnavigation/recastnavigation), commit `9f4ce64458dfae86e1239c525ddc219c4e9e06f1` | `License.txt` | Detour navigation queries |
| `sol` | [sol2](https://github.com/ThePhD/sol2) `3.2.3` | `LICENSE` | C++ and Lua binding |
| `spdlog` | [spdlog](https://github.com/gabime/spdlog) `1.17.0` | `LICENSE` | Logging |
| `yaml-cpp` | [yaml-cpp](https://github.com/jbeder/yaml-cpp), `0.8.0`, commit `f7320141120f720aecc4c32be25586e7da9eb978` | `LICENSE` | Typed population YAML parsing through `src/common/yaml_parser.h` |
| `zmq` | [libzmq](https://github.com/zeromq/libzmq) `v4.3.4` and [cppzmq](https://github.com/zeromq/cppzmq) `v4.8.1` | `COPYING`, `COPYING.LESSER`, `LICENSE.cppzmq` | Service IPC |

Focused notes cover the curated drops:

| Dependency | Notes |
|---|---|
| alpaca | [Local safety patches](alpaca/README.md) |
| concurrentqueue | [Import boundary](concurrentqueue/README.md) |
| Detour | [Vendored source-only runtime](recastnavigation/README.md) |
| efsw | [Build boundary](efsw/README.md) |
| pcg | [Curated header-only drop](pcg/README.md) |
| yaml-cpp | [Curated source-only drop](yaml-cpp/README.bahamut.md) |
| ZeroMQ | [Static library rebuild](zmq/README.md) |

The Argon2 and cpptrace READMEs are retained from their upstream source drops.

## Binary drops

MariaDB Connector/C is linked dynamically under LGPL 2.1. A compatible
replacement library can be installed without relinking Bahamut.

The ZeroMQ static libraries use the LGPL 3.0 static linking exception. The
[ZeroMQ notes](zmq/README.md) carry the rebuild command.

Keep dependency notices intact. Service code includes Bahamut-owned wrappers
under `src/common`, not third-party headers directly.
