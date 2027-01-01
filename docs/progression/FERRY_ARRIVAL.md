# Ferry coast visibility in 1.23b

**Direction-class correction · targeted verification** for the server's coast selection and placement data.
**Real client verification of the corrected class pairing is pending.** The sailing schedule, fare, NPCs, deck travel, arrival fade and global streaming distances are unchanged.

## What kept the destination out of view

At upstream develop `2f9abed05e3a5ba403833cd289e5f3bddae19b48`, the Strait of Merlthor (zone 200) had one route-land actor on each of two decks, 256 yalms apart. The Limsa arrival actor was on the deck **leaving** Limsa. The opposite deck only had the receding Thanalan coast. The Lua table had no Thanalan arrival at all.

The normal actor stream in `src/map/map_runtime_actor_streaming.cpp` admits actors within 50 yalms in X/Z and removes them beyond 60. The original `ReplayFerryVisuals` in `src/map/map_runtime_ferry.cpp` only replayed streamed placements when their class crossed a window boundary. A passenger could never receive the correct destination through that path. Extending draw distance would still leave one coast without an arrival clip.

Each deck streams one departing and one arriving coast, **both with the same direction-specific actor class**. The stock client uses the pair of class and bound layout to select its animation. Server wakeups must distinguish the explicit departure and arrival placement roles, not infer them from class. Each replay binds the corresponding coast in `data/zones/strait_of_merlthor/spawns.yaml`.

| Board at | World deck Z | Both actor classes | Departure clip `fdot` | Arrival clip `fdin` |
| --- | ---: | ---: | --- | --- |
| Gert, Lower Decks | −128 | 5900013 | Limsa 5144/201 | Thanalan 5145/252 |
| Sylviel, Vesper Bay | +128 | 5900014 | Thanalan 5145/252 | Limsa 5144/201 |

For phase `serverTime % 600`, the departure offset is `240 - phase` before 240. Neither coast starts a clip at 240–359. From 360 the arrival offset is `phase - 360`, including when the player first streams the actor partway through the approach. The normal server voyage gives notice at 510 and begins landing at 540. These are scheduler calls and server milestones. The corrected visible sequence still needs a real-client check.

## Evidence and uncertainty

