# alpaca

The tracked alpaca drop supplies header-only serialization for Bahamut IPC.
Service code uses the wrapper under `src/common`.

| Field | Value |
|---|---|
| Source | [p-ranav/alpaca](https://github.com/p-ranav/alpaca) |
| Commit | `83a592f0c3807500f1aaf3b07fd48105a01e2780` |
| License | MIT, retained in `LICENSE` |
| Files | `include/alpaca/` and `LICENSE` |

## Local safety patches

| File | Contract |
|---|---|
| `detail/from_bytes.h` | Scalar reads reject buffers shorter than the declared value width. |
| `detail/variable_length_encoding.h` | Varint decoding rejects a truncated continuation sequence and accepts the full encoded width of unsigned integers. |

The changed sites carry `Local patch` comments. Truncation coverage lives in
`src/test/tests/common/ipc_serialization_tests.cpp`.

Stream and checksum overloads retain their upstream behavior because Bahamut
deserializes IPC from in-memory byte spans without the checksum option.
