from __future__ import annotations

import csv
import math
import struct
import re
import sys
import unittest
from collections import Counter
from pathlib import Path

import yaml

if len(sys.argv) != 2:
    raise RuntimeError("usage: gathering_fishing_catalog_tests.py <repo-root>")

REPO_ROOT = Path(sys.argv.pop()).resolve()
sys.path.insert(0, str(REPO_ROOT))

import tools.dbtool as dbtool  # noqa: E402
from tools.codegen import engine  # noqa: E402
from tools.codegen.build_status_effect_tables import (  # noqa: E402
    emit_lua as emit_status_lua,
    emit_sql as emit_status_sql,
    load_flag_bits,
    load_manifest as load_status_manifest,
    validate as validate_status_manifest,
)
from tools.codegen.enum_pins import load_pins  # noqa: E402

EXPECTED_COUNTS = {
    "gathering_points": 3321,
    "gathering_pools": 70,
    "gathering_pool_items": 306,
    "fishing_pools": 44,
    "fishing_pool_items": 237,
    "fishing_areas": 60,
    "fishing_bait": 22,
}

EXPECTED_STATUS_ROWS = {
    223175: ("expert_mining", 9, 2, 0, 0, 0, 0, 30328, 30331),
    223176: ("expert_logging", 9, 2, 0, 0, 0, 0, 30328, 30331),
    223177: ("expert_harvesting", 9, 2, 0, 0, 0, 0, 30328, 30331),
    223178: ("expert_fishing", 9, 2, 0, 0, 0, 0, 30328, 30331),
    223179: ("expert_spearfishing", 9, 2, 0, 0, 0, 0, 30328, 30331),
    223198: ("crafters_grace", 9, 2, 0, 0, 0, 0, 30328, 30331),
    223199: ("gatherers_grace", 9, 2, 0, 0, 0, 0, 30328, 30331),
    223201: ("stealth", 536871323, 2, 0, 0, 0, 0, 30328, 30331),
    223202: ("stealth_ii", 536871323, 2, 0, 0, 0, 0, 30328, 30331),
    223203: ("stealth_iii", 536871323, 2, 0, 0, 0, 0, 30328, 30331),
    223204: ("stealth_iv", 536871323, 2, 0, 0, 0, 0, 30328, 30331),
    230001: ("synthesis_support", 1, 1, 0, 0, 0, 0, 30328, 30331),
    230100: ("gathering_success", 9, 2, 0, 1, 1, 1, 30328, 30331),
    230101: ("gathering_yield", 9, 2, 0, 1, 1, 1, 30328, 30331),
    230102: ("gathering_quality", 9, 2, 0, 1, 1, 1, 30328, 30331),
    230103: ("gathering_attempt", 9, 2, 0, 1, 1, 1, 30328, 30331),
    230104: ("gathering_ward", 9, 2, 0, 1, 1, 1, 30328, 30331),
    230105: ("gathering_sense", 9, 2, 0, 1, 1, 1, 30328, 30331),
    230106: ("gathering_search", 536870921, 2, 0, 1, 1, 1, 30328, 30331),
    230107: ("gathering_truth", 9, 2, 0, 1, 1, 1, 30328, 30331),
    230108: ("gathering_eluder", 9, 2, 0, 1, 1, 1, 30328, 30331),
    230109: ("gathering_favor", 9, 2, 0, 1, 1, 1, 30328, 30331),
    230110: ("gathering_resolve", 9, 2, 0, 1, 1, 1, 30328, 30331),
    230111: ("gathering_experience", 9, 2, 0, 1, 1, 1, 30328, 30331),
    230112: ("gathering_remainder", 9, 2, 0, 1, 1, 1, 30328, 30331),
    230113: ("fingerprints_of_the_gods", 9, 2, 0, 1, 1, 1, 30328, 30331),
}
NEW_GATHERING_STATUSES = {
    "GATHERING_SUCCESS": 230100,
    "GATHERING_YIELD": 230101,
    "GATHERING_PRIMARY_ATTRIBUTE": 230102,
    "GATHERING_SECONDARY_ATTRIBUTE": 230103,
    "GATHERING_WARD": 230104,
    "GATHERING_SENSE": 230105,
    "GATHERING_SEARCH": 230106,
    "GATHERING_TRUTH": 230107,
    "GATHERING_ELUDER": 230108,
    "GATHERING_FAVOR": 230109,
    "GATHERING_RESOLVE": 230110,
    "GATHERING_EXPERIENCE": 230111,
    "GATHERING_REMAINDER": 230112,
}


