from __future__ import annotations

import csv
import hashlib
import os
import re
import shutil
import sys
import struct
import tempfile
import unittest
from pathlib import Path

import yaml

if len(sys.argv) != 2:
    raise RuntimeError("usage: catalog_enum_tests.py <repo-root>")

REPO_ROOT = Path(sys.argv.pop()).resolve()
sys.path.insert(0, str(REPO_ROOT))

from tools.codegen import engine  # noqa: E402
from tools.codegen.build_enum_catalog import build_items, read_items  # noqa: E402
from tools.codegen.build_actor_class_graphic_table import read_rows  # noqa: E402
from tools.codegen.build_bnpc_class_table import (  # noqa: E402
    enum_members as build_bnpc_enum_members,
    emit_lua as emit_bnpc_lua,
    emit_cpp as emit_bnpc_cpp,
    main as generate_bnpc_main,
)
from tools.codegen import cpp_enum  # noqa: E402
from tools.codegen.common import load_yaml  # noqa: E402
from tools.codegen.build_region_weather_pool_seed import (  # noqa: E402
    main as generate_region_pool_main,
)
from tools.codegen.build_consumable_lua_table import (  # noqa: E402
    main as generate_consumable_main,
)
from tools.codegen.enum_pins import EnumPinError, load_pins  # noqa: E402
from tools.codegen import build_action_definitions as command_registry  # noqa: E402
from tools.codegen.build_action_table import read_rows as read_action_names  # noqa: E402

_SPAWN_VALUE = re.compile(r"'(?:[^']|'')*'|NULL|-?[0-9.]+")


def read_spawn_rows() -> list[tuple[object, ...]]:
    """Parse the actor_spawn_locations INSERT rows from the SQL baseline."""
    rows = []
    path = REPO_ROOT / "sql" / "actor_spawn_locations.sql"
    for line in path.read_text(encoding="utf-8").splitlines():
        if not line.startswith("INSERT INTO `actor_spawn_locations` VALUES ("):
            continue
        row: list[object] = []
        for token in _SPAWN_VALUE.findall(line.partition("VALUES (")[2]):
            if token == "NULL":
                row.append(None)
            elif token.startswith("'"):
                row.append(token[1:-1].replace("''", "'"))
            else:
                row.append(float(token) if "." in token else int(token))
        rows.append(tuple(row))
    return rows


def build_spawn_enum_members(pins_path: Path) -> list[tuple[str, int]]:
    family = engine.load_family(pins_path, REPO_ROOT)
    return [(member.name, member.value) for member in family.members]


def render_family(root: Path, name: str, *, native: bool) -> str:
    (product,) = engine.render(root, engine.load_families(root, name), native=native)
    return product.content


