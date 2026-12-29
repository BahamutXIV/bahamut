"""Focused checks for zone-owned monster population authoring and seed data."""

from __future__ import annotations

import collections
from functools import lru_cache
import importlib.util
import json
import pathlib
import re
import sys
import tempfile
import unittest

import yaml

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT))

# Source projection captured from data/scene_battle_spawns.yaml.
PINNED_SCENE_CONTENT_AREA_ROWS = (
    (128, range(128000, 128010), "SimpleContentMan0l101", 0),
    (150, range(150000, 150009), "SimpleContentMan0g101", 0),
    (153, range(153000, 153008), "SimpleContentMan2g001", 0),
    (166, range(166000, 166005), "SimpleContent30010", 0),
    (170, range(170000, 170010), "SimpleContentMan0u102", 0),
    (170, range(170010, 170024), "SimpleContentMan2u001", 0),
    (184, range(184000, 184003), "SimpleContent30079", 0),
    (192, range(192000, 192002), "SimpleContentMan2l001", 0),
    (193, range(193000, 193005), "SimpleContent30002", 0),
    (209, range(209000, 209001), "SimpleContentMan0u101", 0),
)

from tools.ci.sanity_checks import sql as sql_sanity  # noqa: E402
from tools.codegen.common import load_yaml  # noqa: E402


SPAWN_COLUMNS = (
    "id",
    "actor_class_id",
    "unique_id",
    "zone_id",
    "private_area_name",
    "private_area_level",
    "position_x",
    "position_y",
    "position_z",
    "rotation",
    "actor_state",
    "animation_id",
    "custom_display_name",
)
SQL_ESCAPES = {
    "0": "\0",
    "b": "\b",
    "n": "\n",
    "r": "\r",
    "t": "\t",
    "Z": "\x1a",
}


def _decode_sql_string(token: str) -> str:
    raw = token[1:-1]
    output: list[str] = []
    index = 0
    while index < len(raw):
        if raw[index] == "\\" and index + 1 < len(raw):
            output.append(SQL_ESCAPES.get(raw[index + 1], raw[index + 1]))
            index += 2
        elif raw[index : index + 2] == "''":
            output.append("'")
            index += 2
        else:
            output.append(raw[index])
            index += 1
    return "".join(output)


def _split_values(text: str) -> list[str]:
    tokens: list[str] = []
    token_start = 0
    quoted = False
    index = 0
    while index < len(text):
        char = text[index]
        if quoted and char == "\\":
            index += 2
            continue
        if char == "'":
            if quoted and text[index + 1 : index + 2] == "'":
                index += 2
                continue
            quoted = not quoted
        elif not quoted and char == ",":
            tokens.append(text[token_start:index].strip())
            token_start = index + 1
        index += 1
    tokens.append(text[token_start:].strip())
    return tokens


@lru_cache(maxsize=None)
def _seed_rows(table: str) -> tuple[tuple[object, ...], ...]:
    """Parse the single-row INSERT statements of sql/<table>.sql."""
    lines = (ROOT / "sql" / f"{table}.sql").read_text(encoding="utf-8").splitlines()
    variables: dict[str, object] = {}
    for line in lines:
        match = re.fullmatch(r"SET\s+(@\w+)\s*=\s*(.+);", line.strip())
        if match is None:
            continue
        token = match.group(2).strip()
        if token.upper() == "NULL":
            variables[match.group(1)] = None
        elif token.startswith("'") and token.endswith("'"):
            variables[match.group(1)] = _decode_sql_string(token)
        else:
            variables[match.group(1)] = int(token)
    starts = (f"INSERT INTO `{table}` VALUES ", f"INSERT INTO {table} VALUES ")
    rows: list[tuple[object, ...]] = []
    for line in lines:
        if not line.startswith(starts):
            continue
        text = line.split("VALUES", 1)[1].strip()
        parsed: list[object] = []
        for token in _split_values(text[1:-2]):
            if token.upper() == "NULL":
                parsed.append(None)
            elif token.startswith("'") and token.endswith("'"):
                parsed.append(_decode_sql_string(token))
            elif token in variables:
                parsed.append(variables[token])
            elif re.fullmatch(r"-?\d+", token):
                parsed.append(int(token))
            else:
                parsed.append(float(token))
        rows.append(tuple(parsed))
    if not rows:
        raise RuntimeError(f"sql/{table}.sql has no INSERT rows")
    return tuple(rows)


def _gate_identity(spawn: dict, quest_id: int) -> tuple:
    return (
        spawn["unique_id"],
        spawn["actor_class_id"],
        spawn["zone_id"],
        spawn["private_area_name"],
        spawn["private_area_level"],
        quest_id,
    )


