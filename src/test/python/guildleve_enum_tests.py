from __future__ import annotations

import pathlib
import hashlib
import json
import re

import yaml
import sys
import tempfile
import unittest

ROOT = pathlib.Path(sys.argv.pop() if len(sys.argv) > 1 else ".").resolve()
sys.path.insert(0, str(ROOT))

from tools.codegen.build_guildleve_table import (  # noqa: E402
    emit_lua,
    enum_members,
    read_ids,
    read_local_catalog,
    scan_local_definitions,
)
from tools.codegen.enum_pins import EnumPinError  # noqa: E402


STARTER_MEMBERS = [
    ("MEET_THE_FLINT_STONES", 3200),
    ("A_TASTE_OF_HONEY", 3400),
    ("HELP_WITH_THE_HERRING", 3600),
    ("THE_BURNING_BRUSH", 4000),
    ("HUNTING_FOR_HIVES", 4200),
    ("NUTRITIOUS_FISHES", 4400),
    ("STONES_OF_FLINT", 4800),
    ("HONEY_TEA_FOR_TWO", 5000),
    ("SALMON_FOR_THE_MASSES", 5200),
    ("MY_VERY_FIRST_ADVENTURE", 10801),
    ("MOLES_FOR_THE_MAULING", 11601),
    ("SPORE_SPOOR", 12401),
]


def local_symbols() -> dict[str, int]:
    values = yaml.safe_load((ROOT / "data/enums/guildleve.yaml").read_bytes())["values"]
    return {name: value["id"] for name, value in values.items()}


def row(values: str) -> tuple[int, ...]:
    return tuple(int(value) for value in values.split(","))


STARTER_ROWS = {
    3200: row(
        "3200,2,1,0,1,1280002,20029,20005,11021,0,31001,40013,30,39,10,3,0,0,0,12000060,0,0,0,0,0,0,0"
    ),
    3400: row(
        "3400,2,1,0,1,1280002,20029,20005,11021,0,31003,40013,30,40,10,3,0,0,0,12000064,0,0,0,0,0,0,0"
    ),
    3600: row(
        "3600,2,1,0,1,1280002,20029,20005,11021,0,31004,40013,30,41,10,3,0,0,0,12000144,0,0,0,0,0,0,0"
    ),
    4000: row(
        "4000,2,3,0,1,1280032,20029,20005,11021,0,31001,40025,30,39,10,3,0,0,0,12000060,0,0,0,0,0,0,0"
    ),
    4200: row(
        "4200,2,3,0,1,1280032,20029,20005,11021,0,31003,40025,30,40,10,3,0,0,0,12000064,0,0,0,0,0,0,0"
    ),
    4400: row(
        "4400,2,3,0,1,1280032,20029,20005,11021,0,31004,40025,30,41,10,3,0,0,0,12000145,0,0,0,0,0,0,0"
    ),
    4800: row(
        "4800,2,2,0,1,1280062,20029,20005,11021,0,31001,40038,30,39,10,3,0,0,0,12000060,0,0,0,0,0,0,0"
    ),
    5000: row(
        "5000,2,2,0,1,1280062,20029,20005,11021,0,31003,40038,30,40,10,3,0,0,0,12000064,0,0,0,0,0,0,0"
    ),
    5200: row(
        "5200,2,2,0,1,1280062,20029,20005,11021,0,31004,40038,30,41,10,3,0,0,0,12000146,0,0,0,0,0,0,0"
    ),
    10801: row(
        "10801,1,1,0,1,1280002,20021,20005,10011,0,0,40013,30,0,10,3,0,0,0,0,0,0,0,3204001,0,0,0"
    ),
    11601: row(
        "11601,1,3,0,1,1280032,20021,20005,10011,0,0,40025,30,0,10,3,0,0,0,0,0,0,0,3205702,0,0,0"
    ),
    12401: row(
        "12401,1,2,0,1,1280062,20021,20005,10011,0,0,40038,30,0,10,3,0,0,0,0,0,0,0,3205901,0,0,0"
    ),
}


def read_sql_rows() -> dict[int, tuple[int, ...]]:
    prefix = "INSERT INTO guildleve VALUES ("
    rows: dict[int, tuple[int, ...]] = {}
    for line in (
        (ROOT / "sql" / "guildleve.sql").read_text(encoding="utf-8").splitlines()
    ):
        if not line.startswith(prefix):
            continue
        values = row(line[len(prefix) : -2])
        rows[values[0]] = values
    return rows


REGIONAL_DEFINITIONS = ROOT / "scripts/guildleves/regional.lua"
_REGIONAL_ROW = re.compile(
    r"\{ id = bahamut\.guildleve\.(?P<symbol>\w+), director = '(?P<director>\w+)'"
    r"(?:, content = '(?P<content>\w+)')? \}"
)
# The objective mode fixes the client Director class and the shared content route.
OBJECTIVE_ROUTES = {
    "kill_all": ("PrivateGLBattleSweepNormal", "Battlecraft"),
    "kill_for_items": ("PrivateGLBattleGatherNormal", "Battlecraft"),
    "kill_and_collect": ("PrivateGLBattleSweepNormal", "Battlecraft"),
    "collect": ("PrivateGLBattleGatherNormal", "Stages"),
    "interact": ("PrivateGLBattleGatherNormal", "Stages"),
    "tutorial": ("PrivateGLBattleTutorial", "Stages"),
    "gather_items": ("PrivateGLBattleGatherNormal", "Fieldcraft"),
    "gather_points": ("PrivateGLHarvestFindPoint", "Fieldcraft"),
}
# A staged, runner or reveal block adds directed behavior within the same route.
DIRECTED_BLOCKS = (
    "stages",
    "runner",
    "runners",
    "reveal",
    "adds",
    "allies",
    "points",
    "supply",
    "survive",
)
# An escorted ally and a clear-credited item each need their own row layout.
ESCORT_ROUTE = ("PrivateGLBattleSweepEscort", "Battlecraft")
EPIC_ITEM_ROUTE = ("PrivateGLBattleSweepEpicInTime", "Battlecraft")
# A defense or a content command runs under its own client Director class.
DEFENSE_ROUTE = ("PrivateGLBattleSurviveNormal", "Battlecraft")
DETECT_ROUTE = ("PrivateGLBattleDetectNormal", "Battlecraft")
# A supply without a command is a carried item counted on the fifth row.
HUNT_ROUTE = ("PrivateGLBattleHuntNormal", "Battlecraft")
# A round counts on its own fifth row.
ROUND_OBJECTIVE = 10081
ROUND_ROUTE = ("PrivateGLBattleRoundNormal", "Battlecraft")
# A kill-for-items leve filed under objective 10051 summons on its item counts.
SUMMON_OBJECTIVE = 10051
SUMMON_ROUTE = ("PrivateGLBattleOrbNormal", "Battlecraft")