def _top_level_tuples(values: str) -> list[str]:
    tuples: list[str] = []
    start: int | None = None
    depth = 0
    quoted = False
    index = 0
    while index < len(values):
        char = values[index]
        if quoted:
            if char == "'":
                if index + 1 < len(values) and values[index + 1] == "'":
                    index += 2
                    continue
                quoted = False
        elif char == "'":
            quoted = True
        elif char == "(":
            if depth == 0:
                start = index
            depth += 1
        elif char == ")":
            depth -= 1
            if depth < 0:
                raise ValueError("unbalanced SQL values")
            if depth == 0:
                assert start is not None
                tuples.append(values[start : index + 1])
                start = None
        index += 1
    if quoted or depth != 0 or start is not None:
        raise ValueError("unterminated SQL values")
    return tuples


def _parse_tuple(raw: str) -> tuple[str, ...]:
    row = next(
        csv.reader(
            [raw[1:-1]],
            delimiter=",",
            quotechar="'",
            doublequote=True,
            skipinitialspace=True,
        )
    )
    return tuple(value.strip() for value in row)


def _insert_parts(statement: str):
    match = re.search(
        r"INSERT\s+INTO\s+`?([A-Za-z0-9_]+)`?\s*"
        r"(?:\(([^)]*)\))?\s+VALUES\s*(.*)",
        statement,
        re.IGNORECASE | re.DOTALL,
    )
    if match is None:
        return None
    raw_columns = match.group(2)
    columns = None
    if raw_columns is not None:
        columns = tuple(column.strip().strip("`") for column in raw_columns.split(","))
    rows = [_parse_tuple(raw) for raw in _top_level_tuples(match.group(3))]
    return match.group(1), columns, rows


def _insert_rows(
    path: Path,
) -> tuple[dict[str, list[tuple[str, ...]]], dict[str, tuple[str, ...]]]:
    rows_by_table: dict[str, list[tuple[str, ...]]] = {}
    columns_by_table: dict[str, tuple[str, ...]] = {}
    for statement in dbtool.SplitSqlStatements(path.read_text(encoding="utf-8")):
        parsed = _insert_parts(statement)
        if parsed is None:
            continue
        table, columns, rows = parsed
        rows_by_table.setdefault(table, []).extend(rows)
        if columns is not None:
            previous = columns_by_table.setdefault(table, columns)
            if previous != columns:
                raise AssertionError(f"{path.name}: inconsistent columns for {table}")
    return rows_by_table, columns_by_table


DEFINITION_PRODUCTS = {
    "gathering_points": (
        "gathering",
        "points",
        "id zoneId placeId placeName gatheringType classId commandId grade minLevel posX posY posZ rot radius actorClassId itemPoolId label hidden requiresTruth",
        "u32 u32 u32 string gather u8 u32 u8 u8 f32 f32 f32 f32 f32 u32 u32 string bool bool",
        "id",
    ),
    "gathering_pools": (
        "gathering",
        "pools",
        "id placeId actionCommand gatheringType minLevel label",
        "u32 u32 u16 gather u8 string",
        "id",
    ),
    "gathering_pool_items": (
        "gathering",
        "poolItems",
        "poolId itemId itemName weight minQuantity maxQuantity sweetSpot requiredQuestId minPhase",
        "u32 u32 string weight u8 u8 optional quest phase",
        "poolId itemId",
    ),
    "fishing_pools": (
        "fishing",
        "pools",
        "id placeId gatheringType grade waterType label",
        "u32 u32 lower u8 lower string",
        "id",
    ),
    "fishing_pool_items": (
        "fishing",
        "poolItems",
        "poolId itemId weight minDepth maxDepth sweetSpot difficulty minRank requiredQuestId minPhase",
        "u32 u32 weight u8 u8 optional u8 u8 quest phase",
        "poolId itemId",
    ),
    "fishing_areas": (
        "fishing",
        "areas",
        "id zoneId placeId placeName region grade anchorX anchorZ fishingPoolId spearfishingPoolId waterType",
        "u32 u32 u32 string u8 u8 f32 f32 u32 u32 lower",
        "id",
    ),
    "fishing_bait": (
        "fishing",
        "baitRules",
        "itemId waterType poolId biteBonus weightMultiplier lureLossChance",
        "u32 lower u32 f64 f64 f64",
        "itemId waterType poolId",
    ),
}
_ITEM_VALUES = {
    f"bahamut.item.{name}": int(value)
    for name, value in re.findall(
        r"^    ([A-Z][A-Z0-9_]*)\s*= (\d+),$",
        (REPO_ROOT / "scripts/enum/item.lua").read_text(encoding="utf-8"),
        re.MULTILINE,
    )
}


