# Ferry coast visibility in 1.23b

**IMPLEMENTED · UNIT TESTED · INTEGRATION TESTED** for the server's coast selection and placement data.
**Real client verification is pending.** The sailing schedule, fare, NPCs, deck travel, arrival fade and global streaming distances are unchanged.

## What kept the destination out of view

At Bahamut `e7662c903b85967d9795fb6de17073e6aa261ecd`, the Strait of Merlthor (zone 200) had one route-land actor on each of two decks, 256 yalms apart. The Limsa arrival actor was on the deck **leaving** Limsa. The opposite deck only had the receding Thanalan coast. The Lua table had no Thanalan arrival at all.

The normal actor stream in `src/map/map_runtime_actor_streaming.cpp` admits actors within 50 yalms in X/Z and removes them beyond 60. `ReplayFerryVisuals` in `src/map/map_runtime_ferry.cpp` only replays streamed placements when their class crosses a window boundary. A passenger could never receive the correct destination through that path. Extending draw distance would still leave one coast without an arrival clip.

Each deck now streams one departure actor (5900014) and one arrival actor (5900013). The class controls the wake-up time. The actor's placement name selects the clip in `scripts/data/ferry.lua`. Each replay binds the corresponding coast in `data/zones/strait_of_merlthor/spawns.yaml`.

| Board at | World deck Z | Departure clip `fdot` | Arrival clip `fdin` |
| --- | ---: | --- | --- |
| Gert, Lower Decks | −128 | Limsa 5144/201 | Thanalan 5145/252 |
| Sylviel, Vesper Bay | +128 | Thanalan 5145/252 | Limsa 5144/201 |

For phase `serverTime % 600`, the departure offset is `240 - phase` before 240. Before 360 the arrival actor applies the authored `set0` idle pose, without starting a moving clip. From 360 the arrival offset is `phase - 360`, including when the player first streams the actor partway through the approach. The normal server voyage gives notice at 510 and begins landing at 540. These are scheduler calls and server milestones. The first **visible** frame of land remains unmeasured.

## Evidence and uncertainty