- The retained Lodestone manual in [XIVLegacy retail ferry service research](https://github.com/XIVLegacy/xivl-client-scripts/blob/784fae9983cb91a3367bb1ee0833d2965f6224a6/docs/retail-ferry-service-finding.md), gives Lower Decks (3,5) and Western Thanalan (4,26) as dock map anchors. [A 2010 Japanese guide](https://news.ff14wiki.info/archives/60) gives the earlier Thanalan dock as (5,26). Neither establishes world-space scenery placement. [Maidy's 2012 account](https://sumimarudan.blog7.fc2.com/blog-entry-1042.html) describes fishing on the crossing from Limsa. No frame-accurate approach time was recovered from those sources.
- [XIVLegacy ferry-door scheduler research](https://github.com/XIVLegacy/xivl-decomp/blob/f108e3bbb8073fa862f735644cf0b7cfa311337c/docs/resource/ferry-door-schedulers.md) records the two phase windows, but its simplified prose omits the actor-class selector. The exact installed `MapObjShipRouteLand` LPB (SHA-256 `f18f8d6c5b5717108a14ef0a36d01082e8400e7884424731d8a725d69dde6298`, decoded payload SHA-256 `9fdbfe23fa56d493849fd09a83dcb40cfe1c121a47f20a04f703d04702bfc74e`) is pinned by the [retail source coverage manifest](https://github.com/XIVLegacy/xivl-client-scripts/blob/db453b6ab38ec4d3883286033aebd3e5e9cb30a5/manifests/retail_lua_coverage.json). Independent reads of the bytecode (`root/proto0`, PCs 29–50) establish that class 5900013 expects layout 5144 as its departing coast; other classes expect 5145. Matching that layout selects `fdot` before phase 240, otherwise `fdin` at phase 360 or later. The `NpcBaseClass` initializer forwards the actual numeric actor class and route-land layout/instance arguments, so changing roles within a deck by actor class was incorrect. The native midstream handler at VA `0x006F3BA0` scales its numeric argument by 1000.
- Local client `2012.09.19.0001`, executable SHA-256 `9341f2b4567440b310a4d494f5cc5599ca334ba51c8042247317ff466492f2e9`. Inspection with `xivl-tools` at `518d10e1e038e8c57957c1a6d2065ea098a15877` and resource-name checks found **both** aliases on each coast. Region 805 layout 5144 (`0x89ED0001`, SHA-256 `f7670dbeb2a460cbf48b71aa3fffddaed046561c51e003575dd86494dd5f1404`) carries the sea_s0 group and instance 201. Layout 5145 (`0x89ED0000`, SHA-256 `2b009975140742cb1ef1305b20e5201522edb21893d975a89eeca820c6d19707`) carries wil_w0 and instance 252. The group names match the two dock scene families.
- The original server's packet order during an authentic retail ferry voyage remains unestablished: the retained packet corpus contains no coast binding for layouts 5141–5145 or `fdin` / `fdot` packets. The client initializer and resources establish the class/layout selection, not a complete historical server transaction.

### Reproduced reconnect defect and correction

The first tested restoration showed a correct uninterrupted Limsa-to-Vesper crossing and a reverse arrival after reconnect, but the reverse client also showed the Limsa destination receding early before phase 360. Two isolated follow-up experiments (`15cbe3b4`: instantaneous `set0`; `04b2c632`: scheduler-only `fdot` seek at 240) reproduced the same early coast despite the expected server packets. In the former, raw captures 33 (phase 355) and 34 (phase 359) change from a conspicuous receding Limsa coast to open water **before** the arrival scheduler at phase 360; the third experiment also retained that premature coast after reconnect. The screenshots and decoded traces remain in the local test evidence. Neither idle workaround is included in this correction.

The source error was in the initial scene binding: class 5900013 plus layout 5144 is the native **departure** selector even when the server regards that placement as a reverse arrival. This explains the competing locally started `fdot` on the wrong endpoint. The forward departure also had the inverse incorrect pairing. Changing the class of placement 729 to 5900014 and 3487 to 5900013 puts both coast actors on each deck under the same direction class; their layout identifies which is the departing coast. No draw distance, client executable, scheduler names, timing, fare or voyage transition is changed. Corrected visible playback remains a required test, rather than treating the known failed experiments or emitted packets alone as evidence of success.

## Installation and verification

Fresh databases use the generated seeds. For an existing server, stop the services, deploy the matching scripts and data, and run `python -m tools.dbtool check` against the intended database. Review all pending migrations. Run `python -m tools.dbtool backup`, `python -m tools.dbtool migrate`, then `python -m tools.dbtool check` before restarting. Migration 059 resolves placements by name in public zone 200, preserves installed spawn IDs, updates the reviewed class/deck pairs (including the earlier tested draft), and rejects conflicting custom rows before changing a coast. No live database was changed during development.

The automated verification covers placement data, server scheduler calls, and migration behavior. The client-side visible timing has not been certified. The Lua cases exercise both directions and the exact phase boundaries; the Python cases exercise fresh placement parity, idempotence and custom-row conflict rejection.

Against upstream develop `2f9abed05e3a5ba403833cd289e5f3bddae19b48`:

| Check | Result |
| --- | --- |
| `python -m unittest src.test.python.ferry_arrival_tests src.test.python.dbtool_tests` | 195 cases passed (9 ferry, 186 dbtool) |
| `python -m tools.codegen.build_zone_spawn_seeds --check` | Generated seeds match |
| Prior candidate private MariaDB old upstream seed → migration 059 → repeat, compared to a second fresh install | Passed for the earlier pairing; corrected migration is covered by updated Python cases, with a fresh MariaDB/real-client run still required |
| New Lua regression on original upstream scripts | Fails at phase zero, as expected |
| `BAHAMUT_TEST_SKIP_NATIVE=1 bahamut_test --file 'systems/travel/(ferry\|airship)_paths[.]lua$' --keep-going` | 35 cases passed |
| Prior candidate `BAHAMUT_TEST_SKIP_LUA=1 BAHAMUT_TEST_NATIVE_FILTER='[ferry]' bahamut_test --keep-going` | 29 cases, 1,754 assertions passed; corrected native role tests pending |

Earlier headless checks used the previous candidate's Lua files and seeded/migrated data with a compatible pre-mainhand-gathering test runner. They do not verify the corrected native role dispatch; a complete corrected-head build and visual run remain required. A local Cucumber adapter also executed the new Lua regression (one scenario, three steps passed); the adapter is not part of upstream, so this PR does not add the local tooling.

## Real-client bot checks

Use an unmodified 1.23b client on a disposable test server. Use the calibrated real-client ferry route, with independent per-direction evidence and a separate genuine reconnect.

1. Walk to the dock, interact with Gert or Sylviel and wait for automatic boarding. Establish phase zero from server UTC time, independent of when the departure scene ends. Record the zone, heading and weather. A forced departure would break the relationship with the visual clock.
2. Capture the departing coast looking aft, then turn toward the bow. Hold the camera level and heading fixed through approach. Capture open water before 360 and frames at roughly 360, 390, 480, 510 and 535. Preserve timestamps. Compare silhouettes over time and check that only the destination approaches. Confirm the notice, fade and correct destination dock.
3. Repeat in the other direction. In separate trials, reconnect during open-water transit and approach, and verify that the destination stays absent before its window and resumes at the expected distance afterwards. If playback fails, compare the streamed actor, layout/instance pair, plain BG animation and scheduler offset against the table before changing timing or global rendering settings. A matching packet alone cannot certify a visible coastline.
