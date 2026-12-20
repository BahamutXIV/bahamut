# recastnavigation Detour runtime

Vendored source-only Detour drop.

```text
source:  https://github.com/recastnavigation/recastnavigation
commit:  9f4ce64458dfae86e1239c525ddc219c4e9e06f1
dated:   2026-02-27
license: zlib, see License.txt
```

Only `Detour/` is retained because Bahamut consumes already-built navigation
tiles. Recast and the offline builder remain outside the live server runtime.
The upstream sources and license are unmodified; this directory supplies only
the local CMake target.
