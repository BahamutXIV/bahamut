# efsw

The tracked efsw drop supplies cross-platform file watching for Lua reloads.
Service code uses the wrapper under `src/common`.

| Field | Value |
|---|---|
| Source | [SpartanJ/efsw](https://github.com/SpartanJ/efsw) |
| Commit | `22f17a0bcdf3a4edf61f8b14328391463389e548` |
| License | MIT, retained in `LICENSE` |
| Files | `include/efsw/`, `src/efsw/`, and `LICENSE` |

`ext/efsw/CMakeLists.txt` selects the platform backend and defines the
Bahamut-owned target.