def read_regional_definitions() -> dict[str, dict]:
    # The formatter may align or wrap rows, so match a one-line canonical form.
    text = re.sub(r"\s+", " ", REGIONAL_DEFINITIONS.read_text(encoding="utf-8"))
    text = re.sub(r",\s*\}", " }", text)
    rows: dict[str, dict] = {}
    for match in _REGIONAL_ROW.finditer(text):
        symbol = match.group("symbol")
        if symbol in rows:
            raise ValueError(f"duplicate regional definition {symbol}")
        rows[symbol] = {
            "director": match.group("director"),
            "content": match.group("content"),
        }
    if len(rows) != text.count("{ id = bahamut.guildleve."):
        raise ValueError("unparsed regional definition row")
    return rows


class GuildleveEnumTests(unittest.TestCase):
    def test_placement_definitions_match_schema_and_counts(self) -> None:
        paths = sorted((ROOT / "data" / "guildleves").rglob("*.yaml"))
        self.assertEqual(len(paths), 482)
        rows = []
        for path in paths:
            data = yaml.safe_load(path.read_bytes())
            self.assertNotIn("enabled", data, path)
            self.assertNotIn("disabled_reason", data, path)
            self.assertEqual(data["guildleve_id"], int(path.stem), path)
            self.assertNotIn("source", data, path)
            rows.append(data)
        self.assertEqual(len({row["guildleve_id"] for row in rows}), 482)

    def test_supported_subset_is_emitted(self) -> None:
        members = enum_members(
            ROOT / "sql" / "guildleve.sql",
            ROOT / "data" / "enums" / "guildleve.yaml",
        )
        symbols = {
            value["id"]: name
            for name, value in yaml.safe_load(
                (ROOT / "data/enums/guildleve.yaml").read_bytes()
            )["values"].items()
        }
        self.assertEqual(
            members,
            sorted(
                STARTER_MEMBERS
                + [
                    ("MINING_BEARDED_ROCK", 3201),
                    ("HEAVY_MEDALS", 3203),
                    ("MINING_SKULL_VALLEY", 3216),
                    ("MAKING_MUSKETS_OUT_OF_MOLEHILLS", 3219),
                    ("MINING_BLOODSHORE", 3232),
                    ("MAKE_MORE_CUT_LESS", 3235),
                    ("LOGGING_BEARDED_ROCK", 3401),
                    ("TEAK_FOR_TWO", 3403),
                    ("LOGGING_SKULL_VALLEY", 3416),
                    ("OAK_ON_A_BOAT", 3419),
                    ("FIGHTING_THE_WOOD_BLIGHT", 3432),
                    ("GOING_AGAINST_THE_GRAIN", 3435),
                    ("FISHING_BEARDED_ROCK", 3601),
                    ("VIM_AND_VIGOR", 3603),
                    ("FISHING_SKULL_VALLEY", 3616),
                    ("BLOWFISH_FOR_THE_BLOWHARDS", 3619),
                    ("FISHING_BLOODSHORE", 3632),
                    ("DREAM_A_LITTLE_BREAM", 3635),
                    ("MINING_BLACK_BRUSH", 4001),
                    ("GET_TO_THE_COPPER", 4003),
                    ("MINING_DRYBONE", 4016),
                    ("SILVER_LININGS", 4019),
                    ("ASSAYING_HORIZONS_EDGE", 4032),
                    ("DESPERATELY_SEEKING_SPHENES", 4035),
                    ("LOGGING_BLACK_BRUSH", 4201),
                    ("WILLOW_PILLARS", 4203),
                    ("LOGGING_DRYBONE", 4216),
                    ("ASH_PILLARS", 4219),
                    ("LOGGING_THE_HORIZON", 4232),
                    ("OAK_PILLARS", 4235),
                    ("FISHING_BLACK_BRUSH", 4401),
                    ("CURING_GREYSCALE", 4403),
                    ("FISHING_DRYBONE", 4416),
                    ("CURING_THE_FLUX", 4419),
                    ("FISH_OUT_OF_WATER", 4464),
                    ("FULGURATING_FISHES", 4467),
                    ("MINING_BENTBRANCH", 4801),
                    ("BONES_FOR_THE_EYE", 4803),
                    ("MINING_EMERALD_MOSS", 4816),
                    ("ORE_FOR_THE_EYE", 4819),
                    ("MINING_TRANQUIL_PATHS", 4832),
                    ("CORPSE_CUPID", 4835),
                    ("LOGGING_BENTBRANCH", 5001),
                    ("ELM_WATERWHEELS", 5003),
                    ("LOGGING_EMERALD_MOSS", 5016),
                    ("WALNUT_WATERWHEELS", 5019),
                    ("LOGGING_TRANQUIL_PATHS", 5032),
                    ("WATERLOGGED", 5035),
                    ("FISHING_BENTBRANCH", 5201),
                    ("SEARCHING_FOR_CRAYFISH", 5203),
                    ("FISHING_EMERALD_MOSS", 5216),
                    ("FIGHTING_FOR_FISH", 5219),
                    ("FISHING_TRANQUIL_PATHS", 5264),
                    ("ONLY_THE_MONKE_ONKE", 5266),
                    ("GUILDLEVE_5", 5),
                    ("GUILDLEVE_6", 6),
                    ("GUILDLEVE_7", 7),
                    ("GUILDLEVE_8", 8),
                    ("GUILDLEVE_9", 9),
                    ("GUILDLEVE_10", 10),
                    ("GUILDLEVE_11", 11),
                    ("MISSING_TEETH", 10823),
                    ("SAVE_THE_LETTUCE_SAVE_THE_WORLD", 10861),
                    ("ANNEXING_THE_SHORE", 10862),
                    ("A_ROSELING_BY_ANY_OTHER_NAME", 10864),
                    ("SATING_THE_SIMIANS", 10865),
                    ("AN_IMP_IN_SHEEPS_CLOTHING", 10866),
                    ("FIEND_IN_THE_FLOCK", 10867),
                    ("GUILDLEVE_10869", 10869),
                    ("GUILDLEVE_10870", 10870),
                    ("GUILDLEVE_10871", 10871),
                    ("GUILDLEVE_10872", 10872),
                    ("GUILDLEVE_10873", 10873),
                    ("GUILDLEVE_10874", 10874),
                    ("GUILDLEVE_10875", 10875),
                    ("FORESTING_EMERALD_MOSS", 12441),
                    ("YARZONS_VS_THE_PILGRIMS", 12442),
                    ("THE_BLACK_RABBITS_ORE", 12443),
                    ("FUNGICIDE", 12444),
                    ("LACK_OF_HUMOURS", 12445),
                    ("TRICKS_OF_THE_TRADERS", 12446),
                    ("SAPPED_SAPLINGS", 12447),
                    ("HELP_THE_CHILDREN", 12448),
                    ("GUILDLEVE_12449", 12449),
                    ("GUILDLEVE_12450", 12450),
                    ("GUILDLEVE_12451", 12451),
                    ("GUILDLEVE_12452", 12452),
                    ("GUILDLEVE_12453", 12453),
                    ("GUILDLEVE_12454", 12454),
                    ("GUILDLEVE_12455", 12455),
                    ("ANNEXING_THE_VALLEY", 10881),
                    ("COLONIZING_THE_VALLEY", 10882),
                    ("CLAWS_AND_WINGS", 10883),
                    ("BURNING_DOWN_THE_HOUSES", 10884),
                    ("THE_SWARM", 10885),
                    ("SEND_THEM_PACKING", 10886),
                    ("HERBICIDE", 10887),
                    ("JELLYFISH_IN_A_BARREL", 10888),
                    ("GUILDLEVE_10889", 10889),
                    ("GUILDLEVE_10890", 10890),
                    ("GUILDLEVE_10891", 10891),
                    ("GUILDLEVE_10892", 10892),
                    ("GUILDLEVE_10893", 10893),
                    ("GUILDLEVE_10894", 10894),
                    ("GUILDLEVE_10895", 10895),
                    ("A_CLEAN_SALE", 10824),
                    ("GUILDLEVE_2", 2),
                    ("GUILDLEVE_3", 3),
                    ("GUILDLEVE_4", 4),
                    ("MY_VERY_FIRST_ADVENTURE_10802", 10802),
                    ("MOLE_PATROL", 10821),
                    ("UNSAVORY_RAMIFICATIONS", 10822),
                    ("A_BEARDFUL_OF_RATS", 10825),
                    ("EVIL_WEEVILS", 10826),
                    ("ANNEXING_THE_ROCK", 10827),
                    ("WHEN_BATS_CRY", 10828),
                    ("GUILDLEVE_10829", 10829),
                    ("GUILDLEVE_10830", 10830),
                    ("GUILDLEVE_10831", 10831),
                    ("GUILDLEVE_10832", 10832),
                    ("GUILDLEVE_10833", 10833),
                    ("GUILDLEVE_10834", 10834),
                    ("GUILDLEVE_10835", 10835),
                    ("TO_CATCH_A_THIEF", 10863),
                    ("ESCAPE_FROM_CELL_B17", 10868),
                    ("SOMETHING_IN_THE_WATER", 11621),
                    ("WEEVIL_PANIC", 11622),
                    ("SUCKING_BLOOD", 11625),
                    ("TUNNELING_TROUBLE", 11626),
                    ("SPRIGHTLY_SPRIGGANS", 11627),
                    ("CLEARING_BLACK_BRUSH", 11628),
                    ("GUILDLEVE_11602", 11602),
                    ("GUILDLEVE_11629", 11629),
                    ("GUILDLEVE_11630", 11630),
                    ("GUILDLEVE_11631", 11631),
                    ("GUILDLEVE_11632", 11632),
                    ("GUILDLEVE_11633", 11633),
                    ("GUILDLEVE_11634", 11634),
                    ("GUILDLEVE_11635", 11635),
                    ("FLAMBERTS_FORGETFULNESS", 11623),
                    ("COGWHEEL_SCRAMBLE", 11624),
                    ("GUILDLEVE_12402", 12402),
                    ("REFORESTING_BENTBRANCH", 12421),
                    ("CRUSHING_CHIGLETS", 12422),
                    ("LIGHT_FOR_THE_RITES", 12423),
                    ("SPORES_FOR_THE_CEREMONY", 12424),
                    ("AN_OLD_FASHIONED_EXORCISM", 12425),
                    ("MOLES_VS_THE_PILGRIMS", 12426),
                    ("CLEARING_THE_FOREST", 12427),
                    ("BEES_VS_THE_PILGRIMS", 12428),
                    ("GUILDLEVE_12429", 12429),
                    ("GUILDLEVE_12430", 12430),
                    ("GUILDLEVE_12431", 12431),
                    ("GUILDLEVE_12432", 12432),
                    ("GUILDLEVE_12433", 12433),
                    ("GUILDLEVE_12434", 12434),
                    ("GUILDLEVE_12435", 12435),
                    ("SECURING_HORIZONS_EDGE", 11661),
                    ("THREADING_THE_NEEDLES", 11662),
                    ("A_LEG_UP", 11663),
                    ("THE_WIGHTS_STUFF", 11664),
                    ("SWEET_VENGEANCE", 11665),
                    ("JUST_ONE_OF_THE_DODOS", 11666),
                    ("THE_LADYS_BITE", 11667),
                    ("THE_DEVILET_INSIDE", 11668),
                    ("GUILDLEVE_11669", 11669),
                    ("GUILDLEVE_11670", 11670),
                    ("GUILDLEVE_11671", 11671),
                    ("GUILDLEVE_11672", 11672),
                    ("GUILDLEVE_11673", 11673),
                    ("GUILDLEVE_11674", 11674),
                    ("GUILDLEVE_11675", 11675),
                    ("SAND_YARZON_SWEEP", 11641),
                    ("SUCKING_BLOOD_AGAIN", 11642),
                    ("WHERE_THE_STONE_FLOATS", 11643),
                    ("AFTER_THE_BATTLE", 11644),
                    ("TREASURES_OF_THE_SMALLFOLK", 11645),
                    ("POPOTOES_IN_PERIL", 11646),
                    ("CULLING_ALL_COBLYNS", 11647),
                    ("REVENGE_OF_THE_DODOS", 11648),
                    ("GUILDLEVE_11649", 11649),
                    ("GUILDLEVE_11650", 11650),
                    ("GUILDLEVE_11651", 11651),
                    ("GUILDLEVE_11652", 11652),
                    ("GUILDLEVE_11653", 11653),
                    ("GUILDLEVE_11654", 11654),
                    ("GUILDLEVE_11655", 11655),
                    ("REFORESTING_TRANQUIL", 12461),
                    ("AN_ENEMY_IN_THE_ORCHARDS", 12462),
                    ("FORSAKEN_SACS", 12463),
                    ("A_FEAST_FIT_FOR_A_QUEEN", 12464),
                    ("MIGRATING_CRUSTACEANS", 12465),
                    ("IMPISH_INTENTIONS", 12466),
                    ("HIDDEN_BEHIND_A_HIDE", 12467),
                    ("LEADERS_OF_THE_PACK", 12468),
                    ("GUILDLEVE_12469", 12469),
                    ("GUILDLEVE_12470", 12470),
                    ("GUILDLEVE_12471", 12471),
                    ("GUILDLEVE_12472", 12472),
                    ("GUILDLEVE_12473", 12473),
                    ("GUILDLEVE_12474", 12474),
                    ("GUILDLEVE_12475", 12475),
                    ("GUILDLEVE_1001", 1001),
                    ("GUILDLEVE_1002", 1002),
                    ("GUILDLEVE_1003", 1003),
                    ("GUILDLEVE_1004", 1004),
                    ("GUILDLEVE_1005", 1005),
                    ("GUILDLEVE_1006", 1006),
                    ("GUILDLEVE_1007", 1007),
                    ("GUILDLEVE_1008", 1008),
                    ("GUILDLEVE_1009", 1009),
                    ("GUILDLEVE_1010", 1010),
                    ("GUILDLEVE_1012", 1012),
                    ("GUILDLEVE_1013", 1013),
                    ("GUILDLEVE_1014", 1014),
                    ("GUILDLEVE_1015", 1015),
                    ("GUILDLEVE_1016", 1016),
                    ("GUILDLEVE_1017", 1017),
                    ("GUILDLEVE_1020", 1020),
                    ("GUILDLEVE_1101", 1101),
                    ("GUILDLEVE_1102", 1102),
                    ("GUILDLEVE_1103", 1103),
                    ("GUILDLEVE_1104", 1104),
                    ("GUILDLEVE_1105", 1105),
                    ("GUILDLEVE_1106", 1106),
                    ("GUILDLEVE_1107", 1107),
                    ("GUILDLEVE_1108", 1108),
                    ("GUILDLEVE_1109", 1109),
                    ("GUILDLEVE_1110", 1110),
                    ("GUILDLEVE_1111", 1111),
                    ("GUILDLEVE_1112", 1112),
                    ("GUILDLEVE_1115", 1115),
                    ("GUILDLEVE_3248", 3248),
                    ("GUILDLEVE_3251", 3251),
                    ("GUILDLEVE_3264", 3264),
                    ("GUILDLEVE_3266", 3266),
                    ("GUILDLEVE_3448", 3448),
                    ("GUILDLEVE_3451", 3451),
                    ("GUILDLEVE_3464", 3464),
                    ("GUILDLEVE_3466", 3466),
                    ("GUILDLEVE_3648", 3648),
                    ("GUILDLEVE_3651", 3651),
                    ("GUILDLEVE_3664", 3664),
                    ("GUILDLEVE_3666", 3666),
                    ("GUILDLEVE_4048", 4048),
                    ("GUILDLEVE_4051", 4051),
                    ("GUILDLEVE_4064", 4064),
                    ("GUILDLEVE_4066", 4066),
                    ("GUILDLEVE_4248", 4248),
                    ("GUILDLEVE_4251", 4251),
                    ("GUILDLEVE_4264", 4264),
                    ("GUILDLEVE_4266", 4266),
                    ("GUILDLEVE_4432", 4432),
                    ("GUILDLEVE_4435", 4435),
                    ("GUILDLEVE_4448", 4448),
                    ("GUILDLEVE_4451", 4451),
                    ("GUILDLEVE_4848", 4848),
                    ("GUILDLEVE_4851", 4851),
                    ("GUILDLEVE_4864", 4864),
                    ("GUILDLEVE_4866", 4866),
                    ("GUILDLEVE_5048", 5048),
                    ("GUILDLEVE_5051", 5051),
                    ("GUILDLEVE_5064", 5064),
                    ("GUILDLEVE_5066", 5066),
                    ("GUILDLEVE_5232", 5232),
                    ("GUILDLEVE_5234", 5234),
                    ("GUILDLEVE_5248", 5248),
                    ("GUILDLEVE_5251", 5251),
                    ("GUILDLEVE_10841", 10841),
                    ("GUILDLEVE_10842", 10842),
                    ("GUILDLEVE_10845", 10845),
                    ("GUILDLEVE_10901", 10901),
                    ("GUILDLEVE_10902", 10902),
                    ("GUILDLEVE_10921", 10921),
                    ("GUILDLEVE_10922", 10922),
                    ("GUILDLEVE_10925", 10925),
                    ("GUILDLEVE_11421", 11421),
                    ("GUILDLEVE_11681", 11681),
                    ("GUILDLEVE_11682", 11682),
                    ("GUILDLEVE_11684", 11684),
                    ("GUILDLEVE_11685", 11685),
                    ("GUILDLEVE_11701", 11701),
                    ("GUILDLEVE_11704", 11704),
                    ("GUILDLEVE_11705", 11705),
                    ("GUILDLEVE_11721", 11721),
                    ("GUILDLEVE_11722", 11722),
                    ("GUILDLEVE_11724", 11724),
                    ("GUILDLEVE_11725", 11725),
                    ("GUILDLEVE_12221", 12221),
                    ("GUILDLEVE_12224", 12224),
                    ("GUILDLEVE_12225", 12225),
                    ("GUILDLEVE_12481", 12481),
                    ("GUILDLEVE_12482", 12482),
                    ("GUILDLEVE_12484", 12484),
                    ("GUILDLEVE_12485", 12485),
                    ("GUILDLEVE_12501", 12501),
                    ("GUILDLEVE_12502", 12502),
                    ("GUILDLEVE_12504", 12504),
                    ("GUILDLEVE_12505", 12505),
                    ("GUILDLEVE_12521", 12521),
                    ("GUILDLEVE_13021", 13021),
                    ("GUILDLEVE_13024", 13024),
                    ("GUILDLEVE_13025", 13025),
                    ("GUILDLEVE_13026", 13026),
                    ("GUILDLEVE_1011", 1011),
                    ("GUILDLEVE_1018", 1018),
                    ("GUILDLEVE_1019", 1019),
                    ("GUILDLEVE_1116", 1116),
                    ("GUILDLEVE_1117", 1117),
                    ("GUILDLEVE_1118", 1118),
                    ("GUILDLEVE_1119", 1119),
                    ("GUILDLEVE_10843", 10843),
                    ("GUILDLEVE_10844", 10844),
                    ("GUILDLEVE_10848", 10848),
                    ("GUILDLEVE_10903", 10903),
                    ("GUILDLEVE_10904", 10904),
                    ("GUILDLEVE_10923", 10923),
                    ("GUILDLEVE_10924", 10924),
                    ("GUILDLEVE_11422", 11422),
                    ("GUILDLEVE_11423", 11423),
                    ("GUILDLEVE_11424", 11424),
                    ("GUILDLEVE_11425", 11425),
                    ("GUILDLEVE_11428", 11428),
                    ("GUILDLEVE_11683", 11683),
                    ("GUILDLEVE_11688", 11688),
                    ("GUILDLEVE_11702", 11702),
                    ("GUILDLEVE_11703", 11703),
                    ("GUILDLEVE_11723", 11723),
                    ("GUILDLEVE_11726", 11726),
                    ("GUILDLEVE_12222", 12222),
                    ("GUILDLEVE_12223", 12223),
                    ("GUILDLEVE_12228", 12228),
                    ("GUILDLEVE_12483", 12483),
                    ("GUILDLEVE_12488", 12488),
                    ("GUILDLEVE_12503", 12503),
                    ("GUILDLEVE_12522", 12522),
                    ("GUILDLEVE_12523", 12523),
                    ("GUILDLEVE_12524", 12524),
                    ("GUILDLEVE_12526", 12526),
                    ("GUILDLEVE_13022", 13022),
                    ("GUILDLEVE_13023", 13023),
                    ("GUILDLEVE_13028", 13028),
                    ("GUILDLEVE_1113", 1113),
                    ("GUILDLEVE_1114", 1114),
                    ("GUILDLEVE_10846", 10846),
                    ("GUILDLEVE_10847", 10847),
                    ("GUILDLEVE_10905", 10905),
                    ("GUILDLEVE_10909", 10909),
                    ("GUILDLEVE_10926", 10926),
                    ("GUILDLEVE_10929", 10929),
                    ("GUILDLEVE_11426", 11426),
                    ("GUILDLEVE_11427", 11427),
                    ("GUILDLEVE_11686", 11686),
                    ("GUILDLEVE_11687", 11687),
                    ("GUILDLEVE_11706", 11706),
                    ("GUILDLEVE_11707", 11707),
                    ("GUILDLEVE_11708", 11708),
                    ("GUILDLEVE_11709", 11709),
                    ("GUILDLEVE_11727", 11727),
                    ("GUILDLEVE_11728", 11728),
                    ("GUILDLEVE_11729", 11729),
                    ("GUILDLEVE_12226", 12226),
                    ("GUILDLEVE_12227", 12227),
                    ("GUILDLEVE_12486", 12486),
                    ("GUILDLEVE_12506", 12506),
                    ("GUILDLEVE_12509", 12509),
                    ("GUILDLEVE_12525", 12525),
                    ("GUILDLEVE_12529", 12529),
                    ("GUILDLEVE_13027", 13027),
                    ("GUILDLEVE_10906", 10906),
                    ("GUILDLEVE_10907", 10907),
                    ("GUILDLEVE_10908", 10908),
                    ("GUILDLEVE_10927", 10927),
                    ("GUILDLEVE_10928", 10928),
                    ("GUILDLEVE_12507", 12507),
                    ("GUILDLEVE_12508", 12508),
                    ("GUILDLEVE_12527", 12527),
                    ("GUILDLEVE_12528", 12528),
                    ("NECROLOGOS_CELERITOUS_IMPETUS", 12487),
                    ("GUILDLEVE_10849", 10849),
                    ("GUILDLEVE_10850", 10850),
                    ("GUILDLEVE_10851", 10851),
                    ("GUILDLEVE_10852", 10852),
                    ("GUILDLEVE_10853", 10853),
                    ("GUILDLEVE_10854", 10854),
                    ("GUILDLEVE_10855", 10855),
                    ("GUILDLEVE_10910", 10910),
                    ("GUILDLEVE_10911", 10911),
                    ("GUILDLEVE_10912", 10912),
                    ("GUILDLEVE_10913", 10913),
                    ("GUILDLEVE_10914", 10914),
                    ("GUILDLEVE_10915", 10915),
                    ("GUILDLEVE_10930", 10930),
                    ("GUILDLEVE_10931", 10931),
                    ("GUILDLEVE_10932", 10932),
                    ("GUILDLEVE_10933", 10933),
                    ("GUILDLEVE_10934", 10934),
                    ("GUILDLEVE_10935", 10935),
                    ("GUILDLEVE_10941", 10941),
                    ("GUILDLEVE_10942", 10942),
                    ("GUILDLEVE_10943", 10943),
                    ("GUILDLEVE_10945", 10945),
                    ("GUILDLEVE_10946", 10946),
                    ("GUILDLEVE_10947", 10947),
                    ("GUILDLEVE_10948", 10948),
                    ("GUILDLEVE_10961", 10961),
                    ("GUILDLEVE_10962", 10962),
                    ("GUILDLEVE_10963", 10963),
                    ("GUILDLEVE_10965", 10965),
                    ("GUILDLEVE_10966", 10966),
                    ("GUILDLEVE_10967", 10967),
                    ("GUILDLEVE_10968", 10968),
                    ("GUILDLEVE_10981", 10981),
                    ("GUILDLEVE_10982", 10982),
                    ("GUILDLEVE_10983", 10983),
                    ("GUILDLEVE_10984", 10984),
                    ("GUILDLEVE_10985", 10985),
                    ("GUILDLEVE_10986", 10986),
                    ("GUILDLEVE_10987", 10987),
                    ("GUILDLEVE_10988", 10988),
                    ("GUILDLEVE_11001", 11001),
                    ("GUILDLEVE_11002", 11002),
                    ("GUILDLEVE_11003", 11003),
                    ("GUILDLEVE_11005", 11005),
                    ("GUILDLEVE_11006", 11006),
                    ("GUILDLEVE_11007", 11007),
                    ("GUILDLEVE_11008", 11008),
                    ("GUILDLEVE_11021", 11021),
                    ("GUILDLEVE_11022", 11022),
                    ("GUILDLEVE_11023", 11023),
                    ("GUILDLEVE_11024", 11024),
                    ("GUILDLEVE_11025", 11025),
                    ("GUILDLEVE_11026", 11026),
                    ("GUILDLEVE_11027", 11027),
                    ("GUILDLEVE_11028", 11028),
                    ("GUILDLEVE_11041", 11041),
                    ("GUILDLEVE_11042", 11042),
                    ("GUILDLEVE_11043", 11043),
                    ("GUILDLEVE_11044", 11044),
                    ("GUILDLEVE_11045", 11045),
                    ("GUILDLEVE_11046", 11046),
                    ("GUILDLEVE_11047", 11047),
                    ("GUILDLEVE_11048", 11048),
                    ("GUILDLEVE_11441", 11441),
                    ("GUILDLEVE_11442", 11442),
                    ("GUILDLEVE_11443", 11443),
                    ("GUILDLEVE_11444", 11444),
                    ("GUILDLEVE_11445", 11445),
                    ("GUILDLEVE_11446", 11446),
                    ("GUILDLEVE_11447", 11447),
                    ("GUILDLEVE_11448", 11448),
                    ("GUILDLEVE_11449", 11449),
                    ("GUILDLEVE_11450", 11450),
                    ("GUILDLEVE_11451", 11451),
                    ("GUILDLEVE_11452", 11452),
                    ("GUILDLEVE_11453", 11453),
                    ("GUILDLEVE_11454", 11454),
                    ("GUILDLEVE_11455", 11455),
                    ("GUILDLEVE_11730", 11730),
                    ("GUILDLEVE_11731", 11731),
                    ("GUILDLEVE_11732", 11732),
                    ("GUILDLEVE_11733", 11733),
                    ("GUILDLEVE_11734", 11734),
                    ("GUILDLEVE_11735", 11735),
                    ("GUILDLEVE_12510", 12510),
                    ("GUILDLEVE_12511", 12511),
                    ("GUILDLEVE_12512", 12512),
                    ("GUILDLEVE_12513", 12513),
                    ("GUILDLEVE_12514", 12514),
                    ("GUILDLEVE_12515", 12515),
                ]
                + [
                    (symbols[identity], identity)
                    for identity in sorted(
                        read_local_catalog(ROOT / "sql/passive_guildleve_craft.sql")[0]
                    )
                ],
                key=lambda member: member[1],
            ),
        )

    def test_black_brush_camp_preserves_authored_population_and_routes(self) -> None:
        ids = (
            11601,
            11621,
            11622,
            11625,
            11626,
            11627,
            11628,
            11602,
            11629,
            11630,
            11631,
            11632,
            11633,
            11634,
            11635,
            11623,
            11624,
        )
        zones = yaml.safe_load(
            (ROOT / "data/zones/central_thanalan/mobs.yaml").read_bytes()
        )
        pools = yaml.safe_load((ROOT / "data/mob_pools.yaml").read_bytes())["pools"]
        pins = yaml.safe_load((ROOT / "data/enums/guildleve.yaml").read_bytes())[
            "values"
        ]
        catalog = read_sql_rows()
        definition = (
            (ROOT / "sql/guildleve.sql")
            .read_text(encoding="utf-8")
            .split("CREATE TABLE IF NOT EXISTS `guildleve` (", 1)[1]
            .split(") ENGINE=", 1)[0]
        )
        columns = [
            line.split("`", 2)[1]
            for line in definition.splitlines()
            if line.startswith("  `")
        ]
        regional = read_regional_definitions()
        observed = []
        for guildleve_id in ids:
            symbol = next(
                name for name, value in pins.items() if value["id"] == guildleve_id
            )
            self.assertIn(symbol, regional)
            placement = yaml.safe_load(
                (
                    ROOT / f"data/guildleves/central_thanalan/{guildleve_id}.yaml"
                ).read_bytes()
            )
            row = dict(zip(columns, catalog[guildleve_id]))
            self.assertEqual(
                row["aetheryte"], 1280022 if "camp_override" in placement else 1280032
            )
            self.assertEqual(placement.get("camp_override", row["aetheryte"]), 1280032)
            templates = {
                name: value
                for name, value in zones["templates"].items()
                if value["attributes"]["private_area_name"]
                == placement["content_area_name"]
            }
            spawns = {
                key: value
                for key, value in zones["spawns"].items()
                if value["template"] in templates
            }
            referenced = {value["pool"] for value in templates.values()}
            markers = [value["anchor_battle_npc_id"] for value in placement["markers"]]
            targets = [key for key in spawns if key not in markers]
            aim_targets = [row[f"aim_num{i}"] for i in range(1, 5)]
            self.assertEqual(len(targets), sum(aim_targets))
            self.assertEqual(len(markers), 3)
            observed.append(
                {
                    "guildleve_id": guildleve_id,
                    "symbol": symbol,
                    "catalog_camp": row["aetheryte"],
                    "offer_camp": placement.get("camp_override", row["aetheryte"]),
                    "objective": row["objective"],
                    "aim_targets": aim_targets,
                    "placement": placement,
                    "templates": templates,
                    "spawns": spawns,
                    "pools": {key: pools[key] for key in referenced},
                }
            )
        semantic = json.dumps(
            observed[:15], sort_keys=True, separators=(",", ":"), ensure_ascii=True
        ).encode("ascii")
        self.assertEqual(
            hashlib.sha256(semantic).hexdigest(),
            "69975671dedbc2a389cced98d7b32aa5cdc701caaba4dc6473725947cc14096b",
        )
        self.assertEqual(
            sum("camp_override" in row["placement"] for row in observed), 8
        )
        full_semantic = json.dumps(
            observed, sort_keys=True, separators=(",", ":"), ensure_ascii=True
        ).encode("ascii")
        self.assertEqual(
            hashlib.sha256(full_semantic).hexdigest(),
            "6b7e0fabce56b34fb42bec402113f58f41733f854fd46fb91c6df1b7228defc5",
        )

    def test_regional_definitions_match_placements(self) -> None:
        pins = yaml.safe_load((ROOT / "data/enums/guildleve.yaml").read_bytes())[
            "values"
        ]
        placements = {
            int(path.stem): yaml.safe_load(path.read_bytes())
            for path in (ROOT / "data/guildleves").glob("*/*.yaml")
        }
        catalog = read_sql_rows()
        regional = read_regional_definitions()
        # Target and anchor rosters come from the placements through
        # getGuildleveData, so the Lua rows carry none.
        source = REGIONAL_DEFINITIONS.read_text(encoding="utf-8")
        self.assertNotIn("spawns =", source)
        self.assertNotIn("markers =", source)
        self.assertEqual(len(regional), 482)
        routed = 0
        directed = 0
        for symbol, definition in regional.items():
            guildleve_id = pins[symbol]["id"]
            placement = placements.get(guildleve_id)
            routed += 1
            self.assertIsNotNone(placement, symbol)
            expected = OBJECTIVE_ROUTES[placement["objective_mode"]]
            if (
                placement["objective_mode"] == "kill_for_items"
                and catalog[guildleve_id][8] == SUMMON_OBJECTIVE
            ):
                expected = SUMMON_ROUTE
            if "allies" in placement:
                expected = ESCORT_ROUTE
            if "clear_credit_aim" in placement:
                expected = EPIC_ITEM_ROUTE
            if "survive" in placement:
                expected = DEFENSE_ROUTE
            elif "command" in placement.get("supply", {}):
                expected = DETECT_ROUTE
            elif "supply" in placement:
                expected = HUNT_ROUTE
            elif catalog[guildleve_id][8] == ROUND_OBJECTIVE:
                expected = ROUND_ROUTE
            if any(block in placement for block in DIRECTED_BLOCKS):
                directed += 1
            self.assertEqual(
                (definition["director"], definition["content"]),
                expected,
                symbol,
            )
        self.assertEqual(routed, 482)
        self.assertEqual(directed, 153)

    def test_hunt_drops_fit_the_item_stack_and_cover_the_aim(self) -> None:
        catalog = read_sql_rows()
        definition = (
            (ROOT / "sql/guildleve.sql")
            .read_text(encoding="utf-8")
            .split("CREATE TABLE IF NOT EXISTS `guildleve` (", 1)[1]
            .split(") ENGINE=", 1)[0]
        )
        columns = [
            line.split("`", 2)[1]
            for line in definition.splitlines()
            if line.startswith("  `")
        ]
        max_stack = {
            int(match.group(1)): int(match.group(2))
            for match in re.finditer(
                r"^INSERT INTO item VALUES \((\d+), '(?:[^']|'')*', '[^']*', (\d+),",
                (ROOT / "sql/item.sql").read_text(encoding="utf-8"),
                re.MULTILINE,
            )
        }
        checked = 0
        for path in sorted((ROOT / "data/guildleves").rglob("*.yaml")):
            placement = yaml.safe_load(path.read_bytes())
            for drop in placement.get("drops", []):
                checked += 1
                slot = drop["aim_slot"]
                row = dict(zip(columns, catalog[placement["guildleve_id"]]))
                stack = max_stack[row[f"item{slot + 1}"]]
                roster = placement["target_battle_npc_ids_by_aim"][slot]
                self.assertLessEqual(drop["min"], drop["max"], path)
                if stack:
                    self.assertLessEqual(drop["max"], stack, path)
                self.assertGreaterEqual(
                    len(roster) * drop["max"], row[f"aim_num{slot + 1}"], path
                )
        self.assertGreater(checked, 0)

    def test_starter_rows_match_adopted_static_data(self) -> None:
        rows = read_sql_rows()
        self.assertEqual(
            {guildleve_id: rows[guildleve_id] for guildleve_id in STARTER_ROWS},
            STARTER_ROWS,
        )

    def test_unresolved_and_inert_local_ids_are_not_supported(self) -> None:
        supported_ids = {
            value
            for _name, value in enum_members(
                ROOT / "sql" / "guildleve.sql",
                ROOT / "data" / "enums" / "guildleve.yaml",
            )
        }
        self.assertNotIn(10944, supported_ids)
        published, inert = read_local_catalog(ROOT / "sql/passive_guildleve_craft.sql")
        self.assertEqual(len(published), 152)
        self.assertEqual(len(inert), 17)
        self.assertTrue(published.issubset(supported_ids))
        self.assertFalse(inert.intersection(supported_ids))

    def test_local_rows_carry_plate_and_border_ids(self) -> None:
        sql = (ROOT / "sql/passive_guildleve_craft.sql").read_text(encoding="utf-8")
        rows = re.findall(
            r"^INSERT INTO passive_guildleve_craft VALUES \((\d+), (\d+), (\d+),",
            sql,
            re.MULTILINE,
        )
        self.assertEqual(len(rows), 169)
        for identity, plate, border in rows:
            self.assertIn(int(plate), (20033, 20034), identity)
            self.assertIn(int(border), (20004, 20005), identity)

    def test_local_catalog_generates_the_committed_enum(self) -> None:
        sql = ROOT / "sql/passive_guildleve_craft.sql"
        published, inert = read_local_catalog(sql)
        members = enum_members(
            ROOT / "sql/guildleve.sql",
            ROOT / "data/enums/guildleve.yaml",
            sql,
            ROOT / "scripts",
        )
        self.assertEqual(
            emit_lua(members),
            (ROOT / "scripts/enum/guildleve.lua").read_text(encoding="utf-8"),
        )
        self.assertTrue(published.issubset({identity for _name, identity in members}))
        self.assertNotIn(120001, published)
        self.assertIn(120001, inert)

    def test_script_scan_finds_exactly_the_published_ids(self) -> None:
        published, inert = read_local_catalog(ROOT / "sql/passive_guildleve_craft.sql")
        defined = scan_local_definitions(ROOT / "scripts", local_symbols())
        self.assertEqual(set(defined), published)
        self.assertEqual(len(defined), len(set(defined)))
        self.assertFalse(inert & set(defined))

    def test_synthetic_scripts_root_failures_are_refused(self) -> None:
        sql = ROOT / "sql/passive_guildleve_craft.sql"
        pins = ROOT / "data/enums/guildleve.yaml"
        general = ROOT / "sql/guildleve.sql"
        symbols = local_symbols()
        published, _inert = read_local_catalog(sql)
        names = {value: name for name, value in symbols.items()}
        first = f"    bahamut.guildleve.{names[min(published)]},\n"
        table = (ROOT / "scripts/guildleves/local.lua").read_text(encoding="utf-8")
        self.assertEqual(table.count(first), 1)
        failures = {
            "missing entry": table.replace(first, ""),
            "duplicate entry": table.replace(first, first * 2),
            "unknown symbol": table.replace(
                first, first + "    bahamut.guildleve.NO_SUCH,\n"
            ),
            "bare variable": table.replace(first, first + "    A_BLIND_FOOL,\n"),
            "raw number": table.replace(first, first + "    120005,\n"),
            "no definition call": table.replace("Guildleve:new(", "Other:new("),
            "no table": table.replace("local definitions", "local rows"),
        }
        for failure, text in failures.items():
            with (
                self.subTest(failure=failure),
                tempfile.TemporaryDirectory() as directory,
            ):
                scripts = pathlib.Path(directory) / "scripts"
                (scripts / "guildleves").mkdir(parents=True)
                (scripts / "guildleves/local.lua").write_text(text, encoding="utf-8")
                with self.assertRaises(ValueError):
                    enum_members(general, pins, sql, scripts)

    def test_scan_ignores_lua_comments_and_strings(self) -> None:
        symbols = local_symbols()
        expected = scan_local_definitions(ROOT / "scripts", symbols)
        table = (ROOT / "scripts/guildleves/local.lua").read_text(encoding="utf-8")
        noise = (
            "-- bahamut.guildleve.NO_SUCH,\n"
            "--[[ bahamut.guildleve.NO_SUCH, ]]\n"
            "--[==[ bahamut.guildleve.NO_SUCH,\n]==]\n"
            "local note = 'bahamut.guildleve.NO_SUCH, } -- ' x'\n"
            'local text = "bahamut.guildleve.NO_SUCH, }"\n'
            "local long = [[ bahamut.guildleve.NO_SUCH, ]]\n"
        )
        with tempfile.TemporaryDirectory() as directory:
            scripts = pathlib.Path(directory) / "scripts"
            (scripts / "guildleves").mkdir(parents=True)
            (scripts / "guildleves/local.lua").write_text(
                noise
                + table.replace(
                    "    bahamut.guildleve.", "    -- x\n    bahamut.guildleve.", 1
                ),
                encoding="utf-8",
            )
            self.assertEqual(scan_local_definitions(scripts, symbols), expected)

    def test_local_identity_collisions_are_refused(self) -> None:
        sql = ROOT / "sql/passive_guildleve_craft.sql"
        with tempfile.TemporaryDirectory() as directory:
            collision = pathlib.Path(directory) / "guildleve.sql"
            collision.write_text(
                "INSERT INTO guildleve VALUES (120005, 1);\n", encoding="utf-8"
            )
            with self.assertRaisesRegex(ValueError, "across general and local"):
                enum_members(
                    collision, ROOT / "data/enums/guildleve.yaml", sql, ROOT / "scripts"
                )
            pins = yaml.safe_load(
                (ROOT / "data/enums/guildleve.yaml").read_text(encoding="utf-8")
            )
            pins["values"]["GUILDLEVE_120001"] = {"id": 120001}
            dummy = pathlib.Path(directory) / "pins.yaml"
            dummy.write_text(yaml.safe_dump(pins), encoding="utf-8")
            with self.assertRaisesRegex(EnumPinError, "inert"):
                enum_members(ROOT / "sql/guildleve.sql", dummy, sql, ROOT / "scripts")

    def test_missing_pinned_id_is_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            pins = pathlib.Path(directory) / "guildleve.yaml"
            pins.write_text(
                "meta:\n  source: sql/guildleve.sql\nvalues:\n  MISSING:\n    id: 65535\n",
                encoding="utf-8",
            )
            with self.assertRaises(EnumPinError):
                enum_members(ROOT / "sql" / "guildleve.sql", pins)

    def test_duplicate_sql_id_is_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            sql = pathlib.Path(directory) / "guildleve.sql"
            sql.write_text(
                "INSERT INTO guildleve VALUES (12487, 1);\n"
                "INSERT INTO guildleve VALUES (12487, 2);\n",
                encoding="utf-8",
            )
            with self.assertRaises(ValueError):
                read_ids(sql)


if __name__ == "__main__":
    unittest.main()