class IncomingSqlOwnerIntegrationTests(unittest.TestCase):
    @staticmethod
    def _spawns() -> list[dict]:
        return [
            dict(zip(SPAWN_COLUMNS, row)) for row in _seed_rows("actor_spawn_locations")
        ]

    def _assert_spawn(self, row: dict, expected: dict) -> None:
        for column, value in expected.items():
            if isinstance(value, float):
                self.assertAlmostEqual(row[column], value, places=3, msg=column)
            else:
                self.assertEqual(row[column], value, column)

    def _assert_entry_trigger(
        self,
        unique_id: str,
        zone_id: int,
        position: tuple[float, float, float],
        rotation: float,
        stale_class: int,
        stale_unique_id: str | None = None,
    ) -> None:
        placed = self._spawns()
        self.assertFalse(
            [
                row
                for row in placed
                if row["actor_class_id"] == stale_class
                and stale_unique_id in (None, row["unique_id"])
            ]
        )
        matches = [
            row
            for row in placed
            if (row["actor_class_id"], row["unique_id"], row["zone_id"])
            == (1090008, unique_id, zone_id)
        ]
        self.assertEqual(len(matches), 1)
        self._assert_spawn(
            matches[0],
            {
                "private_area_name": "",
                "private_area_level": 0,
                "position_x": position[0],
                "position_y": position[1],
                "position_z": position[2],
                "rotation": rotation,
                "actor_state": 0,
                "animation_id": 0,
                "custom_display_name": None,
            },
        )

    def test_limsa_opening_private_rows_keep_quest_actor_identities(self):
        columns = SPAWN_COLUMNS
        rows_by_id = {
            row[columns.index("id")]: row for row in _seed_rows("actor_spawn_locations")
        }
        expected = {
            835: (1000444, "Undignified_Adventurer"),
            836: (1000438, "Well_Traveled_Merchant"),
            837: (1000447, "Voluptuous_Vixen"),
            838: (1000450, "Lanky_Traveler"),
            839: (1000151, "Hob"),
            840: (1000260, "Pearly_Toothed_Porter"),
            841: (1000264, "Pasty_Faced_Adventurer"),
            842: (1000261, "Muscle_Bound_Deckhand"),
            843: (1500004, "Gert"),
            844: (1500005, "Lorhzant"),
            846: (1290002, "Privatearea_Exit"),
        }
        for row_id, (actor_class_id, unique_id) in expected.items():
            row = rows_by_id[row_id]
            self.assertEqual(
                row[columns.index("actor_class_id")],
                actor_class_id,
                f"Limsa opening row {row_id} actor class changed",
            )
            self.assertEqual(
                row[columns.index("unique_id")],
                unique_id,
                f"Limsa opening row {row_id} unique id changed",
            )
            self.assertEqual(
                tuple(
                    row[columns.index(column)]
                    for column in ("zone_id", "private_area_name", "private_area_level")
                ),
                (230, "PrivateAreaMasterPast", 1),
            )

    def test_court_triggers_keep_authored_scopes_and_positions(self):
        columns = SPAWN_COLUMNS
        rows = [dict(zip(columns, row)) for row in _seed_rows("actor_spawn_locations")]
        # These triggers drive the guild drill, stage, and Gate of Nald legs.
        expected = {
            "Man0u1_Stairs_Trig": (
                1090286,
                209,
                "PrivateAreaMasterPast",
                6,
                -177.756,
                193.200,
                208.163,
                -3.134,
            ),
            "Man0u1_Stage_Trig": (
                1090288,
                209,
                "",
                0,
                -90.338,
                196.113,
                323.454,
                -1.910,
            ),
            "Gate_Trig": (
                1090285,
                170,
                "",
                0,
                -34.540,
                183.000,
                -68.880,
                0.000,
            ),
        }
        fields = (
            "actor_class_id",
            "zone_id",
            "private_area_name",
            "private_area_level",
            "position_x",
            "position_y",
            "position_z",
            "rotation",
        )
        for unique_id, values in expected.items():
            with self.subTest(unique_id=unique_id):
                matches = [row for row in rows if row["unique_id"] == unique_id]
                self.assertEqual(len(matches), 1)
                self.assertEqual(tuple(matches[0][field] for field in fields), values)

    def test_quest_gate_seed_binds_only_declared_placements(self):
        spawn_columns = SPAWN_COLUMNS
        spawns = {
            row[spawn_columns.index("id")]: dict(zip(spawn_columns, row))
            for row in _seed_rows("actor_spawn_locations")
        }
        gates = [
            (spawn_id, quest_id)
            for spawn_id, quest_id in _seed_rows("actor_spawn_quest_gates")
        ]
        # The ten below are the Com0g6 echo and Com0l6/Com0u6 landing gates.
        self.assertEqual(len(gates), 153)
        declared = [
            (3243, 111406),
            (3244, 111806),
            (3246, 111806),
            (3257, 111606),
            (3259, 111606),
            (3393, 111806),
            (3394, 111806),
            (3395, 111806),
            (3396, 111806),
            (3397, 111806),
        ]
        self.assertLessEqual(set(declared), set(gates))
        quests = load_yaml(ROOT / "data" / "quests.yaml")
        quest_table = quests["quests"]
        for _spawn_id, quest_id in gates:
            self.assertIn(str(quest_id), quest_table)
        for spawn_id in (3257, 3259):
            spawn = spawns[spawn_id]
            self.assertEqual(
                (
                    spawn["zone_id"],
                    spawn["private_area_name"],
                    spawn["private_area_level"],
                ),
                (206, "PrivateAreaMasterPast", 0),
            )
        self.assertEqual(
            sorted(spawns[spawn_id]["unique_id"] for spawn_id, _ in declared),
            [
                "Com0g6_Cid",
                "Com0g6_Lewin",
                "Com0l6_Cid_Landing",
                "Com0u6_Cid_Landing",
                "Com0u6_Ebolaff",
                "Com0u6_Goodife",
                "Com0u6_Jijina",
                "Com0u6_Saelbmoht",
                "Com0u6_Stangyth",
                "Com0u6_Violenne",
            ],
        )

    def test_transport_attendants_register_their_scene_notice(self):
        classes = {row[0]: row for row in _seed_rows("actor_class")}
        scenes = {
            "ferryTravel": (1001291, 1500004, 1500109),
            "airshipTravel": (1500003, 1500055, 1500056, 1500207, 1500208, 1500209),
        }
        for scene, class_ids in scenes.items():
            for class_id in class_ids:
                notices = json.loads(classes[class_id][4])["noticeEventConditions"]
                by_name = {notice["conditionName"]: notice for notice in notices}
                # The second byte selects the Block leaf, which the delegated scene call needs.
                self.assertEqual(by_name[scene]["unknown2"], 0, class_id)
                self.assertIn("noticeEvent", by_name, class_id)

    def test_aetheryte_parent_and_mining_point_push_circles(self):
        classes = {row[0]: row for row in _seed_rows("actor_class")}
        # Class ids, pushCommand notice, circle radius, circle height.
        expected = (
            (range(1280061, 1280067), (4, 0), 10.0, None),
            (range(1200052, 1200058), (6, 0), 3.0, 30.0),
            (range(1280067, 1280068), (4, 0), 3.0, 10.0),
        )
        for class_ids, notice, radius, height in expected:
            for class_id in class_ids:
                conditions = json.loads(classes[class_id][4])
                notices = {
                    entry["conditionName"]: (entry["unknown1"], entry["unknown2"])
                    for entry in conditions["noticeEventConditions"]
                }
                self.assertEqual(notices.get("pushCommand"), notice, class_id)
                circles = {
                    entry["conditionName"]: (
                        float(entry["radius"]),
                        float(entry["height"]) if "height" in entry else None,
                        entry["outwards"],
                    )
                    for entry in conditions.get("pushWithCircleEventConditions", [])
                }
                self.assertEqual(
                    circles,
                    {
                        "pushCommandIn": (radius, height, "false"),
                        "pushCommandOut": (radius, height, "true"),
                    },
                    class_id,
                )

    def test_invisible_push_trigger_class_starts_disabled(self):
        classes = {row[0]: row for row in _seed_rows("actor_class")}
        trigger = classes[1090008]
        self.assertIn('"pushDefault"', trigger[4])
        self.assertIn('"isEnabled":"false"', trigger[4])

    def test_quest_push_classes_ship_disarmed(self):
        # A circle the class ships enabled fires for every player and freezes the
        # client on an unrouted round trip. Only a quest phase row arms it.
        classes = {row[0]: row for row in _seed_rows("actor_class")}
        registry = load_yaml(ROOT / "data" / "quest_enpc_conditions.yaml")
        # Left armed on purpose: private-area exit fences, blockers whose
        # placements the registry does not name, a talk NPC, and unrouted exits.
        armed_allowed = {1000042, 1001652, 1090025, 1090372, 1090386, 1290002}
        armed = []
        for entry in registry["entries"]:
            class_id = entry["actorClassId"]
            if (
                not isinstance(class_id, int)
                or class_id in armed_allowed
                or class_id not in classes
                or entry.get("pushEnabledByDefault")
                or not entry.get("pushWithCircleEventConditions")
            ):
                continue
            conditions = json.loads(classes[class_id][4] or "{}")
            if any(
                str(circle.get("isEnabled", True)).lower() != "false"
                for circle in conditions.get("pushWithCircleEventConditions", [])
            ):
                armed.append(class_id)
        self.assertEqual(armed, [])

    def test_disarmed_quest_push_spawns_are_named_by_the_registry(self):
        # The quest overlay arms only spawns the registry names by unique id, so an
        # unnamed spawn of a disarmed class never arms and its push stays dead.
        registry = load_yaml(ROOT / "data" / "quest_enpc_conditions.yaml")
        names: dict[int, set[str]] = {}
        for entry in registry["entries"]:
            if isinstance(entry["actorClassId"], int):
                names.setdefault(entry["actorClassId"], set()).update(
                    [entry["uniqueId"], *entry.get("altUniqueIds", [])]
                )
        quest_push_classes = {
            1090001,
            1090003,
            1090004,
            1090006,
            1090007,
            1090046,
            1090082,
            1090085,
            1090086,
            1090087,
            1090170,
            1090171,
            1090172,
            1090173,
            1090174,
            1090175,
            1090200,
            1090201,
            1090202,
            1090203,
            1090204,
            1099047,
        }
        # No quest section or phase row routes these placements' push.
        unrouted = {
            "Man0g1_S065_Escort_End_Trigger",
            "Man0u1_Escort_Trigg",
            "Man0u1_Escort_Trigger_Outside",
            "Man0l1_Push_Limsa_Entrance_Inside",
            "Trigger_Bsm_Arm",
            "Etc5g1_Push_Acorn",
            "Etc5l1_Push_Cave",
            "Etc5u1_Push_Coliseum",
        }
        unnamed = []
        for row in _seed_rows("actor_spawn_locations"):
            spawn = dict(zip(SPAWN_COLUMNS, row))
            class_id = spawn["actor_class_id"]
            if (
                class_id in quest_push_classes
                and spawn["unique_id"] not in names.get(class_id, set())
                and spawn["unique_id"] not in unrouted
            ):
                unnamed.append((class_id, spawn["unique_id"]))
        self.assertEqual(unnamed, [])

    def test_open_gate_is_bound_to_its_map_object(self):
        spawn_columns = SPAWN_COLUMNS
        gates = [
            dict(zip(spawn_columns, row))
            for row in _seed_rows("actor_spawn_locations")
            if row[spawn_columns.index("unique_id")] == "Man0g1_Open_Gridania_Gate"
        ]
        self.assertEqual([gate["id"] for gate in gates], [3224])
        replays = {row[0]: row[1:] for row in _seed_rows("spawn_actor_replays")}
        self.assertEqual(replays[3224], (1, 321, 2937, 0))

    def test_escort_start_trigger_has_a_single_placement(self):
        columns = SPAWN_COLUMNS
        rows = [
            dict(zip(columns, row))
            for row in _seed_rows("actor_spawn_locations")
            if row[columns.index("actor_class_id")] == 1090202
            and row[columns.index("private_area_name")] == ""
        ]
        # Every public placement streams a minimap "!" for the same trigger.
        self.assertEqual(len(rows), 1)
        self.assertEqual(
            (rows[0]["id"], rows[0]["zone_id"], rows[0]["unique_id"]),
            (2710, 150, "Man0g1_Gate_Trig"),
        )

    def test_placed_quest_talkers_register_their_talk_condition(self):
        # The quest overlay only enables a registry talk condition, and the
        # client opens no talk for a name the spawn never registered.
        classes = {row[0]: row for row in _seed_rows("actor_class")}
        class_column = SPAWN_COLUMNS.index("actor_class_id")
        placed = {row[class_column] for row in _seed_rows("actor_spawn_locations")}
        registry = load_yaml(ROOT / "data" / "quest_enpc_conditions.yaml")
        header = (ROOT / "src/map/actor/quest_enpc_registry.h").read_text(
            encoding="utf-8"
        )
        named_ids = {
            name: int(value)
            for name, value in re.findall(
                r"constexpr std::uint32_t (\w+)\s*=\s*(\d+);", header
            )
        }
        untalkable = []
        for entry in registry["entries"]:
            class_id = entry["actorClassId"]
            class_id = named_ids[class_id] if isinstance(class_id, str) else class_id
            wanted = {
                condition["conditionName"]
                for condition in entry.get("talkEventConditions", [])
            }
            if not wanted or class_id not in placed:
                continue
            conditions = classes[class_id][4]
            registered = {
                condition["conditionName"]
                for condition in (
                    json.loads(conditions).get("talkEventConditions", [])
                    if conditions
                    else []
                )
            }
            if wanted - registered:
                untalkable.append(class_id)
        # Grand Company quest talkers whose classes still register no talk condition.
        self.assertEqual(
            sorted(set(untalkable)),
            [1000020],
        )

    def test_com0u5_seed_shape(self):
        columns = SPAWN_COLUMNS
        placed = [
            dict(zip(columns, row)) for row in _seed_rows("actor_spawn_locations")
        ]
        by_unique_id = {row["unique_id"]: row for row in placed}
        for stale_class, unique_id, zone_id, position in (
            (1099529, "Com0u5_Battle_Entry", 172, (-2166.42, 14.394, -426.45)),
            (1099530, "Com0u5_Royal_Promenade", 209, (-105.3, 222.01, 194.83)),
        ):
            with self.subTest(unique_id=unique_id):
                self._assert_spawn(
                    by_unique_id[unique_id],
                    {
                        "actor_class_id": 1090008,
                        "zone_id": zone_id,
                        "private_area_name": "",
                        "private_area_level": 0,
                        "position_x": position[0],
                        "position_y": position[1],
                        "position_z": position[2],
                        "rotation": 0.0,
                    },
                )
                self.assertFalse(
                    [r for r in placed if r["actor_class_id"] == stale_class]
                )

        registry = load_yaml(ROOT / "data" / "quest_enpc_conditions.yaml")["entries"]
        trigger_entry = next(e for e in registry if e["actorClassId"] == 1090008)
        self.assertTrue(
            {"Com0u5_Battle_Entry", "Com0u5_Royal_Promenade"}
            <= set(trigger_entry["altUniqueIds"])
        )
        self.assertFalse(
            [e for e in registry if e["actorClassId"] in (1099529, 1099530)]
        )
        # Every Com0u5 instance copy resolves through its class's registry entry.
        aliases = {
            alias
            for entry in registry
            for alias in [entry.get("uniqueId"), *entry.get("altUniqueIds", [])]
        }
        instance_rows = [
            row
            for row in placed
            if row["unique_id"].startswith("Com0u5_") and row["private_area_name"]
        ]
        self.assertEqual(
            sorted(
                row["unique_id"]
                for row in instance_rows
                if row["actor_class_id"] != 1290002 and row["unique_id"] not in aliases
            ),
            [],
        )

        seeded_areas = {tuple(row[1:]) for row in _seed_rows("zone_private_areas")}
        area_rows = (
            (
                172,
                "/Area/PrivateArea/PrivateAreaMasterPast",
                "PrivateAreaMasterPast",
                6,
                68,
                0,
                0,
            ),
            (
                209,
                "/Area/PrivateArea/PrivateAreaMasterPast",
                "PrivateAreaMasterPast",
                12,
                66,
                0,
                0,
            ),
        )
        for row in area_rows:
            self.assertIn(row, seeded_areas)
        keys = {(row[0], row[2], row[3]) for row in area_rows}
        self.assertEqual(
            {
                (row["zone_id"], row["private_area_name"], row["private_area_level"])
                for row in instance_rows
            },
            keys,
        )
        # Each instance seeds one fence, and its cast stands inside the
        # 30-yalm caution circle of @NOTICE_EXIT_CAUTION_RADIUS_40_30.
        for key in keys:
            with self.subTest(area=key):
                cast = [
                    row
                    for row in placed
                    if (
                        row["zone_id"],
                        row["private_area_name"],
                        row["private_area_level"],
                    )
                    == key
                ]
                fences = [row for row in cast if row["actor_class_id"] == 1290002]
                self.assertEqual(len(fences), 1)
                fence = fences[0]
                for row in cast:
                    distance = (
                        (row["position_x"] - fence["position_x"]) ** 2
                        + (row["position_z"] - fence["position_z"]) ** 2
                    ) ** 0.5
                    self.assertLess(distance, 30.0, row["unique_id"])

        # Rotation and motion pack per Promenade mark; 1031 is the standing
        # arms-crossed idle (era wiki, Populace Animation IDs).
        promenade_marks = {
            "Com0u5_Thancred_Final": (0.339, 0),
            "Com0u5_Sophiane": (-0.303, 0),
            "Com0u5_Blanhylt": (1.325, 1031),
            "Com0u5_Aleyn": (-0.253, 0),
            "Com0u5_Ufhiroh": (-0.273, 0),
            "Com0u5_Sedodo": (-0.262, 0),
        }
        for unique_id, (rotation, animation_id) in promenade_marks.items():
            with self.subTest(mark=unique_id):
                row = by_unique_id[unique_id]
                self.assertAlmostEqual(row["rotation"], rotation, places=3)
                self.assertEqual(row["animation_id"], animation_id)

    def test_gate_and_replay_rows_reference_seeded_spawns(self):
        spawn_ids = {row[0] for row in _seed_rows("actor_spawn_locations")}
        for table in ("actor_spawn_quest_gates", "spawn_actor_replays"):
            for row in _seed_rows(table):
                with self.subTest(table=table, spawn_id=row[0]):
                    self.assertIn(row[0], spawn_ids)

    def test_quest_gate_seed_identities_match_one_placement(self):
        spawns = {row["id"]: row for row in self._spawns()}
        gate_rows = _seed_rows("actor_spawn_quest_gates")
        # The gate table keys on the pair, so a repeated seed row fails setup.
        self.assertEqual(len(set(map(tuple, gate_rows))), len(gate_rows))
        quests = load_yaml(ROOT / "data" / "quests.yaml")
        for spawn_id, quest_id in gate_rows:
            gate = _gate_identity(spawns[spawn_id], quest_id)
            with self.subTest(unique_id=gate[0], zone=gate[2]):
                matches = [
                    other
                    for other, spawn in spawns.items()
                    if _gate_identity(spawn, quest_id)[:5] == gate[:5]
                ]
                self.assertEqual(len(matches), 1)
                self.assertIn(str(quest_id), quests["quests"])

    def test_com0u6_seed_shape(self):
        columns = SPAWN_COLUMNS
        placed = [
            dict(zip(columns, row)) for row in _seed_rows("actor_spawn_locations")
        ]
        by_unique_id = {row["unique_id"]: row for row in placed}
        landing = "PrivateAreaMasterPast"
        # actor_class_id, unique_id, zone_id, area, level, x, y, z, rotation,
        # actor_state, animation_id, custom_display_name
        expected = (
            (1090008, "Com0u6_Battle_Entry", 172, "", 0)
            + (-1597.000, 55.710, 251.000, 0.000, 0, 0, None),
            (1001731, "Com0u6_Ebolaff", 209, landing, 13)
            + (-110.000, 271.000, 160.000, -2.703, 0, 0, None),
            (1001572, "Com0u6_Cid_Landing", 209, landing, 13)
            + (-115.000, 271.000, 153.000, -2.785, 0, 0, None),
            (1001733, "Com0u6_Jijina", 209, landing, 13)
            + (-107.500, 271.000, 157.000, -0.695, 0, 0, None),
            (1001732, "Com0u6_Saelbmoht", 209, landing, 13)
            + (-112.000, 271.000, 156.500, 0.519, 0, 0, None),
            (1001754, "Com0u6_Violenne", 209, landing, 13)
            + (-108.000, 271.000, 163.000, -2.554, 0, 0, None),
            (1500208, "Com0u6_Stangyth", 209, landing, 13)
            + (-121.950, 271.200, 158.420, -2.950, 0, 0, None),
            (1001717, "Com0u6_Goodife", 209, landing, 13)
            + (-116.350, 271.200, 163.860, 1.800, 0, 1056, None),
        )
        float_columns = ("position_x", "position_y", "position_z", "rotation")
        for target in expected:
            with self.subTest(unique_id=target[1]):
                row = by_unique_id[target[1]]
                for column, value in zip(SPAWN_COLUMNS[1:], target):
                    if column in float_columns:
                        self.assertAlmostEqual(row[column], value, places=3)
                    else:
                        self.assertEqual(row[column], value)
        self.assertNotIn("Com0u6_Ironworks_Engineer", by_unique_id)
        self.assertFalse([r for r in placed if r["actor_class_id"] == 1099523])
        # X/Z of E'bolaff, the battle entry and Cid are client quest markers
        # 11170501, 11170504 and 11170505 (xivl-client-data:docs/quest-marker-rows.md).
        markers = {
            "Com0u6_Ebolaff": (-110.0, 160.0),
            "Com0u6_Battle_Entry": (-1597.0, 251.0),
            "Com0u6_Cid_Landing": (-115.0, 153.0),
        }
        for unique_id, (x, z) in markers.items():
            row = by_unique_id[unique_id]
            self.assertEqual((row["position_x"], row["position_z"]), (x, z))

        registry = load_yaml(ROOT / "data" / "quest_enpc_conditions.yaml")["entries"]
        trigger_entry = next(e for e in registry if e["actorClassId"] == 1090008)
        self.assertIn("Com0u6_Battle_Entry", trigger_entry["altUniqueIds"])
        self.assertFalse([e for e in registry if e["actorClassId"] == 1099523])
        # Every Com0u6 instance row resolves through its own class's entry.
        aliases = {}
        for entry in registry:
            aliases.setdefault(entry["actorClassId"], set()).update(
                [entry.get("uniqueId"), *entry.get("altUniqueIds", [])]
            )
        instance_rows = [
            row
            for row in placed
            if row["unique_id"].startswith("Com0u6_") and row["private_area_name"]
        ]
        self.assertEqual(len(instance_rows), 7)
        self.assertEqual(
            sorted(
                row["unique_id"]
                for row in instance_rows
                if row["unique_id"] not in aliases.get(row["actor_class_id"], ())
            ),
            [],
        )

        seeded_areas = {tuple(row[1:]) for row in _seed_rows("zone_private_areas")}
        self.assertIn(
            (
                209,
                "/Area/PrivateArea/PrivateAreaMasterPast",
                "PrivateAreaMasterPast",
                13,
                66,
                0,
                0,
            ),
            seeded_areas,
        )
        self.assertEqual(
            {
                (row["zone_id"], row["private_area_name"], row["private_area_level"])
                for row in instance_rows
            },
            {(209, "PrivateAreaMasterPast", 13)},
        )

        spawns = {row["id"]: row for row in placed}
        seeded = [
            _gate_identity(spawns[spawn_id], quest_id)
            for spawn_id, quest_id in _seed_rows("actor_spawn_quest_gates")
        ]
        gates = tuple(
            (unique_id, class_id, 209, "PrivateAreaMasterPast", 13, 111806)
            for unique_id, class_id in (
                ("Com0u6_Ebolaff", 1001731),
                ("Com0u6_Cid_Landing", 1001572),
                ("Com0u6_Jijina", 1001733),
                ("Com0u6_Saelbmoht", 1001732),
                ("Com0u6_Violenne", 1001754),
                ("Com0u6_Stangyth", 1500208),
                ("Com0u6_Goodife", 1001717),
            )
        ) + (("Com0l6_Cid_Landing", 1001572, 133, "", 0, 111406),)
        self.assertLessEqual(set(gates), set(seeded))
        # The Battle Entry trigger is the only other Know Your Enemy gate.
        self.assertEqual(
            [
                gate
                for gate in seeded
                if gate not in gates
                and (gate[5] == 111806 or gate[0] == "Com0l6_Cid_Landing")
            ],
            [("Com0u6_Battle_Entry", 1090008, 172, "", 0, 111806)],
        )

        actorclass = {row[0]: row for row in _seed_rows("actor_class")}
        for row in instance_rows:
            self.assertTrue(actorclass[row["actor_class_id"]][1], row["unique_id"])

    def test_com0g1_urianger_trigger_seed(self):
        self._assert_entry_trigger(
            "Com0g1_Urianger_Trigger",
            154,
            (1195.693, 0.076, 1090.484),
            1.428,
            1500314,
            "Gc_1500314",
        )

    def test_com0l4_battle_entry_seed(self):
        # X/Z is client quest marker 11150301 (xivl-client-data:docs/quest-marker-rows.md).
        self._assert_entry_trigger(
            "Com0l4_Battle_Entry", 130, (983.92, 64.457, -1566.65), 0.0, 1099511
        )
        registry = load_yaml(ROOT / "data" / "quest_enpc_conditions.yaml")["entries"]
        trigger_entry = next(e for e in registry if e["actorClassId"] == 1090008)
        self.assertIn("Com0l4_Battle_Entry", trigger_entry["altUniqueIds"])
        self.assertFalse([e for e in registry if e["actorClassId"] == 1099511])

    def test_com0l4_glade_seed_shape(self):
        columns = SPAWN_COLUMNS
        placed = [
            dict(zip(columns, row)) for row in _seed_rows("actor_spawn_locations")
        ]
        by_unique_id = {row["unique_id"]: row for row in placed}
        # X/Z is client quest marker 11150304 (xivl-client-data:docs/quest-marker-rows.md).
        entry = by_unique_id["Com0l4_Glade_Entry"]
        self.assertEqual(
            (entry["actor_class_id"], entry["zone_id"], entry["private_area_name"]),
            (1090008, 145, ""),
        )
        self.assertAlmostEqual(entry["position_x"], 1350.38, places=3)
        self.assertAlmostEqual(entry["position_z"], 1351.41, places=3)
        # Ebrelnaux stands only inside the instance.
        self.assertEqual(
            [
                (row["id"], row["private_area_name"], row["private_area_level"])
                for row in placed
                if row["actor_class_id"] == 1060011
            ],
            [(3230, "PrivateAreaMasterPast", 1)],
        )

        registry = load_yaml(ROOT / "data" / "quest_enpc_conditions.yaml")["entries"]
        trigger_entry = next(e for e in registry if e["actorClassId"] == 1090008)
        self.assertIn("Com0l4_Glade_Entry", trigger_entry["altUniqueIds"])
        aliases = {}
        for registry_entry in registry:
            aliases.setdefault(registry_entry["actorClassId"], set()).update(
                [
                    registry_entry.get("uniqueId"),
                    *registry_entry.get("altUniqueIds", []),
                ]
            )
        glade = (145, "PrivateAreaMasterPast", 1)
        instance_rows = [
            row
            for row in placed
            if (row["zone_id"], row["private_area_name"], row["private_area_level"])
            == glade
        ]
        self.assertEqual(
            sorted(row["unique_id"] for row in instance_rows),
            [
                "Com0l4_Aergfloh",
                "Com0l4_Glade_Privarea_Exit",
                "Com0l4_Nymiene",
                "Gc_1060011",
            ],
        )
        # The fence is scenery, not a quest ENpc.
        cast_rows = [row for row in instance_rows if row["actor_class_id"] != 1290002]
        self.assertEqual(
            sorted(
                row["unique_id"]
                for row in cast_rows
                if row["unique_id"] not in aliases.get(row["actor_class_id"], ())
            ),
            [],
        )

        seeded_areas = {tuple(row[1:]) for row in _seed_rows("zone_private_areas")}
        self.assertIn(
            (
                145,
                "/Area/PrivateArea/PrivateAreaMasterPast",
                "PrivateAreaMasterPast",
                1,
                55,
                0,
                0,
            ),
            seeded_areas,
        )
        actorclass = {row[0]: row for row in _seed_rows("actor_class")}
        self.assertEqual(
            sorted(row["actor_class_id"] for row in cast_rows),
            sorted((1060011, 1001578, 1001579)),
        )
        for row in cast_rows:
            self.assertTrue(actorclass[row["actor_class_id"]][1], row["unique_id"])

        # The cast and the landing at the walk-in post stand inside the
        # fence's caution circle.
        fence = by_unique_id["Com0l4_Glade_Privarea_Exit"]
        caution = 30.0
        points = [
            (row["unique_id"], row["position_x"], row["position_z"])
            for row in cast_rows
        ] + [("landing", entry["position_x"], entry["position_z"])]
        for name, x, z in points:
            distance = (
                (x - fence["position_x"]) ** 2 + (z - fence["position_z"]) ** 2
            ) ** 0.5
            self.assertLess(distance, caution, name)

    def test_com0l5_seed_shape(self):
        columns = SPAWN_COLUMNS
        placed = [
            dict(zip(columns, row)) for row in _seed_rows("actor_spawn_locations")
        ]
        by_unique_id = {row["unique_id"]: row for row in placed}
        # X/Z is client quest marker 11150401 (xivl-client-data:docs/quest-marker-rows.md).
        entry = by_unique_id["Com0l5_Battle_Entry"]
        self._assert_spawn(
            entry,
            {
                "actor_class_id": 1090008,
                "zone_id": 130,
                "private_area_name": "",
                "private_area_level": 0,
                "position_x": 669.0,
                "position_y": 49.584,
                "position_z": -606.0,
                "rotation": 0.0,
            },
        )
        # The synthetic entry and Bridge exit classes are not placed.
        self.assertFalse(
            [row for row in placed if row["actor_class_id"] in (1099524, 1099532)]
        )
        self.assertFalse(
            [
                row
                for row in placed
                if row["unique_id"].startswith("Com0l5_") and row["zone_id"] == 134
            ]
        )

        registry = load_yaml(ROOT / "data" / "quest_enpc_conditions.yaml")["entries"]
        trigger_entry = next(e for e in registry if e["actorClassId"] == 1090008)
        self.assertIn("Com0l5_Battle_Entry", trigger_entry["altUniqueIds"])
        self.assertFalse(
            [e for e in registry if e["actorClassId"] in (1099524, 1099532)]
        )
        aliases = {}
        for registry_entry in registry:
            aliases.setdefault(registry_entry["actorClassId"], set()).update(
                [
                    registry_entry.get("uniqueId"),
                    *registry_entry.get("altUniqueIds", []),
                ]
            )

        seeded_areas = {tuple(row[1:]) for row in _seed_rows("zone_private_areas")}
        clearing = (130, "PrivateAreaMasterPast", 1)
        bridge = (140, "PrivateAreaMasterPast", 1)
        for row in (
            (
                130,
                "/Area/PrivateArea/PrivateAreaMasterPast",
                "PrivateAreaMasterPast",
                1,
                53,
                0,
                0,
            ),
            (
                140,
                "/Area/PrivateArea/PrivateAreaMasterPast",
                "PrivateAreaMasterPast",
                1,
                59,
                0,
                0,
            ),
        ):
            self.assertIn(row, seeded_areas)
        instance_rows = {
            key: [
                row
                for row in placed
                if (
                    row["zone_id"],
                    row["private_area_name"],
                    row["private_area_level"],
                )
                == key
            ]
            for key in (clearing, bridge)
        }
        self.assertEqual(
            sorted(row["unique_id"] for row in instance_rows[clearing]),
            ["Com0l5_Clearing_Privarea_Exit", "Com0l5_Merlwyb", "Com0l5_Urianger"],
        )
        # The Bridge shows no ring, so it seeds no fence.
        self.assertEqual(
            sorted(row["unique_id"] for row in instance_rows[bridge]),
            [
                "Com0l5_Hot_Headed_Pirate",
                "Com0l5_Slaiboli",
                "Com0l5_Syhrdaeg",
                "Com0l5_Tattooed_Pirate",
                "Com0l5_Yshtola_Bridge",
            ],
        )
        cast_rows = [
            row
            for key in (clearing, bridge)
            for row in instance_rows[key]
            if row["actor_class_id"] != 1290002
        ]
        # Each instance copy resolves through its class's registry entry.
        self.assertEqual(
            sorted(
                row["unique_id"]
                for row in cast_rows
                if row["unique_id"] not in aliases.get(row["actor_class_id"], ())
            ),
            [],
        )

        actorclass = {row[0]: row for row in _seed_rows("actor_class")}
        for row in cast_rows:
            with self.subTest(unique_id=row["unique_id"]):
                self.assertTrue(actorclass[row["actor_class_id"]][1])
                self.assertIn("talkDefault", actorclass[row["actor_class_id"]][4])

        # The clearing cast and the landing stand inside the fence's caution circle.
        fence = by_unique_id["Com0l5_Clearing_Privarea_Exit"]
        points = [
            (row["unique_id"], row["position_x"], row["position_z"])
            for row in instance_rows[clearing]
        ] + [("landing", 635.0, -607.0)]
        for name, x, z in points:
            distance = (
                (x - fence["position_x"]) ** 2 + (z - fence["position_z"]) ** 2
            ) ** 0.5
            self.assertLess(distance, 30.0, name)

        zone_row = next(row for row in _seed_rows("zones") if row[0] == 140)
        self.assertEqual(zone_row[3], "Sailors Ward")
        # region_id, zone_name, class_path, day, night and battle music.
        self.assertEqual(
            tuple(zone_row[index] for index in (1, 2, 6, 7, 8, 9)),
            (202, "sea0Event01", "/Area/Zone/ZoneMasterSeaS0", 59, 59, 0),
        )

    def test_com0l1_urianger_trigger_seed(self):
        # X/Z is client quest marker 11150002 (xivl-client-data:docs/quest-marker-rows.md).
        self._assert_entry_trigger(
            "Com0l1_Urianger_Trigger",
            130,
            (1528.58, 60.753, -1258.28),
            2.474,
            1500204,
            "Gc_1500204",
        )
        registry = load_yaml(ROOT / "data" / "quest_enpc_conditions.yaml")["entries"]
        trigger_entry = next(e for e in registry if e["actorClassId"] == 1090008)
        self.assertIn("Com0l1_Urianger_Trigger", trigger_entry["altUniqueIds"])
        self.assertFalse([e for e in registry if e["actorClassId"] == 1500204])

    def test_com0g4_battle_entry_seed(self):
        self._assert_entry_trigger(
            "Com0g4_Battle_Entry", 152, (-636.61, 18.129, -2031.65), 0.0, 1099512
        )
        registry = load_yaml(ROOT / "data" / "quest_enpc_conditions.yaml")["entries"]
        trigger_entry = next(e for e in registry if e["actorClassId"] == 1090008)
        self.assertIn("Com0g4_Battle_Entry", trigger_entry["altUniqueIds"])
        self.assertFalse([e for e in registry if e["actorClassId"] == 1099512])

    def test_com0g5_seed_shape(self):
        columns = SPAWN_COLUMNS
        placed = [
            dict(zip(columns, row)) for row in _seed_rows("actor_spawn_locations")
        ]
        by_unique_id = {row["unique_id"]: row for row in placed}
        for stale_class, unique_id, zone_id, position in (
            (1099526, "Com0g5_Ceremony", 206, (-63.56, 18.13, -1565.32)),
            (1099527, "Com0g5_Battle_Entry", 154, (1605.01, 0.125, 1275.28)),
        ):
            with self.subTest(unique_id=unique_id):
                self._assert_spawn(
                    by_unique_id[unique_id],
                    {
                        "actor_class_id": 1090008,
                        "zone_id": zone_id,
                        "private_area_name": "",
                        "private_area_level": 0,
                        "position_x": position[0],
                        "position_y": position[1],
                        "position_z": position[2],
                        "rotation": 0.0,
                    },
                )
                self.assertFalse(
                    [r for r in placed if r["actor_class_id"] == stale_class]
                )
        # X/Z are client quest markers 11160401 and 11160403
        # (xivl-client-data:docs/quest-marker-rows.md).
        markers = {
            "Com0g5_Ceremony": (-63.56, -1565.32),
            "Com0g5_Battle_Entry": (1605.01, 1275.28),
        }
        for unique_id, (x, z) in markers.items():
            row = by_unique_id[unique_id]
            self.assertAlmostEqual(row["position_x"], x, places=3)
            self.assertAlmostEqual(row["position_z"], z, places=3)

        registry = load_yaml(ROOT / "data" / "quest_enpc_conditions.yaml")["entries"]
        trigger_entry = next(e for e in registry if e["actorClassId"] == 1090008)
        self.assertTrue(
            {"Com0g5_Ceremony", "Com0g5_Battle_Entry"}
            <= set(trigger_entry["altUniqueIds"])
        )
        self.assertFalse(
            [e for e in registry if e["actorClassId"] in (1099526, 1099527)]
        )
        # Every Com0g5 instance row resolves through its own class's entry.
        aliases = {}
        for entry in registry:
            aliases.setdefault(entry["actorClassId"], set()).update(
                [entry.get("uniqueId"), *entry.get("altUniqueIds", [])]
            )
        instance_rows = [
            row
            for row in placed
            if row["unique_id"].startswith("Com0g5_") and row["private_area_name"]
        ]
        self.assertEqual(len(instance_rows), 11)
        # The fences and the gate are scenery, not quest ENpcs.
        scenery_classes = (1290002, 5900003)
        cast_rows = [
            row for row in instance_rows if row["actor_class_id"] not in scenery_classes
        ]
        self.assertEqual(
            sorted(
                row["unique_id"]
                for row in cast_rows
                if row["unique_id"] not in aliases.get(row["actor_class_id"], ())
            ),
            [],
        )
        # Owner placements from a live walk.
        amphitheatre = (206, "PrivateAreaMasterPast", 13)
        rootslake = (154, "PrivateAreaMasterPast", 1)
        owner_marks = {
            "Com0g5_Papalymo_City": (
                amphitheatre,
                (-94.042, 15.221, -1609.883, -2.931),
            ),
            "Com0g5_Odhinek": (amphitheatre, (-98.031, 15.620, -1604.383, 0.593)),
            "Com0g5_Papalymo_Field": (rootslake, (1628.571, 0.260, 1283.935, -1.898)),
            "Com0g5_Urianger_Field": (rootslake, (1634.012, 0.045, 1279.104, -1.162)),
        }
        for unique_id, (area, mark) in owner_marks.items():
            with self.subTest(owner_mark=unique_id):
                row = by_unique_id[unique_id]
                self.assertEqual(
                    (
                        row["zone_id"],
                        row["private_area_name"],
                        row["private_area_level"],
                    ),
                    area,
                )
                for column, expected in zip(
                    ("position_x", "position_y", "position_z", "rotation"), mark
                ):
                    self.assertAlmostEqual(row[column], expected, places=3)
        # Class 5900003 opens at spawn; the pair is fst_f0_twn01 layout 321's
        # door group isgrp_002952, the public gate's own object.
        gate = by_unique_id["Com0g5_Amphitheatre_Gate"]
        public_gate = by_unique_id["Mihkhetto_Amphitheatre_Gate"]
        self.assertEqual(gate["actor_class_id"], 5900003)
        self.assertEqual(
            (gate["zone_id"], gate["private_area_name"], gate["private_area_level"]),
            (206, "PrivateAreaMasterPast", 13),
        )
        for column in ("position_x", "position_y", "position_z", "rotation"):
            self.assertEqual(gate[column], public_gate[column])
        replays = {row[0]: row[1:] for row in _seed_rows("spawn_actor_replays")}
        self.assertEqual(replays[gate["id"]], (1, 321, 2952, 0))

        seeded_areas = {tuple(row[1:]) for row in _seed_rows("zone_private_areas")}
        area_rows = (
            (
                206,
                "/Area/PrivateArea/PrivateAreaMasterPast",
                "PrivateAreaMasterPast",
                13,
                51,
                0,
                0,
            ),
            (
                154,
                "/Area/PrivateArea/PrivateAreaMasterPast",
                "PrivateAreaMasterPast",
                1,
                52,
                0,
                0,
            ),
        )
        for row in area_rows:
            self.assertIn(row, seeded_areas)
        self.assertEqual(
            {
                (row["zone_id"], row["private_area_name"], row["private_area_level"])
                for row in instance_rows
            },
            {(row[0], row[2], row[3]) for row in area_rows},
        )
        actorclass = {row[0]: row for row in _seed_rows("actor_class")}
        for row in cast_rows:
            conditions = actorclass[row["actor_class_id"]][4]
            self.assertIn("talkDefault", conditions or "", row["unique_id"])
        # The fence class carries the exit and caution circles the minimap draws.
        fence_conditions = json.loads(actorclass[1290002][4])
        circles = {
            circle["conditionName"]: circle["radius"]
            for circle in fence_conditions["pushWithCircleEventConditions"]
        }
        self.assertEqual(circles, {"exit": 40.0, "caution": 30.0})
        # Each instance seeds one fence, and its cast and landing stand inside
        # the caution circle.
        landings = {
            (206, "PrivateAreaMasterPast", 13): (-96.140, -1628.285),
            (154, "PrivateAreaMasterPast", 1): (1605.010, 1275.280),
        }
        for key, landing in landings.items():
            with self.subTest(area=key):
                cast = [
                    row
                    for row in placed
                    if (
                        row["zone_id"],
                        row["private_area_name"],
                        row["private_area_level"],
                    )
                    == key
                ]
                fences = [row for row in cast if row["actor_class_id"] == 1290002]
                self.assertEqual(len(fences), 1)
                fence = fences[0]
                points = [
                    (row["unique_id"], row["position_x"], row["position_z"])
                    for row in cast
                ] + [("landing", *landing)]
                for name, x, z in points:
                    distance = (
                        (x - fence["position_x"]) ** 2 + (z - fence["position_z"]) ** 2
                    ) ** 0.5
                    self.assertLess(distance, circles["caution"], name)