class CatalogEnumTests(unittest.TestCase):
    def test_typed_command_routes_stay_with_their_owners(self) -> None:
        rows = command_registry.read_rows(REPO_ROOT / "sql")
        routes = command_registry.read_routes(REPO_ROOT, rows)
        ids = {int(row["id"]) for records in rows.values() for row in records}
        self.assertEqual(len(ids), 1328)
        self.assertEqual(len(rows["gathering"]), 107)
        self.assertEqual(len(rows["synthesis"]), 52)
        self.assertEqual(len(rows["parley"]), 1)
        self.assertEqual(len(rows["mob_transition"]), 11)
        for row in rows["gathering"]:
            self.assertTrue(routes[int(row["id"])].startswith("actions/gathering/"))
        for row in rows["synthesis"]:
            self.assertNotIn(int(row["id"]), routes)
        native_gigantoad_ids = {23262, 23263, 23264, 23265, 23266, 23269}
        self.assertTrue(
            native_gigantoad_ids <= {int(row["id"]) for row in rows["mobskill"]}
        )
        for command_id in native_gigantoad_ids:
            self.assertNotIn(command_id, routes)

    def test_synthesis_identities_match_independent_client_fixture(self) -> None:
        fixture = REPO_ROOT / "src/test/tests/fixtures/commands/crafting_identities.csv"
        with fixture.open(encoding="utf-8", newline="") as stream:
            records = list(csv.DictReader(stream))
        expected = {int(row["id"]): row["name_en"] for row in records}
        self.assertEqual(len(records), 53)
        self.assertEqual(set(expected), set(range(29502, 29554)) | {29733})
        self.assertEqual(len(set(expected.values())), 53)
        source = REPO_ROOT / "sql"
        names = {row.id: row.name for row in read_action_names(source)}
        owners = command_registry.read_rows(source)
        rows = {
            int(row["id"]): table
            for table, records in owners.items()
            for row in records
        }
        for command_id in range(29502, 29554):
            with self.subTest(command_id=command_id):
                self.assertEqual(rows[command_id], "synthesis")
                self.assertEqual(
                    names[command_id],
                    expected[command_id].lower().replace("'", "").replace(" ", "_"),
                )
        self.assertEqual(rows[29733], "gathering")
        self.assertEqual(expected[29733], "Llymlaen's Ward")

    def test_obsolete_synthesis_ids_are_rejected_by_generator(self) -> None:
        import shutil

        with tempfile.TemporaryDirectory() as temp:
            sql = Path(temp)
            shutil.copyfile(REPO_ROOT / "sql/actions.sql", sql / "actions.sql")
            target = sql / "actions.sql"
            source = target.read_text(encoding="utf-8")
            for command_id in (29902, 29910, 29917, 29918):
                target.write_text(
                    source.replace("VALUES (29502,", f"VALUES ({command_id},", 1),
                    encoding="utf-8",
                )
                with self.assertRaisesRegex(ValueError, "obsolete command ID"):
                    command_registry.read_rows(sql)

    def test_generator_rejects_crafting_weapon_skill_routing(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            actions = root / "scripts/actions/weaponskills"
            actions.mkdir(parents=True)
            (actions / "incorrect.lua").write_text(
                "-- Command IDs: 29502\n", encoding="utf-8"
            )
            with self.assertRaisesRegex(ValueError, "wrong owner"):
                command_registry.read_routes(
                    root, command_registry.read_rows(REPO_ROOT / "sql")
                )

    def test_generator_reads_only_well_formed_leaf_metadata(self) -> None:
        rows = command_registry.read_rows(REPO_ROOT / "sql")
        header = "-- Command ID: 27345\n\nlocal abilityObject = {}\n"
        friendly = {"targetPolicy": "BattleCommandTargetPolicy::FriendlyAlive"}
        area = {"areaConversion": "true"}
        cases = (
            ('abilityObject.targetPolicy = "friendly"\n', friendly),
            ('abilityObject.targetPolicy = "nearby"\n', "invalid or repeated"),
            ("abilityObject.areaConversion = false\n", "invalid or repeated"),
            (
                "abilityObject.areaConversion = true\nabilityObject.areaConversion = true\n",
                "invalid or repeated",
            ),
            ("if true then abilityObject.areaConversion = true end\n", "top-level"),
            ("--[[\nabilityObject.areaConversion = true\n]]\n", "long comment"),
            (
                "if x then\nabilityObject.areaConversion = true\nend\n",
                "inside a block",
            ),
            ("abilityObject.areaConversoin = true\n", "unknown metadata field"),
            ('abilityObject.label = "x"\n', "unknown metadata field"),
            ("abilityObject.areaConversion = true -- why\n", area),
            # Hooks, tables and expression values are not metadata lookalikes.
            (
                "function abilityObject.onUseAbility() end\n"
                "abilityObject.aoeOverride = {}\nabilityObject.count = 1 + 2\n",
                {},
            ),
        )
        for line, want in cases:
            with self.subTest(line=line), tempfile.TemporaryDirectory() as temp:
                root = Path(temp)
                leaf = root / "scripts/actions/abilities"
                leaf.mkdir(parents=True)
                (leaf / "benediction.lua").write_text(header + line, encoding="utf-8")
                if isinstance(want, dict):
                    metadata = command_registry.read_metadata(root, rows)
                    self.assertEqual(metadata.get(27345, {}), want)
                else:
                    with self.assertRaisesRegex(ValueError, want):
                        command_registry.read_metadata(root, rows)

    def test_generator_requires_the_family_object_name(self) -> None:
        rows = command_registry.read_rows(REPO_ROOT / "sql")
        for wrong in ("commandObject", "spellObject"):
            with self.subTest(name=wrong), tempfile.TemporaryDirectory() as temp:
                leaf = Path(temp) / "scripts/actions/abilities"
                leaf.mkdir(parents=True)
                text = f"-- Command ID: 27345\n\nlocal {wrong} = {{}}\n"
                (leaf / "benediction.lua").write_text(text, encoding="utf-8")
                with self.assertRaisesRegex(ValueError, "local abilityObject"):
                    command_registry.read_metadata(Path(temp), rows)

    def test_typed_parser_keeps_commented_sql_rows(self) -> None:
        rows = command_registry.read_rows(REPO_ROOT / "sql")
        ids = {int(row["id"]) for row in rows["mobskill"]}
        self.assertTrue({23144, 23311, 23312, 23315}.issubset(ids))

    def test_event_placement_keeps_reviewed_coordinates(self) -> None:
        rows = read_spawn_rows()
        axes = (6, 7, 8)
        digest = hashlib.sha256()
        for row in sorted(rows, key=lambda item: int(item[0])):
            digest.update(
                struct.pack(
                    "<Ifff",
                    int(row[0]),
                    *(float(row[index]) for index in axes),
                )
            )

        self.assertEqual(len(rows), 2447)
        self.assertEqual(
            digest.hexdigest(),
            "44f2d907825c345abafe130a2e2d78732a1807e3f49b7884f3de6563c9d3998a",
        )
        rotations = {
            3226: 2.474,
            3229: 1.378,
            3232: -2.447,
            3233: -2.447,
            3398: 1.428,
        }
        rows_by_id = {int(row[0]): row for row in rows}
        for actor_id, rotation in rotations.items():
            with self.subTest(actor_id=actor_id):
                self.assertEqual(rows_by_id[actor_id][9], rotation)

        # Each ferry deck must stream its origin and destination coast. Keep
        # the reviewed placement IDs and directions explicit alongside the digest.
        coast_placements = {
            729: (5900014, "Ferry_Route_Thantonoscea", 128.0),
            730: (5900014, "Ferry_Route_Nosceatothan", 128.0),
            3487: (5900013, "Ferry_Departure_Limsa", -128.0),
            3488: (5900013, "Ferry_Arrival_Vesper_Bay", -128.0),
        }
        for actor_id, (actor_class_id, name, deck_z) in coast_placements.items():
            with self.subTest(actor_id=actor_id):
                self.assertEqual(
                    rows_by_id[actor_id],
                    (
                        actor_id,
                        actor_class_id,
                        name,
                        200,
                        "",
                        0,
                        0.0,
                        10.0,
                        deck_z,
                        0.0,
                        0,
                        0,
                        None,
                    ),
                )

    def test_sql_aliases_match_canonical_enums(self) -> None:
        class_document = yaml.safe_load(
            (REPO_ROOT / "data" / "enums" / "class_name.yaml").read_text()
        )
        expected = {}
        for abbreviation, value in class_document["values"].items():
            identity = (
                class_document["fullNames"][abbreviation].upper().replace(" ", "_")
            )
            domain = "JOB" if abbreviation in class_document["jobs"] else "CLASS"
            expected[f"{domain}_{identity}"] = value
        expected.update(
            {
                "ZONE_" + pin.name: pin.value
                for pin in load_pins(
                    REPO_ROOT / "data" / "enums" / "zone.yaml"
                ).values()
            }
        )
        expected.update(
            {
                "WEATHER_" + entry["name"]: entry["id"]
                for entry in load_yaml(REPO_ROOT / "data" / "weather.yaml")["entries"]
            }
        )

        # aoeType is the first table of the module; aoeOrigin follows it.
        aoe_source = (
            (REPO_ROOT / "scripts" / "enum" / "aoe.lua")
            .read_text()
            .split("\n}\n", 1)[0]
        )
        expected.update(
            {
                "AOE_TYPE_" + name: int(value)
                for name, value in re.findall(
                    r"^\s+([A-Z][A-Z0-9_]*)\s*=\s*(\d+),$",
                    aoe_source,
                    re.MULTILINE,
                )
            }
        )
        expected.update(
            {
                "COMMAND_TYPE_WEAPONSKILL": 2,
                "COMMAND_TYPE_ABILITY": 3,
                "COMMAND_TYPE_MAGIC": 4,
                "NPC_PROPERTY_FLAGS": 19,
                "BATTLE_NPC_PROPERTY_FLAGS": 23,
            }
        )

        declaration = re.compile(
            r"^SET @([A-Z][A-Z0-9_]*)\s+=\s+(-?\d+);$", re.MULTILINE
        )
        for path in (REPO_ROOT / "sql").glob("*.sql"):
            text = path.read_text()
            aliases = declaration.findall(text)
            for name, raw_value in aliases:
                value = int(raw_value)
                self.assertIn(name, expected, f"{path.name}: unknown alias {name}")
                self.assertEqual(expected[name], value, f"{path.name}: {name}")
                self.assertGreater(
                    len(re.findall(r"@" + re.escape(name) + r"\b", text)),
                    1,
                    f"{path.name}: unused alias {name}",
                )

    def test_actor_class_graphic_source_has_all_ids(self) -> None:
        rows = read_rows(REPO_ROOT / "sql" / "actor_class_graphic.sql")
        values = [row[0] for row in rows]
        self.assertEqual(7833, len(values))
        self.assertEqual(0, values[0])
        pins = load_pins(REPO_ROOT / "data" / "enums" / "actor_class_graphic.yaml")
        self.assertEqual(7833, len(pins))
        self.assertEqual("ID_0", pins["ID_0"].name)

    def test_item_source_has_all_rows_and_fallbacks(self) -> None:
        rows = read_items(REPO_ROOT / "sql" / "item.sql")
        self.assertEqual(len(rows), 8403)
        self.assertEqual(rows[0].item_id, 0)
        output = build_items(REPO_ROOT)
        self.assertIn("ITEM_0", output)
        self.assertIn("FEN_YLL_BIRKIN_BAG", output)
        self.assertNotIn("[@", output)

    def test_pinned_item_collisions_keep_suffixed_names(self) -> None:
        pins = load_pins(REPO_ROOT / "data" / "enums" / "item.yaml")
        self.assertEqual(len(pins), 8403)
        self.assertEqual(pins["MUTTON_LOIN_12000122"].value, 12000122)
        self.assertEqual(pins["MUTTON_LOIN_12000122"].source_id, "12000122")

    def test_retained_battle_spawn_names_are_stable(self) -> None:
        spawn_pins = REPO_ROOT / "data" / "enums" / "battle_npc_spawn.yaml"
        private_spawn_ids = {
            *range(60801000, 60801006),
            *range(60823000, 60823006),
            *range(50005000, 50005003),
            *range(62468000, 62468007),
            *range(60889000, 60889003),
            *range(60863000, 60863003),
            *range(60868000, 60868005),
            *range(60824000, 60824023),
            *range(50002000, 50002012),
            *range(50003000, 50003007),
            *range(50004000, 50004007),
            *range(60802000, 60802006),
            *range(60821000, 60821008),
            *range(60822000, 60822008),
            *range(60825000, 60825009),
            *range(60826000, 60826008),
            *range(60827000, 60827009),
            *range(60828000, 60828008),
            *range(60829000, 60829006),
            *range(60830000, 60830006),
            *range(60831000, 60831006),
            *range(60832000, 60832006),
            *range(60833000, 60833006),
            *range(60834000, 60834006),
            *range(60835000, 60835006),
            *range(61601000, 61601006),
            *range(61621000, 61621009),
            *range(61622000, 61622009),
            *range(61625000, 61625009),
            *range(61626000, 61626009),
            *range(61627000, 61627009),
            *range(61628000, 61628009),
            *range(61602000, 61602012),
            *range(61629000, 61629012),
            *range(61630000, 61630012),
            *range(61631000, 61631012),
            *range(61632000, 61632012),
            *range(61633000, 61633012),
            *range(61634000, 61634012),
            *range(61635000, 61635012),
            *range(61623000, 61623007),
            *range(61624000, 61624027),
            *range(62401000, 62401006),
            *range(62402000, 62402012),
            *range(62421000, 62421009),
            *range(62422000, 62422009),
            *range(62423000, 62423006),
            *range(62424000, 62424023),
            *range(62425000, 62425009),
            *range(62426000, 62426009),
            *range(62427000, 62427009),
            *range(62428000, 62428009),
            *range(62429000, 62429012),
            *range(62430000, 62430012),
            *range(62431000, 62431012),
            *range(62432000, 62432012),
            *range(62433000, 62433012),
            *range(62434000, 62434012),
            *range(62435000, 62435012),
            *range(60881000, 60881011),
            *range(60882000, 60882011),
            *range(60883000, 60883007),
            *range(60884000, 60884006),
            *range(60885000, 60885021),
            *range(60886000, 60886011),
            *range(60887000, 60887016),
            *range(60888000, 60888017),
            *range(60890000, 60890003),
            *range(60891000, 60891003),
            *range(60892000, 60892003),
            *range(60893000, 60893003),
            *range(60894000, 60894003),
            *range(60895000, 60895003),
            *range(50006000, 50006003),
            *range(50007000, 50007003),
            *range(50008000, 50008003),
            *range(50009000, 50009003),
            *range(50010000, 50010003),
            *range(50011000, 50011003),
            *range(61661000, 61661013),
            *range(61662000, 61662013),
            *range(61663000, 61663008),
            *range(61664000, 61664023),
            *range(61665000, 61665011),
            *range(61666000, 61666007),
            *range(61667000, 61667007),
            *range(61668000, 61668005),
            *range(61669000, 61669012),
            *range(61670000, 61670012),
            *range(61671000, 61671012),
            *range(61672000, 61672012),
            *range(61673000, 61673012),
            *range(61674000, 61674012),
            *range(61675000, 61675012),
            *range(61641000, 61641011),
            *range(61642000, 61642011),
            *range(61643000, 61643003),
            *range(61644000, 61644018),
            *range(61645000, 61645021),
            *range(61646000, 61646011),
            *range(61647000, 61647017),
            *range(61648000, 61648017),
            *range(61649000, 61649012),
            *range(61650000, 61650012),
            *range(61651000, 61651012),
            *range(61652000, 61652012),
            *range(61653000, 61653012),
            *range(61654000, 61654012),
            *range(61655000, 61655012),
            *range(62441000, 62441011),
            *range(62442000, 62442012),
            *range(62443000, 62443006),
            *range(62444000, 62444017),
            *range(62445000, 62445016),
            *range(62446000, 62446009),
            *range(62447000, 62447015),
            *range(62448000, 62448017),
            *range(62449000, 62449012),
            *range(62450000, 62450012),
            *range(62451000, 62451012),
            *range(62452000, 62452012),
            *range(62453000, 62453012),
            *range(62454000, 62454012),
            *range(62455000, 62455012),
            *range(60861000, 60861014),
            *range(60862000, 60862014),
            *range(60864000, 60864003),
            *range(60865000, 60865015),
            *range(60866000, 60866007),
            *range(60867000, 60867007),
            *range(60869000, 60869004),
            *range(60870000, 60870004),
            *range(60871000, 60871004),
            *range(60872000, 60872004),
            *range(60873000, 60873004),
            *range(60874000, 60874004),
            *range(60875000, 60875004),
            *range(62461000, 62461012),
            *range(62462000, 62462013),
            *range(62463000, 62463008),
            *range(62464000, 62464035),
            *range(62465000, 62465021),
            *range(62466000, 62466007),
            *range(62467000, 62467007),
            *range(62469000, 62469012),
            *range(62470000, 62470012),
            *range(62471000, 62471012),
            *range(62472000, 62472012),
            *range(62473000, 62473012),
            *range(62474000, 62474012),
            *range(62475000, 62475012),
            53200011,
            53200012,
            53200013,
            53201011,
            53201012,
            53201013,
            53203011,
            53203012,
            53203013,
            53400011,
            53400012,
            53400013,
            53401011,
            53401012,
            53401013,
            53403011,
            53403012,
            53403013,
            53600011,
            53600012,
            53600013,
            53601011,
            53601012,
            53601013,
            53603011,
            53603012,
            53603013,
            53216011,
            53216012,
            53216013,
            53219011,
            53219012,
            53219013,
            53416011,
            53416012,
            53416013,
            53419011,
            53419012,
            53419013,
            53616011,
            53616012,
            53616013,
            53619011,
            53619012,
            53619013,
            54000011,
            54000012,
            54000013,
            54001011,
            54001012,
            54001013,
            54003011,
            54003012,
            54003013,
            54200011,
            54200012,
            54200013,
            54201011,
            54201012,
            54201013,
            54203011,
            54203012,
            54203013,
            54400011,
            54400012,
            54400013,
            54401011,
            54401012,
            54401013,
            54403011,
            54403012,
            54403013,
            54016011,
            54016012,
            54016013,
            54019011,
            54019012,
            54019013,
            54216011,
            54216012,
            54216013,
            54219011,
            54219012,
            54219013,
            54416011,
            54416012,
            54416013,
            54419011,
            54419012,
            54419013,
            54032011,
            54032012,
            54032013,
            54035011,
            54035012,
            54035013,
            54232011,
            54232012,
            54232013,
            54235011,
            54235012,
            54235013,
            54464011,
            54464012,
            54464013,
            54467011,
            54467012,
            54467013,
            54800011,
            54800012,
            54800013,
            54801011,
            54801012,
            54801013,
            54803011,
            54803012,
            54803013,
            55000011,
            55000012,
            55000013,
            55001011,
            55001012,
            55001013,
            55003011,
            55003012,
            55003013,
            55200011,
            55200012,
            55200013,
            55201011,
            55201012,
            55201013,
            55203011,
            55203012,
            55203013,
            54816011,
            54816012,
            54816013,
            54819011,
            54819012,
            54819013,
            55016011,
            55016012,
            55016013,
            55019011,
            55019012,
            55019013,
            55216011,
            55216012,
            55216013,
            55219011,
            55219012,
            55219013,
            53232011,
            53232012,
            53232013,
            53235011,
            53235012,
            53235013,
            53432011,
            53432012,
            53432013,
            53435011,
            53435012,
            53435013,
            53632011,
            53632012,
            53632013,
            53635011,
            53635012,
            53635013,
            54832011,
            54832012,
            54832013,
            54835011,
            54835012,
            54835013,
            55032011,
            55032012,
            55032013,
            55035011,
            55035012,
            55035013,
            55264011,
            55264012,
            55264013,
            55266011,
            55266012,
            55266013,
        }
        spawn_ids = [
            spawn_id
            for path in (REPO_ROOT / "data" / "zones").glob("*/mobs.yaml")
            for spawn_id in yaml.safe_load(path.read_text(encoding="utf-8"))["spawns"]
        ]
        # The historical enum names stay stable beside the explicit private rosters.
        self.assertEqual(set(spawn_ids) & private_spawn_ids, private_spawn_ids)
        spawn_members = dict(build_spawn_enum_members(spawn_pins))
        self.assertEqual(
            {
                name: spawn_members[name]
                for name in (
                    "COERTHAS_EASTERN_LOWLANDS.URAEUS_1",
                    "NORTH_SHROUD.HAUGHTPOX_BLOATBELLY_1",
                    "MOR_DHONA.DODORE_1",
                )
            },
            {
                "COERTHAS_EASTERN_LOWLANDS.URAEUS_1": 145000,
                "NORTH_SHROUD.HAUGHTPOX_BLOATBELLY_1": 152000,
                "MOR_DHONA.DODORE_1": 190000,
            },
        )

        class_members = dict(
            build_bnpc_enum_members(
                REPO_ROOT / "sql" / "actor_class.sql",
                REPO_ROOT / "data" / "enums" / "bnpc_class.yaml",
            )
        )
        self.assertEqual(
            {
                name: class_members[name]
                for name in ("URAEUS", "HAUGHTPOX_BLOATBELLY", "DODORE")
            },
            {
                "URAEUS": 2100717,
                "HAUGHTPOX_BLOATBELLY": 2110312,
                "DODORE": 2101710,
            },
        )

    def test_battle_npc_spawn_pins_are_zone_scoped_and_bijective(self) -> None:
        pins = REPO_ROOT / "data" / "enums" / "battle_npc_spawn.yaml"
        members = dict(build_spawn_enum_members(pins))

        self.assertEqual(len(set(members.values())), len(members))
        self.assertEqual(set(members), set(load_pins(pins)))
        self.assertTrue(
            all(
                re.fullmatch(r"[A-Z][A-Z0-9_]*\.[A-Z][A-Z0-9_]*", name)
                for name in members
            )
        )
        self.assertEqual(members["LOWER_LA_NOSCEA.ANKLE_BITER_1"], 128001)
        self.assertEqual(members["CENTRAL_SHROUD.ANKLE_BITER_1"], 150002)
        self.assertEqual(members["CENTRAL_SHROUD_166.BLOODTHIRSTY_WOLF_1"], 166000)
        self.assertEqual(members["LOWER_LA_NOSCEA.SISIPU_1"], 128000)
        self.assertEqual(
            members["LOWER_LA_NOSCEA.CONTENT_PRIVATE_AREA_RANGE_1"], 128009
        )
        self.assertEqual(
            {
                name: members[name]
                for name in (
                    "EAST_SHROUD.IMPERIAL_RETIARIUS_1",
                    "EAST_SHROUD.IMPERIAL_RETIARIUS_2",
                    "EAST_SHROUD.IMPERIAL_TRIARIUS_1",
                    "EAST_SHROUD.IMPERIAL_TRIARIUS_2",
                    "EAST_SHROUD.IMPERIAL_HASTATUS_1",
                    "EAST_SHROUD.IMPERIAL_SPECULATOR_1",
                    "EAST_SHROUD.IMPERIAL_RETIARIUS_3",
                    "EAST_SHROUD.CONTENT_PRIVATE_AREA_RANGE_1",
                    "EAST_SHROUD.PATH_COMPANION_1",
                )
            },
            {
                "EAST_SHROUD.IMPERIAL_RETIARIUS_1": 151000,
                "EAST_SHROUD.IMPERIAL_RETIARIUS_2": 151001,
                "EAST_SHROUD.IMPERIAL_TRIARIUS_1": 151002,
                "EAST_SHROUD.IMPERIAL_TRIARIUS_2": 151003,
                "EAST_SHROUD.IMPERIAL_HASTATUS_1": 151004,
                "EAST_SHROUD.IMPERIAL_SPECULATOR_1": 151005,
                "EAST_SHROUD.IMPERIAL_RETIARIUS_3": 151006,
                "EAST_SHROUD.CONTENT_PRIVATE_AREA_RANGE_1": 151007,
                "EAST_SHROUD.PATH_COMPANION_1": 151008,
            },
        )
        self.assertEqual(members["CENTRAL_SHROUD.POWLE_1"], 150000)
        self.assertEqual(members["CENTRAL_SHROUD.SANSA_1"], 150001)
        self.assertEqual(members["CENTRAL_SHROUD.CONTENT_PRIVATE_AREA_RANGE_1"], 150008)
        self.assertEqual(members["WEST_SHROUD.O_APP_PESI_1"], 153007)
        self.assertEqual(members["WEST_SHROUD.GRINNAUX_2"], 153004)
        self.assertEqual(members["WEST_SHROUD.HANDELOUP_2"], 153005)
        self.assertEqual(members["WEST_SHROUD.TKEBBE_2"], 153006)
        self.assertEqual(members["CENTRAL_THANALAN.NIELLE_FRESNE_1"], 170010)
        self.assertEqual(members["CENTRAL_THANALAN.FLHAMINN_1"], 170000)
        self.assertEqual(members["ULDAH_184.NIELLE_FRESNE_1"], 184002)
        self.assertEqual(members["RHOTANO_SEA_193.STHALMANN_1"], 193003)
        self.assertEqual(
            members["CENTRAL_THANALAN.CONTENT_PRIVATE_AREA_RANGE_1"], 170009
        )
        self.assertEqual(members["ULDAH_209.TOURNEY_GLADIATOR_1"], 209000)
        # The SQL doubles the apostrophe in "Amalj'aa Drubber".
        self.assertEqual(members["EASTERN_THANALAN.AMALJAA_DRUBBER_1"], 171002)

        lua = render_family(REPO_ROOT, "battle_npc_spawn", native=False)
        self.assertIn("LOWER_LA_NOSCEA =\n    {", lua)
        self.assertIn("CENTRAL_SHROUD_166 =\n    {", lua)
        self.assertNotIn("ANKLE_BITER_17", lua)

    def test_battle_npc_spawn_callers_keep_contiguous_ankle_range(self) -> None:
        source = (
            REPO_ROOT
            / "scripts"
            / "instances"
            / "quests"
            / "Lower_La_Noscea"
            / "Treasures_of_the_Main.lua"
        ).read_text()
        self.assertRegex(
            source,
            r"for bnpcId = bahamut\.battleNpcSpawn\.LOWER_LA_NOSCEA\.ANKLE_BITER_1,"
            r" bahamut\.battleNpcSpawn\.LOWER_LA_NOSCEA\.ANKLE_BITER_8 do",
        )
        self.assertNotRegex(source, r"battleNpcSpawn\.[A-Z][A-Z0-9_]*\b(?!\.)")

    def test_battle_npc_spawn_pins_keep_names_when_registry_reorders(self) -> None:
        pins = REPO_ROOT / "data" / "enums" / "battle_npc_spawn.yaml"
        expected = dict(build_spawn_enum_members(pins))
        registry = yaml.safe_load(pins.read_text(encoding="utf-8"))
        registry["values"] = dict(reversed(list(registry["values"].items())))
        schema = REPO_ROOT / "data" / "schemas" / "enums" / "_enum.schema.json"
        with tempfile.TemporaryDirectory() as temp:
            reordered_source = Path(temp) / "battle_npc_spawn.yaml"
            reordered_source.write_text(
                f"# yaml-language-server: $schema={schema.as_posix()}\n"
                + yaml.safe_dump(registry, sort_keys=False),
                encoding="utf-8",
            )
            actual = dict(build_spawn_enum_members(reordered_source))

        self.assertEqual(actual, expected)
        self.assertEqual(actual["LOWER_LA_NOSCEA.ANKLE_BITER_1"], 128001)
        self.assertEqual(actual["CENTRAL_SHROUD_166.BLOODTHIRSTY_WOLF_1"], 166000)

    def test_bnpc_class_yaml_owns_names_and_membership(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            sql = root / "actor_class.sql"
            pins = root / "bnpc_class.yaml"
            sql.write_text(
                "INSERT INTO actor_class VALUES (101, 'Display A');\n"
                "INSERT INTO actor_class VALUES (202, 'Display B');\n"
                "INSERT INTO actor_class VALUES (303, 'Unselected');\n",
                encoding="utf-8",
            )
            pins.write_text(
                "values:\n  AUTHORED_A: {id: 101}\n  AUTHORED_B: {id: 202}\n",
                encoding="utf-8",
            )
            expected = [("AUTHORED_A", 101), ("AUTHORED_B", 202)]
            self.assertEqual(build_bnpc_enum_members(sql, pins), expected)
            emitted = emit_bnpc_lua(expected)
            cpp = emit_bnpc_cpp(expected)
            self.assertIn("kBnpcClassAuthoredA = 101U", cpp)

            sql.write_text(
                "-- Renamed display metadata is not an enum authority.\n"
                "INSERT INTO actor_class VALUES (303, 'New Name');\n"
                "INSERT INTO actor_class VALUES (202, 'Renamed B');\n"
                "INSERT INTO actor_class VALUES (101, 'Renamed A');\n",
                encoding="utf-8",
            )
            self.assertEqual(emit_bnpc_lua(build_bnpc_enum_members(sql, pins)), emitted)
            self.assertEqual(emit_bnpc_cpp(build_bnpc_enum_members(sql, pins)), cpp)
            pins.write_text("values:\n  AUTHORED_A: {id: 101}\n", encoding="utf-8")
            self.assertEqual(build_bnpc_enum_members(sql, pins), [("AUTHORED_A", 101)])

    def test_bnpc_class_rejects_invalid_or_colliding_pins(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            sql = root / "actor_class.sql"
            pins = root / "bnpc_class.yaml"
            sql.write_text(
                "INSERT INTO actor_class VALUES (101, 'Display A');\n"
                "INSERT INTO actor_class VALUES (202, 'Display B');\n",
                encoding="utf-8",
            )
            for values, error in (
                ({"AUTHORED_A": {"id": 101}, "AUTHORED_B": {"id": 101}}, "duplicate"),
                ({"invalid-name": {"id": 101}}, "invalid battle-NPC class pin"),
                ({"MISSING": {"id": 303}}, "missing ID 303"),
                ({"A_B": {"id": 101}, "A__B": {"id": 202}}, "duplicate C\\+\\+"),
            ):
                with self.subTest(values=values):
                    pins.write_text(
                        yaml.safe_dump({"values": values}), encoding="utf-8"
                    )
                    with self.assertRaisesRegex(EnumPinError, error):
                        build_bnpc_enum_members(sql, pins)

    def test_bnpc_class_generation_is_idempotent(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            for directory in ("sql", "data/enums", "scripts/enum"):
                (root / directory).mkdir(parents=True)
            (root / "sql/actor_class.sql").write_text(
                "INSERT INTO actor_class VALUES (101, 'Display');\n", encoding="utf-8"
            )
            (root / "data/enums/bnpc_class.yaml").write_text(
                "values:\n  AUTHORED_A: {id: 101}\n", encoding="utf-8"
            )
            args = ["--root", str(root)]
            self.assertEqual(generate_bnpc_main(args), 0)
            generated = root / "scripts/enum/bnpc_class.lua"
            original = generated.read_bytes()
            self.assertEqual(generate_bnpc_main(args), 0)
            self.assertEqual(generated.read_bytes(), original)
            self.assertEqual(generate_bnpc_main([*args, "--check"]), 0)
            cpp_args = [*args, "--cpp-only", "--build-dir", str(root / "build")]
            self.assertEqual(generate_bnpc_main(cpp_args), 0)
            header = root / "build/generated/data/enums/bnpc_class.h"
            modified = header.stat().st_mtime_ns
            self.assertEqual(generate_bnpc_main(cpp_args), 0)
            self.assertEqual(header.stat().st_mtime_ns, modified)
            self.assertEqual(generate_bnpc_main([*cpp_args, "--check"]), 0)

    def test_unpinned_text_id_is_refused(self) -> None:
        # One flat family and one grouped by quest.
        cases = (
            ("ui_text", "ui_texts.yaml", ("texts",), {"id": 999999, "en": "Unpinned"}),
            (
                "quest_text",
                "quest_texts.yaml",
                ("sheets", 0, "texts"),
                {"id": 999999, "en": "Unpinned"},
            ),
        )
        for family, rows_name, path, row in cases:
            with self.subTest(family=family), tempfile.TemporaryDirectory() as temp:
                root = Path(temp)
                schemas = root / "data" / "schemas" / "enums"
                schemas.mkdir(parents=True)
                shutil.copy(
                    REPO_ROOT / "data" / "schemas" / "enums" / "_enum.schema.json",
                    schemas,
                )
                (root / "data" / "enums").mkdir()
                shutil.copy(
                    REPO_ROOT / "data" / "enums" / f"{family}.yaml",
                    root / "data" / "enums",
                )
                rows_path = root / "data" / rows_name
                data = load_yaml(REPO_ROOT / "data" / rows_name)
                node = data
                for key in path:
                    node = node[key]
                node.append(row)
                rows_path.write_text(yaml.safe_dump(data), encoding="utf-8")
                with self.assertRaisesRegex(engine.CodegenError, "999999"):
                    engine.load_families(root, family)

    def test_weather_sources_render_lua_and_cpp(self) -> None:
        lua = render_family(REPO_ROOT, "weather", native=False)
        cpp = render_family(REPO_ROOT, "weather", native=True)
        self.assertIn("SEASONAL_FIREWORKS", lua)
        self.assertIn("UNKNOWN_8081", lua)
        self.assertIn("kSetWeatherDalamud = 8030", cpp)

    def test_row_files_must_match_their_pins(self) -> None:
        # Each case changes one row field a pin carries: the weather id, and the
        # emote animation id that the motion pins follow.
        cases = (
            ("weather", ("weather",), "weather.yaml", "id", 8001),
            ("emote", ("emote", "motion"), "emotes.yaml", "anim_id", 1),
        )
        for family, manifests, rows_name, key, old in cases:
            with self.subTest(family=family), tempfile.TemporaryDirectory() as temp:
                root = Path(temp)
                schemas = root / "data" / "schemas" / "enums"
                schemas.mkdir(parents=True)
                shutil.copy(
                    REPO_ROOT / "data" / "schemas" / "enums" / "_enum.schema.json",
                    schemas,
                )
                (root / "data" / "enums").mkdir()
                for name in manifests:
                    shutil.copy(
                        REPO_ROOT / "data" / "enums" / f"{name}.yaml",
                        root / "data" / "enums",
                    )
                rows_path = root / "data" / rows_name
                shutil.copy(REPO_ROOT / "data" / rows_name, rows_path)
                self.assertTrue(render_family(root, family, native=False))

                rows = load_yaml(rows_path)
                next(row for row in rows["entries"] if row[key] == old)[key] = 9999
                rows_path.write_text(yaml.safe_dump(rows), encoding="utf-8")
                with self.assertRaisesRegex(engine.CodegenError, "disagree with rows"):
                    engine.load_families(root, family)

    def test_touched_input_without_byte_change_refreshes_both_outputs(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            source = root / "demo.yaml"
            source.write_bytes(b"DEMO: 1\n")

            def run(check: bool) -> int:
                return cpp_enum.write_or_check(
                    root=root,
                    build_dir=root / "build",
                    family="demo",
                    header="demo.h",
                    content="// demo\n",
                    inputs=(source,),
                    check=check,
                    regen_hint="demo",
                )

            self.assertEqual(run(False), 0)
            generated = root / "build" / "generated"
            outputs = (
                generated / "data" / "enums" / "demo.h",
                generated / ".demo_codegen.stamp",
            )

            def output_times() -> list[int]:
                return [output.stat().st_mtime_ns for output in outputs]

            # Fixed times keep the comparison independent of the filesystem clock.
            for output in outputs:
                os.utime(output, ns=(1_000_000_000, 1_000_000_000))
            os.utime(source, ns=(2_000_000_000, 2_000_000_000))
            self.assertEqual(run(True), 0)
            self.assertEqual(output_times(), [1_000_000_000] * 2)

            self.assertEqual(run(False), 0)
            self.assertTrue(all(time_ns > 2_000_000_000 for time_ns in output_times()))
            self.assertEqual(outputs[0].read_bytes(), b"// demo\n")

    def test_region_weather_pool_seed_reproduces_sql_and_rejects_unknown_id(
        self,
    ) -> None:
        self.assertEqual(
            generate_region_pool_main(["--root", str(REPO_ROOT), "--check"]), 0
        )
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            shutil.copytree(REPO_ROOT / "data" / "regions", root / "data" / "regions")
            for rel in ("data/weather.yaml", "sql/region_weather_pool.sql"):
                (root / rel).parent.mkdir(parents=True, exist_ok=True)
                (root / rel).write_bytes((REPO_ROOT / rel).read_bytes())
            self.assertEqual(
                generate_region_pool_main(["--root", str(root), "--check"]), 0
            )
            region = root / "data" / "regions" / "cruise" / "region.yaml"
            region.write_text(
                region.read_text(encoding="utf-8") + "  - 9999\n", encoding="utf-8"
            )
            with self.assertRaisesRegex(SystemExit, "unknown weather id 9999"):
                generate_region_pool_main(["--root", str(root), "--check"])

    def test_consumable_lua_check_is_byte_exact(self) -> None:
        self.assertEqual(
            generate_consumable_main(["--root", str(REPO_ROOT), "--check"]), 0
        )
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            source = root / "data" / "consumable_effects.yaml"
            target = root / "scripts" / "data" / "consumables.lua"
            source.parent.mkdir(parents=True)
            target.parent.mkdir(parents=True)
            (root / "sql").mkdir()
            (root / "data" / "enums").mkdir(parents=True, exist_ok=True)
            for relative in (
                "data/consumable_effects.yaml",
                "data/status_effects.yaml",
                "data/enums/modifier.yaml",
                "sql/item.sql",
            ):
                (root / relative).write_bytes((REPO_ROOT / relative).read_bytes())
            lf = (REPO_ROOT / "scripts" / "data" / "consumables.lua").read_bytes()
            target.write_bytes(lf.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n"))
            self.assertEqual(
                generate_consumable_main(["--root", str(root), "--check"]), 1
            )
            # The catalog must keep agreeing with the item seed.
            target.write_bytes(lf)
            self.assertEqual(
                generate_consumable_main(["--root", str(root), "--check"]), 0
            )
            item_sql = root / "sql" / "item.sql"
            item_sql.write_text(
                item_sql.read_text(encoding="utf-8").replace(
                    "(3010001, 'Meat Miq''abob'", "(3010001, 'Meat Miqabob'"
                ),
                encoding="utf-8",
            )
            self.assertEqual(
                generate_consumable_main(["--root", str(root), "--check"]), 1
            )

    def test_consumable_use_families_must_match_effect_rows(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root / "data").mkdir()
            (root / "scripts" / "data").mkdir(parents=True)
            (root / "sql").mkdir()
            (root / "data" / "enums").mkdir(parents=True, exist_ok=True)
            for relative in (
                "data/consumable_effects.yaml",
                "data/status_effects.yaml",
                "data/enums/modifier.yaml",
                "sql/item.sql",
                "scripts/data/consumables.lua",
            ):
                (root / relative).write_bytes((REPO_ROOT / relative).read_bytes())
            source = root / "data" / "consumable_effects.yaml"
            original = source.read_text(encoding="utf-8")
            self.assertEqual(
                generate_consumable_main(["--root", str(root), "--check"]), 0
            )
            for old, new in (
                # A cleansing row cannot be declared a resource medicine.
                ("  use_family: cleanse\n", "  use_family: resource\n"),
                # An attribute row must name a known attribute family.
                (
                    "  attribute_family_status_id: 300014\n",
                    "  attribute_family_status_id: 300999\n",
                ),
                # A Strength potion cannot sit in the Intelligence family.
                (
                    "  use_family: attribute\n  attribute_family_status_id: 300007\n",
                    "  use_family: attribute\n  attribute_family_status_id: 300010\n",
                ),
                # A medicine row must state its family.
                ("  use_family: tonic\n", ""),
                # A misspelled key is rejected rather than ignored.
                ("  use_family: tonic\n", "  use_familly: tonic\n"),
                # The Medicated marker lasts a positive number of seconds.
                (
                    "rules: {medicated_marker_seconds: 60,",
                    "rules: {medicated_marker_seconds: 0,",
                ),
                # A Protect or Shell medicine states its magnitude.
                (
                    "status_effect_id: 223129, duration_seconds: 300, magnitude_flat: 45}",
                    "status_effect_id: 223129, duration_seconds: 300}",
                ),
                # A harmful Poison states a whole positive magnitude.
                (
                    "status_effect_id: 223011, duration_seconds: 20, magnitude_flat: 1}",
                    "status_effect_id: 223011, duration_seconds: 20}",
                ),
                (
                    "status_effect_id: 223011, duration_seconds: 20, magnitude_flat: 1}",
                    "status_effect_id: 223011, duration_seconds: 20, magnitude_flat: 0}",
                ),
                # A use family belongs to medicine rows only.
                (
                    "  family: food\n  recast_seconds: 5\n  duration_seconds: 1800\n",
                    "  family: food\n  recast_seconds: 5\n  duration_seconds: 1800\n"
                    "  use_family: tonic\n",
                ),
            ):
                self.assertIn(old, original)
                source.write_text(original.replace(old, new, 1), encoding="utf-8")
                self.assertEqual(
                    generate_consumable_main(["--root", str(root), "--check"]), 1
                )
            # Generation without --check, so only validation can fail these.
            chance = "{kind: raise, qualifier: chance_based, success_chance: 0.6}"
            standard = "{kind: raise, qualifier: standard}"
            self.assertIn(chance, original)
            for old, new in (
                (chance, "{kind: raise, qualifier: chance_based}"),
                (
                    standard,
                    "{kind: raise, qualifier: standard, success_chance: 1.0}",
                ),
            ):
                self.assertIn(old, original)
                source.write_text(original.replace(old, new, 1), encoding="utf-8")
                self.assertEqual(generate_consumable_main(["--root", str(root)]), 1)
            source.write_text(original, encoding="utf-8")
            item_sql = root / "sql" / "item.sql"
            rows = item_sql.read_text(encoding="utf-8")
            self.assertEqual(rows.count(", 1001, 0.6,"), 1)
            item_sql.write_text(
                rows.replace(", 1001, 0.6,", ", 1001, 0.5,"), encoding="utf-8"
            )
            self.assertEqual(generate_consumable_main(["--root", str(root)]), 1)


class ItemAndShopDataTests(unittest.TestCase):
    def test_consumable_stats_match_the_client_equipment_rows(self) -> None:
        client = {}
        for line in (
            (REPO_ROOT / "sql" / "equipment.sql").read_text("utf-8").splitlines()
        ):
            if not line.startswith("INSERT INTO equipment VALUES ("):
                continue
            values = [int(v) for v in line.partition("(")[2].rstrip(");").split(",")]
            stats = set()
            # Bonus pairs 5-7 hold the stats, pairs 8-10 their caps.
            for index in (11, 13, 15):
                parameter, value = values[index], values[index + 1]
                if parameter < 0:
                    continue
                percent = parameter > 1_000_000
                cap = values[index + 7]
                stats.add(
                    (
                        parameter % 1_000_000,
                        value if percent else None,
                        None if percent else value,
                        cap or None,
                    )
                )
            client[values[0]] = stats

        catalog = load_yaml(REPO_ROOT / "data" / "consumable_effects.yaml")
        dexterity_medicines = {3020518, 3020519, 3020520}
        differing = []
        for profile in catalog["items"]:
            item_id = profile["item_id"]
            if profile["family"] != "food" and item_id not in dexterity_medicines:
                continue
            stats = {
                (
                    effect["client_parameter_id"],
                    effect["magnitude_percent"],
                    effect["magnitude_flat"],
                    effect["cap_amount"],
                )
                for effect in profile["effects"]
                if effect["kind"] == "attribute_bonus"
            }
            if stats != client[item_id]:
                differing.append(item_id)
        self.assertEqual(differing, [])

    def test_every_spawned_salesman_has_a_shop(self) -> None:
        script = (
            REPO_ROOT / "scripts/actor_templates/populace/shop/PopulaceShopSalesman.lua"
        ).read_text("utf-8")
        shops = {
            name: (int(category), int(pack))
            for name, category, pack in re.findall(
                r"\[bahamut\.enpcClass\.(\w+)\]\s*=\s*"
                r"\{\s*-?\d+,\s*-?\d+,\s*(\d+),\s*(\d+)\s*\}",
                script,
            )
        }
        ranges = {
            int(pack)
            for pack in re.findall(r"^\s*\[(\d+)\]\s*=\s*\{", script, re.MULTILINE)
        }
        enum = load_yaml(REPO_ROOT / "data" / "enums" / "enpc_class.yaml")["values"]
        configured = {
            enum[name]
            for name, (category, pack) in shops.items()
            # Categories 1-4 are the class, weapon, armor and hamlet menus.
            if category in (1, 2, 3, 4) or pack in ranges
        }
        salesmen = {
            int(class_id)
            for class_id in re.findall(
                r"^INSERT INTO actor_class VALUES \((\d+), @POPULACE_SHOP_SALESMAN,",
                (REPO_ROOT / "sql" / "actor_class.sql").read_text("utf-8"),
                re.MULTILINE,
            )
        }
        spawned = {row[1] for row in read_spawn_rows()} & salesmen
        self.assertTrue(spawned)
        self.assertEqual(sorted(spawned - configured), [])


if __name__ == "__main__":
    unittest.main()
