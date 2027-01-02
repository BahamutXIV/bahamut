"""Ferry coast placements, migration safety and parity with fresh zone data."""

import sqlite3
import unittest
from pathlib import Path

import yaml

from tools import dbtool

ROOT = Path(__file__).resolve().parents[3]


class FerryArrivalTests(unittest.TestCase):
    def setUp(self):
        self.migration = dbtool.LoadMigrationModule(
            ROOT / "tools/migrations/059_ferry_arrival.py"
        )
        self.db = sqlite3.connect(":memory:")
        self.addCleanup(self.db.close)
        # The installed IDs differ from fresh seeds, as on servers with modules.
        self.db.executescript(
            """
            CREATE TABLE actor_spawn_locations (
                id INTEGER PRIMARY KEY, actor_class_id, unique_id, zone_id,
                private_area_name, private_area_level, position_x, position_y,
                position_z, rotation, actor_state, animation_id);
            CREATE TABLE spawn_actor_replays (
                spawn_location_id INTEGER PRIMARY KEY, replay_kind, map_obj_layout,
                map_obj_instance, opening_active_target);
            INSERT INTO actor_spawn_locations VALUES
                (11,5900013,'Ferry_Route_Thantonoscea',200,'',0,0,10,-128,0,0,0),
                (12,5900014,'Ferry_Route_Nosceatothan',200,'',0,0,10,128,0,0,0);
            INSERT INTO spawn_actor_replays VALUES (11,1,5144,201,0), (12,1,5145,252,0);
            """
        )

    def _coasts(self):
        return self.db.execute(
            "SELECT unique_id, position_z, actor_class_id, map_obj_layout, "
            "map_obj_instance FROM actor_spawn_locations "
            "LEFT JOIN spawn_actor_replays ON id = spawn_location_id "
            "WHERE zone_id = 200 AND private_area_name = ''"
        ).fetchall()

    def test_each_deck_gets_its_own_departure_and_approach(self):
        cur = self.db.cursor()
        self.assertTrue(self.migration.needs_to_run(cur))
        self.migration.migrate(cur, self.db)
        self.assertFalse(self.migration.needs_to_run(cur))
        changes = self.db.total_changes
        self.migration.migrate(cur, self.db)
        self.assertEqual(self.db.total_changes, changes)
        expected = [
            ("Ferry_Departure_Limsa", -128, 5900013, 5144, 201),
            ("Ferry_Arrival_Vesper_Bay", -128, 5900013, 5145, 252),
            ("Ferry_Route_Nosceatothan", 128, 5900014, 5145, 252),
            ("Ferry_Route_Thantonoscea", 128, 5900014, 5144, 201),
        ]
        self.assertCountEqual(self._coasts(), expected)
        zone = ROOT / "data/zones/strait_of_merlthor/spawns.yaml"
        fresh = [
            (
                s["unique_id"],
                s["position_z"],
                s["actor_class_id"],
                s["replay"]["map_obj_layout"],
                s["replay"]["map_obj_instance"],
            )
            for s in yaml.safe_load(zone.read_text(encoding="utf-8"))["spawns"]
            if s["actor_class_id"] in (5900013, 5900014) and s["zone_id"] == 200
        ]
        self.assertCountEqual(fresh, expected)

    def test_known_earlier_class_pairing_is_corrected_without_replacing_ids(self):
        cur = self.db.cursor()
        cur.execute("UPDATE actor_spawn_locations SET position_z = 128 WHERE id = 11")
        cur.execute(
            "INSERT INTO actor_spawn_locations VALUES "
            "(21,5900014,'Ferry_Departure_Limsa',200,'',0,0,10,-128,0,0,0),"
            "(22,5900013,'Ferry_Arrival_Vesper_Bay',200,'',0,0,10,-128,0,0,0)"
        )
        cur.execute(
            "INSERT INTO spawn_actor_replays VALUES (21,1,5144,201,0),(22,1,5145,252,0)"
        )
        self.assertTrue(self.migration.needs_to_run(cur))
        self.migration.migrate(cur, self.db)
        self.assertEqual(
            cur.execute(
                "SELECT id, actor_class_id, position_z FROM actor_spawn_locations ORDER BY id"
            ).fetchall(),
            [
                (11, 5900014, 128),
                (12, 5900014, 128),
                (21, 5900013, -128),
                (22, 5900013, -128),
            ],
        )
        self.assertFalse(self.migration.needs_to_run(cur))

    def test_unreviewed_class_and_deck_pair_is_preserved(self):
        cur = self.db.cursor()
        cur.execute(
            "UPDATE actor_spawn_locations SET actor_class_id = 5900014 WHERE id = 11"
        )
        before = self._coasts()
        with self.assertRaisesRegex(ValueError, "custom ferry coast placement"):
            self.migration.migrate(cur, self.db)
        self.assertEqual(self._coasts(), before)

    def test_unreviewed_class_is_preserved(self):
        cur = self.db.cursor()
        cur.execute(
            "UPDATE actor_spawn_locations SET actor_class_id = 5900012 WHERE id = 11"
        )
        before = self._coasts()
        with self.assertRaisesRegex(ValueError, "custom ferry coast placement"):
            self.migration.migrate(cur, self.db)
        self.assertEqual(self._coasts(), before)

    def test_partial_replay_insert_is_recoverable(self):
        cur = self.db.cursor()
        self.migration.migrate(cur, self.db)
        expected = self._coasts()
        cur.execute("DELETE FROM spawn_actor_replays WHERE map_obj_layout = 5144")
        self.assertTrue(self.migration.needs_to_run(cur))
        self.migration.migrate(cur, self.db)
        self.assertCountEqual(self._coasts(), expected)

    def test_custom_replay_stops_migration_before_moving_any_coast(self):
        self.db.execute(
            "UPDATE spawn_actor_replays SET map_obj_instance = 50 WHERE spawn_location_id = 12"
        )
        before = self._coasts()
        with self.assertRaisesRegex(ValueError, "custom ferry coast replay"):
            self.migration.migrate(self.db.cursor(), self.db)
        self.assertCountEqual(self._coasts(), before)

    def test_custom_position_is_preserved(self):
        self.db.execute(
            "UPDATE actor_spawn_locations SET position_z = 81 WHERE id = 11"
        )
        before = self._coasts()
        with self.assertRaisesRegex(ValueError, "custom ferry coast placement"):
            self.migration.migrate(self.db.cursor(), self.db)
        self.assertCountEqual(self._coasts(), before)

    def test_duplicate_public_coast_stops_before_any_change(self):
        self.db.execute(
            "INSERT INTO actor_spawn_locations VALUES "
            "(13,5900014,'Ferry_Route_Nosceatothan',200,'',0,0,10,128,0,0,0)"
        )
        before = self._coasts()
        with self.assertRaisesRegex(ValueError, "duplicate ferry coast"):
            self.migration.migrate(self.db.cursor(), self.db)
        self.assertCountEqual(self._coasts(), before)

    def test_same_name_in_private_area_or_other_zone_is_not_modified(self):
        self.db.executescript(
            """
            INSERT INTO actor_spawn_locations VALUES
                (13,5900013,'Ferry_Route_Thantonoscea',200,'CustomArea',1,0,10,42,0,0,0),
                (14,5900013,'Ferry_Route_Thantonoscea',201,'',0,0,10,43,0,0,0);
            INSERT INTO spawn_actor_replays VALUES
                (13,1,5144,99,0), (14,1,5144,98,0);
            """
        )
        query = (
            "SELECT s.*, r.* FROM actor_spawn_locations s "
            "JOIN spawn_actor_replays r ON id = spawn_location_id "
            "WHERE s.id IN (13, 14) ORDER BY s.id"
        )
        before = self.db.execute(query).fetchall()
        self.migration.migrate(self.db.cursor(), self.db)
        self.assertEqual(self.db.execute(query).fetchall(), before)