def _quest_values() -> dict[str, int]:
    values: dict[str, int] = {}
    group = category = None
    for line in (
        (REPO_ROOT / "scripts/enum/quest.lua").read_text(encoding="utf-8").splitlines()
    ):
        if match := re.fullmatch(r"bahamut\.quest\.([a-z]\w*) =", line):
            group, category = match[1], None
        elif match := re.fullmatch(r"    ([a-z]\w*) =", line):
            category = match[1]
        elif (
            (match := re.match(r"        ([A-Z][A-Z0-9_]*) = (\d+),", line))
            and group
            and category
        ):
            values[f"bahamut.quest.{group}.{category}.{match[1]}"] = int(match[2])
    return values


_QUEST_VALUES = _quest_values()


EXPECTED_NODE_POLICY = {
    "normalGroupLimit": 48,
    "normalSpacing": 20,
    "normalReuseDistinctMinimum": 2,
    "excludeJustDepleted": True,
    "truthCandidateLimit": 48,
    "truthMinerSpacing": 20,
    "truthSelectionBucketSeconds": 600,
    "truthRevealLeaseSeconds": 600,
}


def _definition_arrays(family: str):
    data = yaml.safe_load(
        (REPO_ROOT / "data" / f"{family}.yaml").read_text(encoding="utf-8")
    )

    def camel(name: str) -> str:
        return re.sub(r"_([a-z])", lambda match: match[1].upper(), name)

    if family == "gathering":
        policy = {camel(field): value for field, value in data.pop("policy").items()}
        if policy != EXPECTED_NODE_POLICY or any(
            type(policy[field]) is not type(expected)
            for field, expected in EXPECTED_NODE_POLICY.items()
        ):
            raise AssertionError("unexpected selected node policy")
    return {
        camel(array): [
            {camel(field): (value, str(value)) for field, value in row.items()}
            for row in rows
        ]
        for array, rows in data.items()
    }


def _definition_normalized_type(raw: str) -> str:
    folded = re.sub(r"[_ -]", "", raw.lower())
    aliases = {
        "mine": "mining",
        "mineraldeposit": "mining",
        "mineraldeposits": "mining",
        "quarry": "quarrying",
        "log": "logging",
        "tree": "logging",
        "maturetree": "logging",
        "maturetrees": "logging",
        "harvest": "harvesting",
        "fish": "fishing",
        "fishingspot": "fishing",
        "schooloffish": "fishing",
        "spearfish": "spearfishing",
        "spearfishingspot": "spearfishing",
    }
    return aliases.get(folded, folded)


