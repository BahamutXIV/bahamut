# ZeroMQ

The tracked ZeroMQ drop contains cppzmq headers and prebuilt static libzmq
libraries for Bahamut IPC. Service code uses the wrapper under `src/common`.

| Component | Source | Version | License |
|---|---|---|---|
| libzmq | [zeromq/libzmq](https://github.com/zeromq/libzmq) | `v4.3.4` | LGPL 3.0 with static linking exception |
| cppzmq | [zeromq/cppzmq](https://github.com/zeromq/cppzmq) | `v4.8.1` | MIT |

License texts are retained in `COPYING`, `COPYING.LESSER`, and
`LICENSE.cppzmq`.

## Rebuild

The libraries are x64 MSVC builds using the dynamic C runtime. The Debug
library omits dependency debug information.

```text
git clone --branch v4.3.4 --depth 1 https://github.com/zeromq/libzmq.git
cmake -S libzmq -B build64 -A x64 "-DCMAKE_POLICY_VERSION_MINIMUM=3.5" ^
  -DBUILD_TESTS=NO -DZMQ_BUILD_TESTS=NO -DENABLE_CURVE=NO -DWITH_TLS=NO ^
  -DBUILD_SHARED=OFF -DBUILD_STATIC=ON -DWITH_PERF_TOOL=OFF -DWITH_DOCS=OFF ^
  "-DCMAKE_CXX_FLAGS_DEBUG=/MDd /Od /Ob0" "-DCMAKE_C_FLAGS_DEBUG=/MDd /Od /Ob0"
cmake --build build64 --config Release --target libzmq-static
cmake --build build64 --config Debug --target libzmq-static
```

Copy `lib/Release/libzmq-v143-mt-s-4_3_4.lib` to
`lib64/libzmq_64.lib`. Copy `lib/Debug/libzmq-v143-mt-sgd-4_3_4.lib` to
`lib64/libzmq-d_64.lib`.

libzmq supplies its Windows polling implementation. `cmake/find/FindZeroMQ.cmake`
defines `ZMQ_STATIC` and links the Windows socket libraries.