- The retained Lodestone manual in [XIVLegacy retail ferry service research](https://github.com/XIVLegacy/xivl-client-scripts/blob/784fae9983cb91a3367bb1ee0833d2965f6224a6/docs/retail-ferry-service-finding.md), gives Lower Decks (3,5) and Western Thanalan (4,26) as dock map anchors. [A 2010 Japanese guide](https://news.ff14wiki.info/archives/60) gives the earlier Thanalan dock as (5,26). Neither establishes world-space scenery placement. [Maidy's 2012 account](https://sumimarudan.blog7.fc2.com/blog-entry-1042.html) describes fishing on the crossing from Limsa. No frame-accurate approach time was recovered from those sources.
- [XIVLegacy ferry-door scheduler research](https://github.com/XIVLegacy/xivl-decomp/blob/f108e3bbb8073fa862f735644cf0b7cfa311337c/docs/resource/ferry-door-schedulers.md), records the route-land initializer's two phase windows and offsets. Its selector distinguishes 5145 from other values. The input's meaning and the original server's choice of actor by route remain unresolved. The native midstream handler at VA `0x006F3BA0` (RVA `0x002F3BA0`) scales its numeric argument by 1000. Existing server encoding is unchanged.
- Local client `2012.09.19.0001`, executable SHA-256 `9341f2b4567440b310a4d494f5cc5599ca334ba51c8042247317ff466492f2e9`. Inspection with `xivl-tools` at `518d10e1e038e8c57957c1a6d2065ea098a15877` and resource-name checks found **both** aliases on each coast. Region 805 layout 5144 (`0x89ED0001`, SHA-256 `f7670dbeb2a460cbf48b71aa3fffddaed046561c51e003575dd86494dd5f1404`) carries the sea_s0 group and instance 201. Layout 5145 (`0x89ED0000`, SHA-256 `2b009975140742cb1ef1305b20e5201522edb21893d975a89eeca820c6d19707`) carries wil_w0 and instance 252. The group names match the two dock scene families.
- Pairing the clips by coast and deck is a restoration inference. Check the Lower Decks departure particularly carefully in case the client initializer starts a competing animation during zone-in. Verify perspective, clipping, and mutual exclusion before treating the visual as restored. The `bahamut-wiki` checkout at `7458ec9ec7649cc518ea67b4acaaeaeb3dec0fad` had no matching walkthrough text. No quest conditions changed.

### Reconnect idle pose

A disposable retail round trip showed the Limsa destination visibly receding in the forward view after a reverse-direction reconnect at phase 212, despite no arrival scheduler appearing on the wire until phase 360. At 365 the correct `fdin` reset removed the large coastline, after which the same mountain silhouette grew into view. The original uninterrupted outbound crossing passed. The current patch attempts to initialize the arrival coast with its existing `set0` scheduler, leaving departure unchanged. A second actual-client test is required to certify the idle pose and the later approach in both directions.

The exact original layout hashes above match the inspected resources. Using the LYB child references and embedded SCB parser described in [XIVLegacy scheduler research](https://github.com/XIVLegacy/xivl-decomp/blob/f108e3bbb8073fa862f735644cf0b7cfa311337c/docs/resource/limsa-fireworks-scheduler-bindings.md), `set0` resolves as follows:

| Layout/instance | Unit tree | Child | Timeline | SCB offset | SCB length |
| --- | --- | ---: | ---: | ---: | ---: |
| 5145/252 | `0x2220` | `0x2600` | `0x3318` | `0x6A90` | 832 |
| 5144/201 | `0x34A0` | `0x3940` | `0x4C44` | `0x8E50` | 944 |

The instantaneous `LaySetPosClip` sets Y to −4 and scale to `(0.1, 0.1, 0.1)` for `grp_low` in both layouts and additionally `grp_mnt` in 5144. Both `fdin` schedulers contain `LayTransformClip` records with flag `0x44`, which recompute translation and scale across the approach from curve X 0 to 7200. Thus the authored approach overrides the idle transform. `set0` is a four-byte alias addressable by `0xD9`; internal `_hide` and `_show` aliases are longer than its exact four-byte name field. Static resource evidence does not independently establish visibility, so the actual-client open-water/approach replay remains a gate.

## Installation and verification

Fresh databases use the generated seeds. For an existing server, stop the services, deploy the matching scripts and data, and run `python -m tools.dbtool check` against the intended database. Review all pending migrations. Run `python -m tools.dbtool backup`, `python -m tools.dbtool migrate`, then `python -m tools.dbtool check` before restarting. Migration 059 resolves placements by name in public zone 200, preserves installed spawn IDs and rejects conflicting custom rows before changing a coast. No live database was changed during development.

The automated verification covers placement data, server scheduler calls, and migration behavior. The client-side visible timing has not been certified. The Lua cases exercise both directions and the exact phase boundaries; the Python cases exercise fresh placement parity, idempotence and custom-row conflict rejection.

Against upstream develop `2f9abed05e3a5ba403833cd289e5f3bddae19b48`:

| Check | Result |
| --- | --- |
| `python -m unittest src.test.python.ferry_arrival_tests src.test.python.dbtool_tests` | 192 cases passed (6 ferry, 186 dbtool) |
| `python -m tools.codegen.build_zone_spawn_seeds --check` | Generated seeds match |
| Private MariaDB old upstream seed → migration 059 → repeated migration, compared to a second fresh install | One migration applied, repeat made no changes, all four coast rows match by placement name; both databases report ready |
| New Lua regression on original upstream scripts | Fails at phase zero, as expected |
| `BAHAMUT_TEST_SKIP_NATIVE=1 bahamut_test --file 'systems/travel/(ferry\|airship)_paths[.]lua$' --keep-going` | 35 cases passed |
| `BAHAMUT_TEST_SKIP_LUA=1 BAHAMUT_TEST_NATIVE_FILTER='[ferry]' bahamut_test --keep-going` | 29 cases, 1,754 assertions passed |

The headless checks used the candidate's actual Lua files and seeded/migrated data with a previously built compatible test runner (pre-mainhand gathering merge). C++ ferry runtime and ferry tests are unchanged; a complete new-head build remains a CI check. A local Cucumber adapter also executed the new Lua regression (one scenario, three steps passed); the adapter is not part of upstream, so this PR does not add the local tooling.

## Real-client bot checks

Use an unmodified 1.23b client on a disposable test server. There is no calibrated real-client ferry route yet. Use one session per direction.

1. Walk to the dock, interact with Gert or Sylviel and wait for automatic boarding. Establish phase zero from server UTC time, independent of when the departure scene ends. Record the zone, heading and weather. A forced departure would break the relationship with the visual clock.
2. Capture the departing coast looking aft, then turn toward the bow. Hold the camera level and heading fixed through approach. Capture open water before 360 and frames at roughly 360, 390, 480, 510 and 535. Preserve timestamps. Compare silhouettes over time and check that only the destination approaches. Confirm the notice, fade and correct destination dock.
3. Repeat in the other direction. In a separate trial, reconnect during approach and verify the coast resumes at the expected distance. If playback fails, compare the streamed actor, layout/instance pair, plain BG animation and scheduler offset against the table before changing timing or global rendering settings. A matching packet alone cannot certify a visible coastline.