class GatheringFishingCatalogDataTests(unittest.TestCase):
    def test_activity_catalogs_have_no_sql_seed(self) -> None:
        discovered = {path.name for path in dbtool.FindSqlFiles()}
        self.assertFalse({table + ".sql" for table in EXPECTED_COUNTS} & discovered)
        self.assertFalse(set(EXPECTED_COUNTS) & set(dbtool.REQUIRED_SCHEMA_TABLES))

    def test_status_catalog_rows_match_source_data_and_generated_outputs(self) -> None:
        manifest = load_status_manifest(REPO_ROOT)
        validate_status_manifest(manifest)
        pins_path = REPO_ROOT / "data" / "enums" / "status_effect.yaml"
        pins = load_pins(pins_path)
        self.assertEqual(
            NEW_GATHERING_STATUSES,
            {
                name: pin.value
                for name, pin in pins.items()
                if name in NEW_GATHERING_STATUSES
            },
        )
        self.assertEqual(
            (REPO_ROOT / "scripts" / "enum" / "status_effect.lua").read_text(
                encoding="utf-8"
            ),
            emit_status_lua(
                manifest,
                pins,
                extra_tables=engine.render_extra_tables(REPO_ROOT, pins_path),
            ),
        )
        status_sql_path = REPO_ROOT / "sql" / "status_effects.sql"
        self.assertEqual(
            status_sql_path.read_text(encoding="utf-8"),
            emit_status_sql(
                manifest,
                load_flag_bits(REPO_ROOT / "data" / "enums" / "status_effect.yaml"),
            ),
        )
        status_rows, _ = _insert_rows(status_sql_path)
        rows = {int(row[0]): row for row in status_rows["status_effects"]}
        self.assertEqual(129, len(rows))
        for status_id, expected in EXPECTED_STATUS_ROWS.items():
            with self.subTest(status_id=status_id):
                actual = rows[status_id]
                self.assertEqual(
                    (
                        str(status_id),
                        expected[0],
                        *(str(value) for value in expected[1:]),
                    ),
                    actual,
                )

        effects = {
            effect["value"]: effect
            for group in manifest["groups"]
            for effect in group["effects"]
        }
        for status_id in EXPECTED_STATUS_ROWS:
            self.assertIn(status_id, effects)
            self.assertIn("sql", effects[status_id])

    def _assert_definition_projection(self, family: str) -> None:
        arrays = _definition_arrays(family)
        products = {
            table: spec
            for table, spec in DEFINITION_PRODUCTS.items()
            if spec[0] == family
        }
        self.assertEqual(set(arrays), {spec[1] for spec in products.values()})
        for table, (_family, array, member_names, kinds, key_names) in products.items():
            members = member_names.split()
            types = kinds.split()
            self.assertEqual(len(members), len(types))
            required = {
                member
                for member, kind in zip(members, types)
                if kind not in ("optional", "quest", "phase")
            }
            actual = arrays[array]
            count = EXPECTED_COUNTS[table]
            if table == "gathering_points":
                self.assertEqual(len(actual), count + 20)
                private = [row for row in actual if "guildlevePrivateOnly" in row]
                self.assertEqual(
                    [row["id"][0] for row in private], list(range(2942, 2962))
                )
                for row in private:
                    self.assertEqual(set(row), set(members) | {"guildlevePrivateOnly"})
                    self.assertIs(row["guildlevePrivateOnly"][0], True)
                actual = [row for row in actual if "guildlevePrivateOnly" not in row]
            self.assertEqual(len(actual), count)
            keys = [tuple(row[key][0] for key in key_names.split()) for row in actual]
            self.assertEqual(keys, sorted(keys))
            self.assertEqual(len(keys), len(set(keys)))
            if table == "gathering_points":
                self.assertEqual(
                    [key[0] for key in keys],
                    [*range(1, 2942), *range(2962, 3342)],
                )
            if table == "fishing_areas":
                self.assertEqual([key[0] for key in keys], list(range(1, count + 1)))
            for index, definition in enumerate(actual):
                with self.subTest(table=table, row=index + 1):
                    self.assertLessEqual(required, set(definition))
                    self.assertLessEqual(set(definition), set(members))
                    for member, kind in zip(members, types):
                        if member not in definition:
                            continue
                        value, _token = definition[member]
                        with self.subTest(field=member):
                            if kind in ("string", "gather", "lower"):
                                self.assertIs(type(value), str)
                                if kind == "gather":
                                    self.assertEqual(
                                        value, _definition_normalized_type(value)
                                    )
                                elif kind == "lower":
                                    self.assertEqual(value, value.lower())
                            elif kind == "bool":
                                self.assertIs(type(value), bool)
                            elif kind in ("f32", "f64"):
                                self.assertIn(type(value), (int, float))
                                packing = ">f" if kind == "f32" else ">d"
                                self.assertTrue(
                                    math.isfinite(
                                        struct.unpack(
                                            packing, struct.pack(packing, float(value))
                                        )[0]
                                    )
                                )
                            else:
                                self.assertIs(type(value), int)
                                if member == "itemId":
                                    self.assertIn(value, _ITEM_VALUES.values())
                                if kind == "optional":
                                    self.assertTrue(-128 <= value <= 127)
                                elif kind == "quest":
                                    self.assertIn(value, _QUEST_VALUES.values())
                                elif kind == "phase":
                                    self.assertIn("requiredQuestId", definition)
                                    self.assertTrue(0 <= value < 1 << 32)
                                elif kind == "weight":
                                    self.assertTrue(1 <= value <= 0x7FFFFFFF)
                                else:
                                    bits = int(kind[1:])
                                    self.assertTrue(0 <= value < 1 << bits)

    def test_gathering_definitions_are_complete_and_keep_namespaces(
        self,
    ) -> None:
        self._assert_definition_projection("gathering")
        gathering = _definition_arrays("gathering")
        fishing = _definition_arrays("fishing")
        land_ids = {row["id"][0] for row in gathering["pools"]}
        fish_ids = {row["id"][0] for row in fishing["pools"]}
        self.assertEqual(len(land_ids & fish_ids), 32)
        spear = [
            row
            for row in gathering["points"]
            if row["gatheringType"][0] == "spearfishing"
        ]
        self.assertEqual(len(spear), 165)
        public_spear = [
            row for row in spear if not row.get("guildlevePrivateOnly", (False, ""))[0]
        ]
        self.assertEqual(len(public_spear), 157)
        self.assertTrue(
            all(row["itemPoolId"][0] in land_ids & fish_ids for row in public_spear)
        )
        private_spear = [row for row in spear if row not in public_spear]
        self.assertEqual(
            [
                (
                    row["id"][0],
                    row["zoneId"][0],
                    row["placeId"][0],
                    row["itemPoolId"][0],
                )
                for row in private_spear
            ],
            [
                (2946, 130, 1008, 10082),
                (2947, 130, 1008, 10082),
                (2952, 135, 1009, 10092),
                (2953, 135, 1009, 10092),
                (2958, 154, 2016, 20162),
                (2959, 154, 2016, 20162),
                (2960, 151, 2013, 20132),
                (2961, 151, 2013, 20132),
            ],
        )
        fishing_pools = {row["id"][0]: row for row in fishing["pools"]}
        for row in private_spear:
            pool = fishing_pools[row["itemPoolId"][0]]
            self.assertEqual(pool["gatheringType"][0], "spearfishing")
            self.assertEqual(pool["placeId"][0], row["placeId"][0])
            self.assertTrue(
                any(
                    area["zoneId"][0] == row["zoneId"][0]
                    and area["placeId"][0] == row["placeId"][0]
                    and area["spearfishingPoolId"][0] == row["itemPoolId"][0]
                    for area in fishing["areas"]
                )
            )
        edge = next(row for row in gathering["points"] if row["id"][0] == 737)
        self.assertEqual(edge["placeName"][0], "Horizon's Edge")

    def test_catalyst_pools_have_an_ordinary_point(self) -> None:
        gathering = _definition_arrays("gathering")
        for pool_id, item_id in ((20203, 10013011), (20281, 10013009)):
            with self.subTest(pool=pool_id):
                self.assertTrue(
                    any(
                        row["poolId"][0] == pool_id and row["itemId"][0] == item_id
                        for row in gathering["poolItems"]
                    )
                )
                self.assertTrue(
                    any(
                        row["itemPoolId"][0] == pool_id
                        and not row["hidden"][0]
                        and not row["requiresTruth"][0]
                        and "guildlevePrivateOnly" not in row
                        for row in gathering["points"]
                    )
                )

    def test_catalyst_area_point_counts(self) -> None:
        # (place, type, pool): (ordinary, Truth)
        humblehearth = {
            ("mining", 20201): (35, 3),
            ("quarrying", 20202): (18, 4),
            ("logging", 20203): (36, 5),
            ("harvesting", 20204): (47, 9),
            ("spearfishing", 20202): (7, 2),
        }
        treespeak = {
            ("mining", 20281): (55, 9),
            ("quarrying", 20282): (28, 3),
            ("logging", 20283): (37, 6),
            ("harvesting", 20284): (69, 7),
        }
        expected = {
            (place, zone, grade, kind, pool, truth): count
            for place, zone, grade, groups in (
                (2020, 150, 4, humblehearth),
                (2028, 152, 5, treespeak),
            )
            for (kind, pool), counts in groups.items()
            for truth, count in zip((False, True), counts)
        }
        actual: Counter = Counter()
        for row in _definition_arrays("gathering")["points"]:
            if not 2962 <= row["id"][0] <= 3341:
                continue
            self.assertEqual(row["hidden"][0], row["requiresTruth"][0])
            actual[
                tuple(
                    row[key][0]
                    for key in (
                        "placeId",
                        "zoneId",
                        "grade",
                        "gatheringType",
                        "itemPoolId",
                        "requiresTruth",
                    )
                )
            ] += 1
        self.assertEqual(dict(actual), expected)

    def test_fishing_definitions_are_complete(self) -> None:
        self._assert_definition_projection("fishing")


if __name__ == "__main__":
    unittest.main()