class SpawnPopulationTests(unittest.TestCase):
    def test_sql_checker_allows_generated_section_headers(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            path = pathlib.Path(directory) / "section.sql"
            path.write_text(
                "CREATE TABLE t (id int);\n"
                "-- Zone 128: Lower La Noscea\n"
                "INSERT INTO t VALUES (1);\n"
                "-- End of generated section\n",
                encoding="utf-8",
            )
            self.assertEqual(sql_sanity.check_file(path), [])
            for bad_comment in ("--bad", "--- marker"):
                path.write_text(
                    f"CREATE TABLE t (id int);\n{bad_comment}\n",
                    encoding="utf-8",
                )
                self.assertEqual(len(sql_sanity.check_file(path)), 1)

    def test_ladybug_actorclass_path_preserves_client_class_case(self) -> None:
        actorclass_sql = (ROOT / "sql" / "actor_class.sql").read_text(encoding="utf-8")
        self.assertIn(
            "SET @MONSTER_BUG_LADYBUG_STANDARD = "
            "'/Chara/Npc/Monster/Bug/LadybugStandard';",
            actorclass_sql,
        )
        self.assertNotIn(
            "/Chara/Npc/Monster/Bug/LadyBugStandard",
            actorclass_sql,
        )


class DirectPopulationTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.data = {
            "profiles": yaml.safe_load((ROOT / "data/mob_pools.yaml").read_text())[
                "pools"
            ],
            "zones": {
                p.parent.name: yaml.safe_load(p.read_text())
                for p in (ROOT / "data/zones").glob("*/mobs.yaml")
            },
        }
        cls.skirmish_profiles = {
            name: profile
            for name, profile in cls.data["profiles"].items()
            if name.startswith("skirmish_")
        }
        cls.skirmish_zones = {
            name: cls.data["zones"][name]
            for name in ("lockes_lie_236", "turtleback_island_237")
        }

    def test_com0g5_rootslake_group_levels(self):
        # One level 30 clay golem and three level 17 golem tenders
        # (FuGXsBkM3IM 4:48 and 6:01-6:17, 9QbPDADctoI 9:11).
        spawns = self.data["zones"]["south_shroud"]["spawns"]
        expected = {
            154910: ("gc_campaign_rootslake_clay_golem", 30, 110),
            154911: ("gc_campaign_rootslake_golem_tender", 17, 111),
            154912: ("gc_campaign_rootslake_golem_tender", 17, 112),
            154913: ("gc_campaign_rootslake_golem_tender", 17, 113),
        }
        for spawn_id, (template, level, member) in expected.items():
            with self.subTest(spawn_id=spawn_id):
                spawn = spawns[spawn_id]
                self.assertEqual(spawn["template"], template)
                self.assertEqual(spawn["level"], [level, level])
                self.assertEqual(spawn["member"], member)

    def test_placed_notorious_monsters_are_timed_single_spawns(self):
        # Notorious monsters placed inside their sourced map-grid cells.
        placed = {
            "central_shroud": (150396,),
            "west_shroud": (153394, 153395, 153396),
            "coerthas_eastern_lowlands": (145326, 145327),
            "ughamaro_mines": (137235,),
        }
        for zone_name, spawn_ids in placed.items():
            zone = self.data["zones"][zone_name]
            for spawn_id in spawn_ids:
                spawn = zone["spawns"][spawn_id]
                template = zone["templates"][spawn["template"]]
                with self.subTest(template=spawn["template"]):
                    self.assertTrue(
                        self.data["profiles"][template["pool"]]["is_notorious"]
                    )
                    self.assertEqual(template["attributes"]["respawn_time"], 300)
                    self.assertEqual(spawn["slot_key"], "")
                    self.assertEqual(spawn["level"][0], spawn["level"][1])

    def test_authored_values_match_reviewed_population(self):
        # Pin current behavior bindings.
        expected_skill_lists = {
            "amalj_aa_scout_1043": 86,
            "amalj_aa_ranger_1044": 87,
            "black_crow_cleaver_1066": 90,
            "black_crow_swashbuckler_1067": 91,
            "earth_elemental_39402": 94,
            "emerald_bee_swarm_1119": 93,
            "fallen_pikeman_1310": 88,
            "gigantoad_39008": 5027,
            "zaharak_illuminator_39804": 89,
        }
        for name, skill_list_id in expected_skill_lists.items():
            self.assertEqual(
                self.data["profiles"][name]["skill_list_id"], skill_list_id
            )
        self.assertEqual(
            self.data["profiles"]["zaharak_illuminator_39804"]["spell_list_id"], 2
        )
        # The four wired elementals share list 94, which holds only Aetherial Wave.
        wave_pools = ("fire_elemental", "wind_elemental", "ice_elemental")
        for name in wave_pools + ("earth_elemental_39402",):
            self.assertEqual(self.data["profiles"][name]["skill_list_id"], 94)
        self.assertEqual(
            re.findall(
                r"VALUES \(94, (\d+)\)",
                (ROOT / "sql/mob_skill_lists.sql").read_text(),
            ),
            ["23151"],
        )
        # Ambient pools and their spell lists. The two
        # spriggan pools carry list 5, the pair of their default stone, and the
        # plain puddings carry list 6, their aspect spells.
        wired_spell_lists = {
            **dict.fromkeys(
                (
                    "alchemists_tinder_39340",
                    "friars_lantern_1191",
                    "friars_lantern_1192",
                    "friars_lantern_39301",
                    "gloom_lurker_39382",
                    "gloom_seeker_39383",
                    "marshlight_39365",
                    "shade_lurker_39386",
                    "shade_seeker_39387",
                    "shadow_lurker_39388",
                    "shadow_seeker_39389",
                    "will_o_the_wykes_39329",
                    "will_o_the_wykes_39369",
                    "will_o_wisp_1286",
                ),
                1,
            ),
            **dict.fromkeys(
                (
                    "bogy_1006",
                    "cursed_eye_39208",
                    "devilet_1187",
                    "devilet_1193",
                    "elite_signifer_39713",
                    "evil_eye_39900",
                    "firestarter_imp_1231",
                    "firestarter_imp_1298",
                    "imperial_signifer_39706",
                    "revenant_39411",
                    "revenant_39426",
                    "smolenkos_1145",
                    "smolenkos_1320",
                    "smolenkos_1327",
                    "smolenkos_1353",
                    "smolenkos_39108",
                    "viith_legion_signifer_39911",
                    "zaharak_chandler_39801",
                    "zaharak_feretrar_39807",
                    "zaharak_ostiary_39805",
                    "zaharak_scriniary_39808",
                ),
                2,
            ),
            **dict.fromkeys(
                (
                    "kobold_footman_1024",
                    "kobold_kirkman_1025",
                    "kobold_mendicant_39011",
                    "kobold_mendicant_39012",
                    "kobold_prelate_39014",
                    "kobold_prelate_39015",
                    "kobold_prelate_39341",
                ),
                3,
            ),
            **dict.fromkeys(
                (
                    "elite_medicus_39712",
                    "imperial_medicus_39705",
                    "ixali_fatecaller_1378",
                    "ixali_fogcaller_1390",
                    "natalan_boneknitter_39609",
                    "natalan_gatekeeper_conjurer_39614",
                    "natalan_sentry_conjurer_39604",
                    "viith_legion_medicus_39910",
                ),
                4,
            ),
            "spriggan_collector_1016": 5,
            "spriggan_collector_1028": 5,
            **dict.fromkeys(
                (
                    "plain_pudding_1188",
                    "plain_pudding_39304",
                    "plain_pudding_39424",
                ),
                6,
            ),
            "dodore_3017": 6009,
        }
        # Notorious monsters and their spell lists, where every skill on the list works.
        wired_nm_skill_lists = {
            "barometz_3004": 6003,
            "cactuar_jack_3009": 6006,
            "daddy_longlegs_3013": 6008,
            "dodore_3017": 6009,
            "elder_mosshorn_3021": 6011,
            "great_buffalo_3045": 6015,
            "guardian_of_the_grove_3051": 6017,
            "haughtpox_bloatbelly_3054": 6018,
            "jackanapes_3063": 6019,
            "kokoroon_quickfingers_3065": 6020,
            "nest_commander_3077": 6023,
            "pyrausta_3086": 6027,
            "queen_bolete_3087": 6028,
            "sirocco_3097": 6031,
            "slippery_sykes_3098": 6032,
            "spiteful_3100": 6034,
            "uraeus_3110": 6038,
            "lozol_totoloq_the_decapitator_3119": 6022,
            "magitek_vanguard_h_i_39717": 5059,
            "magitek_vanguard_h_i_39718": 5059,
            "magitek_vanguard_h_i_39719": 5059,
            "ranigoh_39809": 5020,
        }
        placed_nm_skill_lists = {
            "buata_3008": 6005,
            "downy_dunstan_3019": 6010,
            "great_oak_3047": 6016,
            "phaia_3080": 6025,
            "queen_gougou_3088": 6029,
            "spitfire_3101": 6035,
        }
        self.assertEqual(
            {
                name: profile["skill_list_id"]
                for name, profile in self.data["profiles"].items()
                if profile.get("is_notorious") and profile["skill_list_id"]
            },
            {**wired_nm_skill_lists, **placed_nm_skill_lists},
        )
        voidtongue = self.data["profiles"]["voidtongue_ahzabb_chah_3111"]
        self.assertEqual(
            (voidtongue["hp_override"], voidtongue["mp_override"]), (2340, 2970)
        )
        west_shroud = self.data["zones"]["west_shroud"]["templates"]
        self.assertEqual(
            west_shroud["spindiggle_3118"]["attributes"]["respawn_time"], 300
        )
        self.assertEqual(
            {
                name: profile["spell_list_id"]
                for name, profile in self.data["profiles"].items()
                if profile["spell_list_id"]
            },
            {
                "kobold_acolyte_1023": 3,
                "zaharak_illuminator_39804": 2,
                "kobold_pickman": 3,
                "gc04_speculator": 4,
                "spitfire_3101": 6035,
                "blm0j1_guano_gnat": 96,
                "pld0j1_wandering_mage": 2,
                **wired_spell_lists,
            },
        )
        # Every pool list is seeded. The map server refuses to start otherwise.
        seeded_lists = {
            int(list_id)
            for list_id in re.findall(
                r"VALUES \((\d+), \d+\)",
                (ROOT / "sql/mob_spell_lists.sql").read_text(),
            )
        }
        for name, profile in self.data["profiles"].items():
            if profile["spell_list_id"]:
                self.assertIn(profile["spell_list_id"], seeded_lists, name)
        self.assertEqual(
            re.findall(
                r"VALUES \(5, (\d+)\)",
                (ROOT / "sql/mob_spell_lists.sql").read_text(),
            ),
            ["27353", "27355"],
        )
        self.assertEqual(
            re.findall(
                r"VALUES \(6, (\d+)\)",
                (ROOT / "sql/mob_spell_lists.sql").read_text(),
            ),
            ["27308", "27310", "27313", "27353", "27355"],
        )
        ids = [profile["id"] for profile in self.data["profiles"].values()]
        self.assertEqual(ids, sorted(set(ids)))

    def test_authored_aliases_and_protected_scripted_records(self):
        ids = set()
        for zone in self.data["zones"].values():
            for spawn_id, spawn in zone["spawns"].items():
                self.assertNotIn(spawn_id, ids)
                ids.add(spawn_id)
                template = zone["templates"][spawn["template"]]
                # Private area spawns never roam as ambient population.
                if template["attributes"].get("private_area_name"):
                    self.assertFalse(template["attributes"]["is_ambient"])
                # Private authored ID bands and aliases do not use the ambient quotient.
                if not template["attributes"]["is_ambient"]:
                    continue
                self.assertEqual(spawn_id // 1000, template["id"] // 1000)
                self.assertRegex(
                    spawn["unique_id"],
                    r"^(?:Map_[A-Za-z0-9_]+|"
                    r"[A-Z][A-Za-z0-9]*(?:_+[A-Z0-9][A-Za-z0-9]*)*)$",
                )

    def test_skirmish_isles_field_level_55_private_rosters(self):
        # scripts/data/skirmishes.lua names these areas and spawn ids.
        areas = {
            "lockes_lie_236": "SkirmishLockesLie",
            "turtleback_island_237": "SkirmishTurtlebackIsland",
        }
        for zone_name, zone in self.skirmish_zones.items():
            for spawn_id, spawn in zone["spawns"].items():
                with self.subTest(zone=zone_name, spawn_id=spawn_id):
                    template = zone["templates"][spawn["template"]]
                    attributes = template["attributes"]
                    self.assertEqual(spawn["level"], [55, 55])
                    self.assertEqual(attributes["private_area_name"], areas[zone_name])
                    self.assertEqual(attributes["respawn_time"], 0)
                    self.assertFalse(attributes["is_ambient"])
                    self.assertIn(template["pool"], self.skirmish_profiles)
        self.assertEqual(
            sorted(self.skirmish_zones["lockes_lie_236"]["spawns"]),
            list(range(236000, 236015)),
        )
        self.assertEqual(
            sorted(self.skirmish_zones["turtleback_island_237"]["spawns"]),
            list(range(237000, 237025)),
        )
        for name, profile in self.skirmish_profiles.items():
            with self.subTest(pool=name):
                self.assertTrue(profile["is_hostile"])
                self.assertEqual(name, f"skirmish_{profile['actor_class_id']}")

    def test_coordinates_use_three_decimals(self):
        custom_names = {}
        for file in (ROOT / "data/zones").glob("*/mobs.yaml"):
            text = file.read_text()
            for line in text.splitlines():
                if line.strip().startswith("at:"):
                    self.assertRegex(
                        line,
                        r"at: \[-?\d+\.\d{3}, -?\d+\.\d{3}, -?\d+\.\d{3}, -?\d+\.\d{3}\]",
                    )
            data = yaml.safe_load(text)
            for spawn_id, spawn in data["spawns"].items():
                if "custom_display_name" in spawn:
                    custom_names[spawn_id] = spawn["custom_display_name"]
            self.assertNotIn("evidence:", text)
        self.assertEqual(
            custom_names,
            {
                171004: "Path Companion",
                240000: "Path Companion",
            },
        )

    def test_actor_alias_is_separate_from_population_references(self):
        zone = self.data["zones"]["eastern_thanalan"]
        spawn = zone["spawns"][171004]
        template = zone["templates"][spawn["template"]]
        self.assertEqual(spawn["unique_id"], "Path_Companion")
        self.assertEqual(spawn["template"], "path_companion")
        self.assertEqual(template["pool"], "path_companion")
        self.assertEqual(template["script"], "path_companion")

    def test_ambient_family_pools_carry_a_race_id(self):
        # Client class folders whose race carries an HP multiplier.
        families = frozenset(
            "Bat Dodo Firefly Flower Funguar Goblin Lemming Lizardman Mole Ogre "
            "Spider Wolf".split()
        )
        # Its actor class is unsettled.
        unsettled = {"sultans_trumpet_1287"}
        class_paths = {row[0]: row[1] for row in _seed_rows("actor_class")}
        checked = 0
        missing = set()
        for zone in self.data["zones"].values():
            for spawn in zone.get("spawns", {}).values():
                template = zone["templates"][spawn["template"]]
                attributes = template.get("attributes", {})
                name = template["pool"]
                pool = self.data["profiles"][name]
                hp_override = max(
                    pool.get("hp_override", 0),
                    spawn.get("hp_override", 0),
                    attributes.get("hp", 0),
                )
                if (
                    not attributes.get("is_ambient")
                    or pool.get("is_notorious")
                    or hp_override > 1
                ):
                    continue
                path = class_paths[pool["actor_class_id"]] or pool.get(
                    "client_class_path", ""
                )
                folders = path.split("/")
                if "Monster" not in folders:
                    continue
                if folders[folders.index("Monster") + 1] not in families:
                    continue
                checked += 1
                if not pool.get("mob_race_id"):
                    missing.add(name)
        self.assertGreater(checked, 0)
        self.assertEqual(sorted(missing - unsettled), [])


class ZoneSpawnSeedTests(unittest.TestCase):
    """The per-zone spawns.yaml files and the seeds generated from them."""

    @staticmethod
    def _record(spawn_id: int, zone_id: int, **overrides) -> dict:
        record = {
            "id": spawn_id,
            "actor_class_id": 1000001,
            "unique_id": f"Actor_{spawn_id}",
            "zone_id": zone_id,
            "private_area_name": "",
            "private_area_level": 0,
            "position_x": 1.5,
            "position_y": 2.0,
            "position_z": -3.25,
            "rotation": 0.0,
            "actor_state": 0,
            "animation_id": 0,
            "custom_display_name": None,
        }
        record.update(overrides)
        return record

    def _tree(self, root: pathlib.Path, zones: dict, unregistered=None):
        for directory, (zone_id, records) in zones.items():
            path = root / "data" / "zones" / directory
            path.mkdir(parents=True)
            (path / "zone.yaml").write_text(f"id: {zone_id}\n", encoding="utf-8")
            if records is not None:
                (path / "spawns.yaml").write_text(
                    yaml.safe_dump({"spawns": records}), encoding="utf-8"
                )
        if unregistered is not None:
            (root / "data" / "zones" / "unregistered_spawns.yaml").write_text(
                yaml.safe_dump({"spawns": unregistered}), encoding="utf-8"
            )

    def test_committed_seeds_match_the_spawn_files(self):
        from tools.codegen import build_zone_spawn_seeds as seeds

        for path, want in seeds.render(ROOT).items():
            with self.subTest(seed=path.name):
                self.assertEqual(path.read_bytes(), want.encode("utf-8"))

    def test_seed_rows_keep_authored_values(self):
        from tools.codegen import build_zone_spawn_seeds as seeds

        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            gated = self._record(
                7,
                10,
                unique_id="O'Brien",
                position_x=40.2116,
                position_y=-0.0,
                custom_display_name="",
                replay={
                    "replay_kind": 1,
                    "map_obj_layout": 421,
                    "map_obj_instance": 4125,
                    "opening_active_target": 0,
                },
                quest_gate={"quest_id": 110001},
            )
            self._tree(
                root,
                {"north": (10, [self._record(3, 10), gated]), "south": (11, None)},
                unregistered=[self._record(1, 1)],
            )
            rendered = {p.name: t for p, t in seeds.render(root).items()}
        spawn_rows = [
            line
            for line in rendered["actor_spawn_locations.sql"].splitlines()
            if line.startswith("INSERT")
        ]
        self.assertEqual(
            [line.split("VALUES ")[1] for line in spawn_rows],
            [
                "(1, 1000001, 'Actor_1', 1, '', 0, 1.500, 2.000, -3.250, 0.000, 0, 0, NULL);",
                "(3, 1000001, 'Actor_3', 10, '', 0, 1.500, 2.000, -3.250, 0.000, 0, 0, NULL);",
                "(7, 1000001, 'O''Brien', 10, '', 0, 40.2116, -0.000, -3.250, 0.000, 0, 0, '');",
            ],
        )
        self.assertIn(
            "VALUES (7, 1, 421, 4125, 0);", rendered["spawn_actor_replays.sql"]
        )
        self.assertIn("VALUES (7, 110001);", rendered["actor_spawn_quest_gates.sql"])

    def test_quest_gate_list_emits_one_row_per_quest(self):
        from tools.codegen import build_zone_spawn_seeds as seeds

        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            shared = self._record(7, 10, quest_gate={"quest_id": [110001, 110002]})
            self._tree(root, {"north": (10, [shared])})
            rendered = {p.name: t for p, t in seeds.render(root).items()}
        gates = rendered["actor_spawn_quest_gates.sql"]
        self.assertIn("PRIMARY KEY (`spawn_location_id`, `quest_id`)", gates)
        self.assertEqual(
            [
                line.split("VALUES ")[1]
                for line in gates.splitlines()
                if "VALUES" in line
            ],
            ["(7, 110001);", "(7, 110002);"],
        )

    def test_rejects_inconsistent_spawn_files(self):
        from tools.codegen import build_zone_spawn_seeds as seeds
        from tools.codegen.zone_data import ZoneDataError

        gate = {"quest_gate": {"quest_id": 110001}}
        cases = {
            "duplicate spawn id": (
                {"a": (10, [self._record(1, 10)]), "b": (11, [self._record(1, 11)])},
                None,
                "duplicate spawn id 1",
            ),
            "zone differs from the directory": (
                {"a": (10, [self._record(1, 11)])},
                None,
                "directory is zone 10",
            ),
            "unregistered file names a registered zone": (
                {"a": (10, None)},
                [self._record(1, 10)],
                "has a directory",
            ),
            "gated identity shared by two placements": (
                {
                    "a": (
                        10,
                        [
                            self._record(1, 10, unique_id="Same", **gate),
                            self._record(2, 10, unique_id="same"),
                        ],
                    )
                },
                None,
                "match another placement",
            ),
            **{
                f"quest gate {value!r}": (
                    {
                        "a": (
                            10,
                            [self._record(1, 10, quest_gate={"quest_id": value})],
                        )
                    },
                    None,
                    "quest_id must be",
                )
                for value in ([], [110001, 110001], [True], "110001", 0)
            },
            "replay with a missing column": (
                {"a": (10, [self._record(1, 10, replay={"replay_kind": 1})])},
                None,
                "replay keys",
            ),
            "unknown column": (
                {"a": (10, [self._record(1, 10, mood="calm")])},
                None,
                "spawn keys",
            ),
        }
        for name, (zones, unregistered, message) in cases.items():
            with self.subTest(name), tempfile.TemporaryDirectory() as tmp:
                root = pathlib.Path(tmp)
                self._tree(root, zones, unregistered)
                with self.assertRaisesRegex(ZoneDataError, message):
                    seeds.render(root)


class ActorClassSeedTests(unittest.TestCase):
    """Actor classes that quest, raid and event spawns depend on."""

    TALK_NOTICE = {
        "talkEventConditions": [
            {"unknown1": 4, "unknown2": 0, "conditionName": "talkDefault"}
        ],
        "noticeEventConditions": [
            {"unknown1": 0, "unknown2": 1, "conditionName": "noticeEvent"}
        ],
    }
    EXIT_RING = {
        "noticeEventConditions": [
            {"unknown1": 1, "unknown2": 0, "conditionName": "noticeEvent"}
        ],
        "pushWithCircleEventConditions": [
            {"conditionName": "exit", "radius": 60.0, "silent": True, "outwards": True},
            {
                "conditionName": "caution",
                "radius": 50.0,
                "silent": True,
                "outwards": True,
            },
        ],
    }
    STANDARD = "/Chara/Npc/Populace/PopulaceStandard"
    HALLOWEEN = "/Chara/Npc/Populace/PopulaceHalloweenTrans"
    FIGHTER = "/Chara/Npc/Monster/Fighter/FighterEnemy{}Standard"
    # (class path, display name id, property flags, conditions, actor class ids);
    # None leaves that field unchecked.
    EXPECTED = (
        (None, None, None, TALK_NOTICE, (1000586, 1001568, 1001572, 1001628)),
        (None, None, None, TALK_NOTICE, (1001631, 1001632, 1001633, 1001731)),
        (None, None, None, TALK_NOTICE, (1060009, 1060011, 1090193, 1090194, 1090195)),
        (STANDARD, None, 19, TALK_NOTICE, (1001578, 1001579, 1001732, 1001733)),
        (STANDARD, None, 19, TALK_NOTICE, (1001740, 1001741, 1001742, 1001743)),
        (STANDARD, None, 19, TALK_NOTICE, (1001744, 1001745, 1001754)),
        (STANDARD, 1300189, 19, TALK_NOTICE, (1001789,)),
        (STANDARD, 1500170, 19, TALK_NOTICE, (1001790,)),
        (STANDARD, 1100448, 19, TALK_NOTICE, (1001791,)),
        (HALLOWEEN, 4000632, 19, TALK_NOTICE, (1001792,)),
        (HALLOWEEN, 4000633, 19, TALK_NOTICE, (1001793,)),
        (HALLOWEEN, 4000634, 19, TALK_NOTICE, (1001794,)),
        (HALLOWEEN, 4000635, 19, TALK_NOTICE, (1001795,)),
        (HALLOWEEN, 4000636, 19, TALK_NOTICE, (1001796,)),
        (HALLOWEEN, 4000637, 19, TALK_NOTICE, (1001797,)),
        (HALLOWEEN, 4000638, 19, TALK_NOTICE, (1001798,)),
        (HALLOWEEN, 4000639, 19, TALK_NOTICE, (1001799,)),
        (HALLOWEEN, 4000640, 19, TALK_NOTICE, (1001800,)),
        (
            "/Chara/Npc/Populace/InstanceRaidGuide/AetheryteBeastChildGuide",
            None,
            19,
            TALK_NOTICE,
            (1200104,),
        ),
        (
            "/Chara/Npc/Object/TreasureBox/InstanceRaidTreasureBox",
            None,
            3,
            TALK_NOTICE,
            (1200157, 1200164),
        ),
        ("/Chara/Npc/Object/InstanceRaidExit", 4010016, 3, TALK_NOTICE, (1200250,)),
        (STANDARD, 4010012, 19, TALK_NOTICE, (1200254,)),
        (None, None, None, EXIT_RING, (1290001,)),
        ("/Chara/Npc/Monster/Ifrit/IfritAid", None, None, None, (2207308,)),
        (FIGHTER.format("Marauder"), None, 23, None, (2289022,)),
        (FIGHTER.format("Pugilist"), None, 23, None, (2289023,)),
        (FIGHTER.format("Archer"), None, 23, None, (2289024,)),
    )

    POPULACE_TALK_NOTICE_IDS = (
        1000477,
        1000478,
        1000479,
        1000480,
        1000481,
        1000482,
        1000483,
        1000667,
        1000675,
        1000676,
        1000677,
        1000678,
        1000844,
        1001015,
        1001083,
        1001084,
        1001146,
        1001147,
        1001149,
        1001150,
        1001154,
        1001155,
        1001156,
        1001157,
        1001159,
        1001222,
        1001307,
        1001308,
        1001309,
        1001310,
        1001311,
        1001312,
        1001313,
        1001314,
        1001315,
        1001317,
        1001318,
        1001319,
        1001320,
        1001321,
        1001322,
        1001323,
        1001324,
        1001325,
        1001326,
        1001327,
        1001328,
        1001329,
        1001330,
        1001331,
        1001332,
        1001333,
        1001334,
        1001335,
        1001336,
        1001337,
        1001341,
        1001354,
        1001355,
        1001356,
        1001357,
        1001359,
        1001360,
        1001361,
        1001362,
        1001363,
        1001364,
        1001365,
        1001366,
        1001367,
        1001368,
        1001369,
        1001379,
        1001499,
        1001500,
        1001599,
        1001600,
        1001601,
        1001602,
        1001604,
        1001605,
        1001606,
        1001607,
        1001609,
        1001610,
        1001611,
        1001612,
        1001613,
        1001614,
        1001615,
        1001629,
        1001630,
        1001679,
        1001685,
        1001698,
        1001699,
        1001700,
        1001701,
        1001702,
        1001703,
        1001704,
        1001705,
        1001716,
        1001718,
        1001727,
        1001728,
        1001729,
        1001730,
        1001764,
        1001765,
        1001805,
        1001833,
        1001834,
        1001835,
        1001839,
        1001894,
        1001900,
        1001903,
        1001911,
        1001913,
        1001922,
        1001925,
        1001955,
        1001956,
        1002001,
        1002061,
        1002065,
        1002066,
        1002067,
        1002071,
        1002087,
        1060028,
        1060029,
        1060032,
        1060033,
        1060035,
        1060036,
        1060037,
        1060038,
        1060043,
        1200412,
        1500122,
        1500142,
        1500143,
        1500144,
        1500145,
        1500146,
        1500147,
        1500150,
        1500151,
        1500152,
        1500153,
        1500154,
        1500155,
        1500158,
        1500159,
        1500160,
        1500161,
        1500162,
        1500163,
        1500213,
        1500215,
        1500216,
        1500218,
        1500243,
        1500244,
        1500247,
        1500248,
        1500257,
        1500260,
        1500262,
        1500284,
        1500287,
        1500338,
        1500339,
        1500430,
        1500431,
        1500432,
        1600107,
        1600114,
        1600126,
    )

    @staticmethod
    def _conditions(value: str | None) -> dict | None:
        if value is None:
            return None
        return {key: items for key, items in json.loads(value).items() if items != []}

    def test_seeded_classes_carry_their_paths_flags_and_conditions(self):
        actor_classes = {row[0]: row for row in _seed_rows("actor_class")}
        for path, name_id, flags, conditions, ids in self.EXPECTED:
            for actor_id in ids:
                with self.subTest(actor_id=actor_id):
                    row = actor_classes[actor_id]
                    if path is not None:
                        self.assertEqual(row[1], path)
                    if name_id is not None:
                        self.assertEqual(row[2], name_id)
                    if flags is not None:
                        self.assertEqual(row[3], flags)
                    if conditions is not None:
                        self.assertEqual(self._conditions(row[4]), conditions)

    def test_populace_classes_carry_both_talk_and_notice_conditions(self):
        ids = self.POPULACE_TALK_NOTICE_IDS
        self.assertEqual(len(ids), 181)
        self.assertEqual(len(set(ids)), 181)
        actor_classes = {row[0]: row for row in _seed_rows("actor_class")}
        for actor_id in ids:
            with self.subTest(actor_id=actor_id):
                self.assertEqual(
                    self._conditions(actor_classes[actor_id][4]), self.TALK_NOTICE
                )

    def test_ferry_doors_start_their_event_from_the_door_place_command(self):
        # The client lists the door under its Door place command, and a selected
        # command starts a blocking notice.
        actor_classes = {row[0]: row for row in _seed_rows("actor_class")}
        push_commands = {row[0]: row[1:] for row in _seed_rows("actor_push_commands")}
        for actor_id in (5900010, 5900012):
            with self.subTest(actor_id=actor_id):
                conditions = json.loads(actor_classes[actor_id][4])
                self.assertIn(
                    {"unknown1": 4, "unknown2": 0, "conditionName": "pushCommand"},
                    conditions["noticeEventConditions"],
                )
                self.assertEqual(
                    [
                        (circle["conditionName"], circle["outwards"], circle["silent"])
                        for circle in conditions["pushWithCircleEventConditions"]
                    ],
                    [
                        ("pushCommandIn", "false", "true"),
                        ("pushCommandOut", "true", "true"),
                    ],
                )
                self.assertEqual(tuple(push_commands[actor_id]), (10011, 0, 10))


class PlacedMerchantAndKeyHolderTests(unittest.TestCase):
    """Field merchants are placed with a shop, and coffer keys have a dropper."""

    def test_field_merchants_have_one_spawn_and_a_shop(self):
        shop = (
            ROOT / "scripts/actor_templates/populace/shop/PopulaceShopSalesman.lua"
        ).read_text()
        spawned = [row[1] for row in _seed_rows("actor_spawn_locations")]
        for actor_id, name, pack in (
            (1600114, "PAPAWAZU", 1005),
            (1600126, "HAWU_BAJIHRI", 3008),
        ):
            with self.subTest(name=name):
                self.assertEqual(spawned.count(actor_id), 1)
                self.assertIn(
                    f"[bahamut.enpcClass.{name}] = {{ 281, -8, 0, {pack} }}", shop
                )

    def test_ughamaro_coffer_keys_drop_from_a_spawned_monster(self):
        zone = load_yaml(ROOT / "data/zones/ughamaro_mines/mobs.yaml")
        items = load_yaml(ROOT / "data/enums/item.yaml")["values"]
        dropped = {
            items[drop["item"]]
            for spawn in zone["spawns"].values()
            for drop in zone["templates"][spawn["template"]]["loot"]["drops"]
        }
        keys = {
            coffer["key_item"]
            for coffer in load_yaml(ROOT / "data/open_world_coffers.yaml")["coffers"]
            if coffer["zone"] == 137 and coffer.get("key_item")
        }
        self.assertEqual(len(keys), 5)
        self.assertLessEqual(keys, dropped)


class GuildleveEnemyActorClassTests(unittest.TestCase):
    """A leve enemy or ally needs a class path, selectability and a nameplate."""

    # Selectable, and the two properties the client nameplate reads.
    REQUIRED_FLAGS = 0b10011

    def test_every_leve_hostile_can_be_shown_and_targeted(self):
        pools = load_yaml(ROOT / "data/mob_pools.yaml")["pools"]
        classes = {row[0]: row for row in _seed_rows("actor_class")}
        broken = set()
        checked = 0
        for path in sorted(ROOT.glob("data/zones/*/mobs.yaml")):
            zone = load_yaml(path)
            for template in zone.get("templates", {}).values():
                area = template.get("attributes", {}).get("private_area_name", "")
                pool = pools.get(template.get("pool"), {})
                if not area.startswith("SimpleContentGL") or not pool.get("is_hostile"):
                    continue
                checked += 1
                _, class_path, _, flags, _ = classes[pool["actor_class_id"]]
                if not (pool.get("client_class_path") or class_path) or (
                    flags & self.REQUIRED_FLAGS != self.REQUIRED_FLAGS
                ):
                    broken.add(pool["actor_class_id"])
        self.assertGreater(checked, 0)
        self.assertEqual(sorted(broken), [])

    def test_the_migration_fills_the_seeded_shape(self):
        classes = {row[0]: row for row in _seed_rows("actor_class")}
        for number, module in (
            ("008", "008_guildleve_enemy_actor_class_flags"),
            ("009", "009_guildleve_exact_name_actor_classes"),
            ("021", "021_guildleve_highwayman_actor_class"),
            ("026", "026_bind_caravan_leader_actor_classes"),
        ):
            path = ROOT / f"tools/migrations/{module}.py"
            spec = importlib.util.spec_from_file_location(f"migration_{number}", path)
            migration = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(migration)
            paths = getattr(migration, "CLASS_PATHS", None) or {
                class_id: migration.CLASS_PATH
                for class_id in getattr(migration, "CLASS_IDS", None)
                or (migration.CLASS_ID,)
            }
            for class_id, class_path in paths.items():
                with self.subTest(migration=number, class_id=class_id):
                    self.assertEqual(classes[class_id][1], class_path)
                    self.assertEqual(classes[class_id][3], migration.PROPERTY_FLAGS)

    def test_the_exact_name_classes_show_their_catalog_names(self):
        names = {
            row["id"]: str(row["en"]).casefold()
            for row in load_yaml(ROOT / "data/display_names.yaml")["displayNames"]
        }
        classes = {row[0]: row for row in _seed_rows("actor_class")}
        expected = {
            2210701: "arges",
            2210702: "brontes",
            2280101: "amateur footpad",
            2280103: "amateur highwayman",
            2280105: "amateur raider",
            2280147: "toadsquatter femomo",
            9111237: "leve dodo",
        }
        for class_id, name in expected.items():
            with self.subTest(class_id=class_id):
                self.assertEqual(names[int(classes[class_id][2])], name)


class GuildleveObjectiveMonsterTests(unittest.TestCase):
    """A leve aim spawns the monster its catalog row names."""

    # Aims that keep a stand-in with no source for the named monster in the zone.
    UNSOURCED = {
        10962: (1,),
        10963: (1, 2),
        11001: (1,),
        11002: (1, 2, 3),
        11003: (2,),
        11021: (3,),
    }
    # Leves whose later waves repeat an aim's monster outside the aim rosters.
    WAVE_LEVES = (
        10885,
        10887,
        10888,
        11644,
        11645,
        11647,
        11648,
        12444,
        12445,
        12447,
        12465,
    )

    def test_aims_spawn_the_named_monster(self):
        pools = load_yaml(ROOT / "data/mob_pools.yaml")["pools"]
        names = {
            row["id"]: str(row["en"]).casefold()
            for row in load_yaml(ROOT / "data/display_names.yaml")["displayNames"]
        }
        classes_shown = {
            row[0]: names.get(int(row[2]))
            for row in _seed_rows("actor_class")
            if row[2]
        }
        # A monster is (class, shown name); a pool may rename its class.
        spawned = {}
        areas = {}
        for path in sorted(ROOT.glob("data/zones/*/mobs.yaml")):
            zone = load_yaml(path)
            for spawn_id, spawn in zone["spawns"].items():
                template = zone["templates"][spawn["template"]]
                pool = pools[template["pool"]]
                custom = pool.get("custom_display_name")
                monster = (
                    pool["actor_class_id"],
                    str(custom).casefold()
                    if custom
                    else classes_shown.get(pool["actor_class_id"]),
                )
                spawned[spawn_id] = monster
                attributes = template["attributes"]
                if pool.get("is_hostile") and not attributes.get("allegiance"):
                    area = attributes.get("private_area_name")
                    areas.setdefault(area, set()).add(monster)
        catalog = {row[0]: row[23:27] for row in _seed_rows("guildleve")}
        stand_ins = {}
        for path in sorted(ROOT.glob("data/guildleves/*/*.yaml")):
            leve = load_yaml(path)
            leve_id = leve["guildleve_id"]
            by_aim = leve.get("target_actor_classes_by_aim")
            flat = set(leve.get("target_actor_classes") or ())
            ids = leve.get("target_battle_npc_ids_by_aim") or [[]] * 4
            for index, wanted in enumerate(catalog[leve_id]):
                declared = set(by_aim[index]) if by_aim else set()
                monsters = {spawned[i] for i in ids[index] if i in spawned}
                if monsters and (declared or flat):
                    with self.subTest(leve=leve_id, aim=index + 1):
                        self.assertLessEqual({c for c, _ in monsters}, declared or flat)
                if not wanted:
                    continue
                if not ids[index]:
                    # Without a roster the aim spawns its classes, or with a
                    # flat list any of them.
                    content = areas.get(leve["content_area_name"], set())
                    monsters = {m for m in content if m[0] in (declared or flat)}
                    if not declared:
                        named = {m for m in monsters if m[1] == names[wanted]}
                        monsters = named or monsters
                if not monsters:
                    continue
                named = {name for _, name in monsters} == {names[wanted]}
                if not named:
                    stand_ins.setdefault(leve_id, []).append(index + 1)
            if leve_id in self.WAVE_LEVES:
                with self.subTest(leve=leve_id):
                    self.assertLessEqual(
                        {name for _, name in areas[leve["content_area_name"]]},
                        {names[wanted] for wanted in catalog[leve_id] if wanted},
                    )
        self.assertEqual(
            {key: set(value) for key, value in stand_ins.items()},
            {key: set(value) for key, value in self.UNSOURCED.items()},
        )

    def test_held_back_placements_are_exactly_the_leve_dodo_aims(self):
        dodo, held, dummy = 9111237, set(), set()
        for path in sorted(ROOT.glob("data/guildleves/*/*.yaml")):
            leve = load_yaml(path)
            classes = set(leve.get("target_actor_classes", []))
            for group in leve.get("target_actor_classes_by_aim", []):
                classes.update(group)
            if leve.get("held_back") is True:
                held.add(leve["guildleve_id"])
            if dodo in classes:
                dummy.add(leve["guildleve_id"])
        self.assertEqual(len(dummy), 116)
        self.assertEqual(held, dummy)


class GuildleveRosterSpawnTests(unittest.TestCase):
    """An offered guildleve's enemy rosters all have spawn rows."""

    def test_every_offered_enemy_aim_has_its_spawn_rows(self):
        pools = load_yaml(ROOT / "data/mob_pools.yaml")["pools"]
        rows, classes = {}, {}
        for path in sorted(ROOT.glob("data/zones/*/mobs.yaml")):
            zone = load_yaml(path)
            for spawn_id, spawn in zone["spawns"].items():
                template = zone["templates"][spawn["template"]]
                area = template["attributes"].get("private_area_name")
                if area:
                    rows.setdefault(area, set()).add(spawn_id)
                    classes.setdefault(area, set()).add(
                        pools[template["pool"]]["actor_class_id"]
                    )
        offered = {row[0] for row in _seed_rows("guildleve")}
        checked = 0
        for path in sorted(ROOT.glob("data/guildleves/*/*.yaml")):
            leve = load_yaml(path)
            if leve["guildleve_id"] not in offered:
                continue
            area = leve["content_area_name"]
            rosters = leve.get("target_battle_npc_ids_by_aim") or []
            declared = leve.get("target_actor_classes_by_aim") or [
                leve.get("target_actor_classes") or []
            ]
            with self.subTest(leve=leve["guildleve_id"]):
                wanted = {spawn_id for roster in rosters for spawn_id in roster}
                if wanted:
                    self.assertEqual(wanted - rows.get(area, set()), set())
                else:
                    for aim in declared:
                        if aim:
                            self.assertTrue(classes.get(area, set()) & set(aim))
                checked += bool(wanted or any(declared))
        self.assertGreater(checked, 300)


class ContentMobDropsTests(unittest.TestCase):
    """data/content_mob_drops.yaml: drops for Behest and guildleve mobs by actor class."""

    @classmethod
    def setUpClass(cls):
        cls.classes = yaml.safe_load(
            (ROOT / "data/content_mob_drops.yaml").read_text()
        )["classes"]

    def test_rows_name_seeded_classes_and_items(self):
        actor_classes = {row[0] for row in _seed_rows("actor_class")}
        items = load_yaml(ROOT / "data/enums/item.yaml")["values"]
        for class_id, rows in self.classes.items():
            with self.subTest(class_id=class_id):
                self.assertIn(class_id, actor_classes)
                self.assertTrue(rows)
                self.assertEqual(len({row["item"] for row in rows}), len(rows))
                for row in rows:
                    self.assertEqual(set(row), {"item", "quantity", "chance"})
                    self.assertIn(row["item"], items)
                    self.assertGreater(row["quantity"], 0)
                    self.assertGreater(row["chance"], 0)
                    self.assertLessEqual(row["chance"], 100)

    def test_every_behest_objective_class_has_drops(self):
        text = (ROOT / "scripts/data/behests.lua").read_text()
        objective_classes = {
            int(value) for value in re.findall(r"classId\s*=\s*(\d+)", text)
        }
        self.assertEqual(len(objective_classes), 116)
        self.assertLessEqual(objective_classes, set(self.classes))

    def test_a_species_with_field_drops_repeats_its_field_list(self):
        zone = load_yaml(ROOT / "data/zones/central_shroud/mobs.yaml")
        field = zone["templates"]["sabletooth_spriggan_1004"]["loot"]["drops"]
        self.assertEqual(self.classes[2106214], field)
        # The passive hoverfly swarm's field list also covers its leve stand-ins.
        zone = load_yaml(ROOT / "data/zones/cassiopeia_hollow/mobs.yaml")
        field = zone["templates"]["hoverfly_swarm_39405"]["loot"]["drops"]
        self.assertEqual(self.classes[2105307], field)
        # The petit pudding leve class repeats its sibling class's row.
        self.assertEqual(self.classes[2203408], self.classes[2203407])
        for class_id in (2110701, 2110702, 2280146):
            self.assertNotIn(class_id, self.classes)

    def test_leve_classes_without_a_list_of_their_own_take_one(self):
        zone = load_yaml(ROOT / "data/zones/central_thanalan/mobs.yaml")
        field = zone["templates"]["corroded_coblyn_1026"]["loot"]["drops"]
        self.assertEqual(self.classes[2102127], field)
        for class_id, stand_in in (
            (2202202, 2202205),
            (2204002, 2104001),
            (2206507, 2206506),
            (2206514, 2206513),
            (2200112, 2100104),
            (2201704, 2101701),
            (2206209, 2106201),
            (2202608, 2102605),
            (9111237, 2102003),
            (2280101, 2102003),
            (2280105, 2102007),
        ):
            with self.subTest(class_id=class_id):
                self.assertEqual(self.classes[class_id], self.classes[stand_in])

    def test_other_species_carry_element_and_family_rows(self):
        self.assertEqual(
            self.classes[2100101],
            [
                {"item": "WIND_SHARD", "quantity": 1, "chance": 12},
                {"item": "WIND_CRYSTAL", "quantity": 1, "chance": 2},
                {"item": "WIND_CLUSTER", "quantity": 1, "chance": 0.25},
                {"item": "PUK_EGG", "quantity": 1, "chance": 1},
                {"item": "PUK_WING", "quantity": 1, "chance": 5},
            ],
        )
        self.assertEqual(
            self.classes[2104001],
            [
                {"item": "EARTH_SHARD", "quantity": 1, "chance": 12},
                {"item": "EARTH_CRYSTAL", "quantity": 1, "chance": 2},
                {"item": "EARTH_CLUSTER", "quantity": 1, "chance": 0.25},
                {"item": "RAT_TAIL", "quantity": 1, "chance": 5},
                {"item": "RAT_PELT", "quantity": 1, "chance": 5},
                {"item": "RAT_FUR", "quantity": 1, "chance": 5},
            ],
        )


class CastrumCofferKeyTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        zone = load_yaml(ROOT / "data/zones/mor_dhona/mobs.yaml")
        cls.templates = zone["templates"]
        cls.placed = {spawn["template"] for spawn in zone["spawns"].values()}

    def test_placed_coffers_have_a_key_dropper(self):
        items = load_yaml(ROOT / "data/enums/item.yaml")["values"]
        coffers = {
            row["id"]: row
            for row in load_yaml(ROOT / "data/open_world_coffers.yaml")["coffers"]
        }
        dropped = set()
        for name in self.placed:
            for drop in self.templates[name].get("loot", {}).get("drops", []):
                value = items[drop["item"]]
                dropped.add(value["id"] if isinstance(value, dict) else value)
        for coffer_id in ("castrum_copper", "castrum_gold"):
            with self.subTest(coffer_id=coffer_id):
                self.assertIn(coffers[coffer_id]["key_item"], dropped)

    def test_each_vanguard_drops_its_key_and_the_garlean_materials(self):
        materials = (
            "GARLEAN_STEEL_JOINT",
            "GARLEAN_STEEL_PLATE",
            "GARLEAN_FIBER",
            "GARLEAN_RUBBER",
            "LEGIONARY_VISOR",
        )
        for actor, key in (
            (39717, "COPPER_CASTRUM_COFFER_KEY"),
            (39718, "SILVER_CASTRUM_COFFER_KEY"),
            (39719, "GOLD_CASTRUM_COFFER_KEY"),
        ):
            name = f"magitek_vanguard_h_i_{actor}"
            with self.subTest(template=name):
                self.assertIn(name, self.placed)
                drops = self.templates[name]["loot"]["drops"]
                for item in (key, *materials):
                    self.assertIn({"item": item, "quantity": 1, "chance": 5}, drops)


def _zone_mobs(zone: str) -> dict:
    return load_yaml(ROOT / "data" / "zones" / zone / "mobs.yaml")


def _spawns_of(zone: str, template: str) -> list[dict]:
    return [r for r in _zone_mobs(zone)["spawns"].values() if r["template"] == template]


class CapturedRoadMonsterTests(unittest.TestCase):
    # (class, x, z, level) from xivl-captures derived/spawn_observations.csv
    SIGHTINGS = (
        (2100502, 897.872, 1084.568, 23),
        (2100502, 898.125, 1073.922, 21),
        (2104217, 840.624, 1155.199, 26),
        (2104217, 894.006, 1113.847, 24),
    )

    def test_each_sighting_has_its_monster_nearby(self):
        data = _zone_mobs("south_shroud")
        pools = load_yaml(ROOT / "data" / "mob_pools.yaml")["pools"]
        for actor_class, x, z, level in self.SIGHTINGS:
            near = [
                row
                for row in data["spawns"].values()
                if pools[data["templates"][row["template"]]["pool"]]["actor_class_id"]
                == actor_class
                and (row["at"][0] - x) ** 2 + (row["at"][2] - z) ** 2 <= 75**2
                and row["level"][0] <= level <= row["level"][1]
            ]
            self.assertTrue(near, (actor_class, x, z, level))


class MapMarkerLevelTests(unittest.TestCase):
    # Map cells are 100 yalms. Bands are CALIBRATION from fan-map markers.
    THANALAN = (27, 31)
    LA_NOSCEA = (25, 30)

    def test_spawns_take_the_band_of_their_nearest_marker(self):
        cases = (
            (
                "western_thanalan",
                "drifting_dud_1049",
                self.THANALAN,
                {(8, 22): (23, 26)},
            ),
            (
                "western_thanalan",
                "aldgoat_billy_1047",
                self.THANALAN,
                {(15, 27): (20, 22), (11, 25): (23, 26), (9, 25): (28, 29)},
            ),
            (
                "western_thanalan",
                "cactuar_1048",
                self.THANALAN,
                {
                    (12, 28.5): (20, 22),
                    (11, 30.5): (23, 26),
                    (8.5, 29): (28, 29),
                    (17, 31.5): (23, 25),
                },
            ),
            (
                "western_la_noscea",
                "puk_hatchling_1064",
                self.LA_NOSCEA,
                {(15, 21): (10, 12), (13, 20): (10, 12), (16, 24): (17, 19)},
            ),
        )
        for zone, template, origin, markers in cases:
            for row in _spawns_of(zone, template):
                cell = (origin[0] + row["at"][0] / 100, origin[1] + row["at"][2] / 100)
                marker = min(
                    markers,
                    key=lambda m: (m[0] - cell[0]) ** 2 + (m[1] - cell[1]) ** 2,
                )
                self.assertEqual(tuple(row["level"]), markers[marker], (template, row))

    def test_cockatrices_and_gnats_keep_their_bands(self):
        birds = _spawns_of("northern_thanalan", "cockatrice_1318")
        self.assertEqual({tuple(r["level"]) for r in birds}, {(50, 54)})
        gnats = collections.Counter(
            tuple(r["level"]) for r in _spawns_of("southern_thanalan", "pus_gnat_1329")
        )
        self.assertEqual(gnats, {(45, 47): 8, (47, 49): 3, (40, 43): 25})


class AmbientRespawnTests(unittest.TestCase):
    def test_ordinary_ambient_monsters_wait_180_seconds(self):
        pools = load_yaml(ROOT / "data" / "mob_pools.yaml")["pools"]
        for path in sorted((ROOT / "data" / "zones").glob("*/mobs.yaml")):
            for name, template in (load_yaml(path).get("templates") or {}).items():
                attributes = template["attributes"]
                if (
                    not attributes.get("is_ambient")
                    or pools[template["pool"]].get("is_notorious")
                    or name == "burned_brother_39810"
                ):
                    continue
                self.assertIn(attributes["respawn_time"], (30, 180, 300), (path, name))


class CampPlacementTests(unittest.TestCase):
    def test_drybone_battlewarden_stands_at_the_observed_spot(self):
        # navmut observation 77cf3f04-1562-45b8-8838-48162ff65b0e. It sits 22 yalms
        # from the camp master, who stands beside the aetheryte.
        spawns = yaml.safe_load(
            (ROOT / "data/zones/eastern_thanalan/spawns.yaml").read_text()
        )["spawns"]
        by_name = {s["unique_id"]: s for s in spawns}
        warden = by_name["Drybone_Battlewarden"]
        self.assertAlmostEqual(warden["position_x"], 1243.934, places=3)
        self.assertAlmostEqual(warden["position_z"], -559.968, places=3)
        master = by_name["Doesfolg"]
        gap = (
            (warden["position_x"] - master["position_x"]) ** 2
            + (warden["position_z"] - master["position_z"]) ** 2
        ) ** 0.5
        self.assertGreater(gap, 10.0)


if __name__ == "__main__":
    unittest.main()
