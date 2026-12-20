#!/usr/bin/env python3
"""Database tests for character seeding.

Collision safety and transactional rollback are properties of what MariaDB
does with the seed statements, so they are proven here against MariaDB.

The configured database is never touched. Each run creates a disposable schema,
loads the character seed tables, points the seed at it, and drops it
again. Nothing here reads, deletes or restores rows in the developer database,
so there is no state to preserve and no purge step to get wrong.
"""

from __future__ import annotations

import os
import sys
import unittest
from dataclasses import replace
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO_ROOT))

from tools import database, dbtool  # noqa: E402
from tools.ci import startup_checks  # noqa: E402

# Only the tables exercised here. Loading the whole sql/ tree would make the
# suite slow for no extra coverage.
SEEDED_TABLE_FILES = (
    "accounts.sql",
    "chara.sql",
    "chara_parametersave.sql",
    "chara_class_levels.sql",
    "chara_appearance.sql",
)

SCRATCH_DATABASE = f"bahamut_seed_test_{os.getpid()}"

# Module scope, not a class attribute: a function stored on the class would be
# rebound as a method and receive self as its first argument.
REAL_LOAD_DATABASE_SETTINGS = database.LoadDatabaseSettings


def base_settings():
    return REAL_LOAD_DATABASE_SETTINGS()


def statements_in(path: Path) -> list[str]:
    # Comment lines can carry semicolons, which would split a statement.
    text = "\n".join(
        line
        for line in path.read_text(encoding="utf-8").splitlines()
        if not line.startswith("--")
    )
    return [statement.strip() for statement in text.split(";") if statement.strip()]


class SeedDatabaseTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        settings = base_settings()
        cls.scratch_settings = replace(settings, database=SCRATCH_DATABASE)

        server = database.Connect(settings, None)
        server.autocommit = True
        cursor = server.cursor()
        cursor.execute(f"DROP DATABASE IF EXISTS `{SCRATCH_DATABASE}`")
        cursor.execute(f"CREATE DATABASE `{SCRATCH_DATABASE}`")
        cursor.execute(f"USE `{SCRATCH_DATABASE}`")
        for name in SEEDED_TABLE_FILES:
            for statement in statements_in(REPO_ROOT / "sql" / name):
                cursor.execute(statement)
        cursor.close()
        server.close()

        # Point the seed at the scratch schema for the duration of the suite.
        # dbtool's commands and startup_checks each look the function up in
        # their own namespace.

        def redirect(*args, **kwargs):
            return cls.scratch_settings

        dbtool.LoadDatabaseSettings = redirect
        database.LoadDatabaseSettings = redirect

    @classmethod
    def tearDownClass(cls):
        dbtool.LoadDatabaseSettings = REAL_LOAD_DATABASE_SETTINGS
        database.LoadDatabaseSettings = REAL_LOAD_DATABASE_SETTINGS
        settings = base_settings()
        server = database.Connect(settings, None)
        server.autocommit = True
        cursor = server.cursor()
        cursor.execute(f"DROP DATABASE IF EXISTS `{SCRATCH_DATABASE}`")
        cursor.close()
        server.close()

    def setUp(self):
        self.connection = database.Connect(self.scratch_settings, SCRATCH_DATABASE)
        self.connection.autocommit = True
        self.cursor = self.connection.cursor()
        # Safe: this is the scratch schema, created empty by setUpClass.
        for table in (
            "chara_appearance",
            "chara_class_levels",
            "chara_parametersave",
            "chara",
            "accounts",
        ):
            self.cursor.execute(f"DELETE FROM `{table}`")

    def tearDown(self):
        self.cursor.close()
        self.connection.close()

    def scalar(self, sql, parameters=()):
        self.cursor.execute(sql, parameters)
        row = self.cursor.fetchone()
        return None if row is None else row[0]

    def _appearance_count(self):
        return self.scalar(
            "SELECT COUNT(*) FROM chara_appearance WHERE character_id = ?",
            (startup_checks.TEST_CHARACTER_ID,),
        )

    def test_scratch_schema_is_not_the_configured_database(self):
        # Guards the whole premise of this file: if the scratch redirect ever
        # breaks, every other test here starts writing to the real database.
        self.assertNotEqual(SCRATCH_DATABASE, REAL_LOAD_DATABASE_SETTINGS().database)
        self.assertEqual(dbtool.LoadDatabaseSettings().database, SCRATCH_DATABASE)
        self.assertEqual(database.LoadDatabaseSettings().database, SCRATCH_DATABASE)

    def test_seed_creates_the_test_identity(self):
        self.assertTrue(startup_checks.setup_test_character())
        self.assertEqual(
            self.scalar(
                "SELECT username FROM accounts WHERE id = ?",
                (startup_checks.TEST_ACCOUNT_ID,),
            ),
            startup_checks.TEST_ACCOUNT_USERNAME,
        )
        self.assertEqual(
            self.scalar(
                "SELECT state FROM chara WHERE id = ?",
                (startup_checks.TEST_CHARACTER_ID,),
            ),
            startup_checks.TEST_CHARACTER_STATE,
        )
        # tribe must be a real clan (1), not the column default of 0: the map
        # first-login hook equips per-tribe race gear from fixed source slots,
        # so a tribe matching no clan branch leaves those slots empty and the
        # equip fails on the first login.
        self.assertEqual(
            self.scalar(
                "SELECT tribe FROM chara WHERE id = ?",
                (startup_checks.TEST_CHARACTER_ID,),
            ),
            1,
        )
        self.assertEqual(self._appearance_count(), 1)

    def test_reseeding_does_not_accumulate_appearance_rows(self):
        # Repeated startup seeding preserves the one-row character invariant.
        for _ in range(3):
            self.assertTrue(startup_checks.setup_test_character())
        self.assertEqual(self._appearance_count(), 1)

    def test_appearance_uses_character_primary_key(self):
        self.cursor.execute(
            "SELECT column_name FROM information_schema.key_column_usage "
            "WHERE table_schema = DATABASE() AND table_name = 'chara_appearance' "
            "AND constraint_name = 'PRIMARY' ORDER BY ordinal_position"
        )
        self.assertEqual(
            tuple(row[0] for row in self.cursor.fetchall()), ("character_id",)
        )
        self.cursor.execute(
            "SELECT column_name FROM information_schema.columns "
            "WHERE table_schema = DATABASE() AND table_name = 'chara_appearance' "
            "AND column_name = 'id'"
        )
        self.assertIsNone(self.cursor.fetchone())

    def test_seed_refuses_an_account_it_did_not_write(self):
        # Exact identity match - same id AND same username - but a different
        # password hash, so the row belongs to somebody else. Matching the
        # seed's constants must not be read as ownership.
        self.cursor.execute(
            "INSERT INTO accounts (id, username, password_hash, status, privilege) "
            "VALUES (?, ?, 'somebody-elses-hash', 1, 1)",
            (startup_checks.TEST_ACCOUNT_ID, startup_checks.TEST_ACCOUNT_USERNAME),
        )
        self.assertFalse(startup_checks.setup_test_character())
        self.assertEqual(
            self.scalar(
                "SELECT password_hash FROM accounts WHERE id = ?",
                (startup_checks.TEST_ACCOUNT_ID,),
            ),
            "somebody-elses-hash",
        )

    def test_seed_adopts_the_account_it_wrote_itself(self):
        # The flip side: a row carrying the seed's own hash is its own previous
        # run and must be reusable, or the seed would refuse after the first go.
        self.assertTrue(startup_checks.setup_test_character())
        self.assertTrue(startup_checks.setup_test_character())

    def test_seed_refuses_a_foreign_account_holding_the_username(self):
        foreign_id = startup_checks.TEST_ACCOUNT_ID + 7331
        self.cursor.execute(
            "INSERT INTO accounts (id, username, password_hash, status, privilege) "
            "VALUES (?, ?, 'not-a-real-hash', 1, 1)",
            (foreign_id, startup_checks.TEST_ACCOUNT_USERNAME),
        )
        self.assertFalse(startup_checks.setup_test_character())
        self.assertEqual(
            self.scalar(
                "SELECT password_hash FROM accounts WHERE id = ?", (foreign_id,)
            ),
            "not-a-real-hash",
        )
        self.assertIsNone(
            self.scalar(
                "SELECT id FROM accounts WHERE id = ?",
                (startup_checks.TEST_ACCOUNT_ID,),
            )
        )

    def test_seed_refuses_a_foreign_character_holding_the_name(self):
        foreign_account = startup_checks.TEST_ACCOUNT_ID + 7332
        foreign_character = startup_checks.TEST_CHARACTER_ID + 7332
        self.cursor.execute(
            "INSERT INTO accounts (id, username, password_hash, status, privilege) "
            "VALUES (?, 'seed-database-owner', 'not-a-real-hash', 1, 1)",
            (foreign_account,),
        )
        self.cursor.execute(
            "INSERT INTO chara (id, account_id, slot, server_id, name, state) "
            "VALUES (?, ?, 0, ?, ?, 2)",
            (
                foreign_character,
                foreign_account,
                startup_checks.TEST_CHARACTER_SERVER_ID,
                startup_checks.TEST_CHARACTER_NAME,
            ),
        )
        self.assertFalse(startup_checks.setup_test_character())
        self.assertEqual(
            self.scalar(
                "SELECT account_id FROM chara WHERE id = ?", (foreign_character,)
            ),
            foreign_account,
        )

    def test_conflict_check_locks_the_keys_against_a_concurrent_insert(self):
        # The check and the upsert are separate statements, so without locking
        # reads another session could insert a conflicting account in between
        # and have it overwritten. The conflict queries are FOR UPDATE, so with
        # no row present they gap-lock the key and a competing insert blocks.
        holder = database.Connect(self.scratch_settings, SCRATCH_DATABASE)
        holder.autocommit = False
        holder_cursor = holder.cursor()
        holder_cursor.execute("SET SESSION TRANSACTION ISOLATION LEVEL REPEATABLE READ")

        rival = database.Connect(self.scratch_settings, SCRATCH_DATABASE)
        rival.autocommit = True
        rival_cursor = rival.cursor()
        # Fail fast instead of hanging the suite if the lock is held.
        rival_cursor.execute("SET SESSION innodb_lock_wait_timeout = 1")

        try:
            for (
                query,
                parameters,
                _,
            ) in startup_checks.test_character_conflict_queries():
                holder_cursor.execute(query, parameters)
                holder_cursor.fetchall()

            with self.assertRaises(Exception) as caught:
                rival_cursor.execute(
                    "INSERT INTO accounts (id, username, password_hash, status, privilege) "
                    "VALUES (?, ?, 'rival-hash', 1, 1)",
                    (
                        startup_checks.TEST_ACCOUNT_ID,
                        startup_checks.TEST_ACCOUNT_USERNAME,
                    ),
                )
            self.assertIn("lock", str(caught.exception).lower())
        finally:
            holder.rollback()
            holder_cursor.close()
            holder.close()
            rival_cursor.close()
            rival.close()

    def test_a_failing_statement_rolls_the_whole_seed_back(self):
        # The dangerous window is BETWEEN the appearance DELETE and its INSERT:
        # without one transaction the delete is already committed, so a failure
        # here leaves the character with no appearance at all. Appending the
        # failure at the end instead would pass even with autocommit on, which
        # is why it is injected at the index right after the delete.
        self.assertTrue(startup_checks.setup_test_character())
        self.assertEqual(self._appearance_count(), 1)

        original = startup_checks.test_character_statements

        def statements_failing_after_the_appearance_delete():
            statements = original()
            delete_index = next(
                index
                for index, (sql, _) in enumerate(statements)
                if sql.startswith("DELETE FROM chara_appearance")
            )
            return (
                statements[: delete_index + 1]
                + [("INSERT INTO no_such_table (x) VALUES (1)", ())]
                + statements[delete_index + 1 :]
            )

        startup_checks.test_character_statements = (
            statements_failing_after_the_appearance_delete
        )
        try:
            self.assertFalse(startup_checks.setup_test_character())
        finally:
            startup_checks.test_character_statements = original

        self.assertEqual(
            self._appearance_count(),
            1,
            "the appearance row must survive a seed that failed after deleting it",
        )


class SocialSchemaDatabaseTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        import uuid

        cls.schema = "bahamut_packet_social_test_" + uuid.uuid4().hex[:12]
        cls.settings = replace(base_settings(), database=cls.schema)
        cls.server = database.Connect(cls.settings, None)
        cls.server.autocommit = True
        cursor = cls.server.cursor()
        cursor.execute(f"CREATE DATABASE `{cls.schema}`")
        cursor.close()

    @classmethod
    def tearDownClass(cls):
        cursor = cls.server.cursor()
        cursor.execute(f"DROP DATABASE `{cls.schema}`")
        cursor.close()
        cls.server.close()

    def setUp(self):
        reset = self.server.cursor()
        reset.execute(f"DROP DATABASE `{self.schema}`")
        reset.execute(f"CREATE DATABASE `{self.schema}`")
        reset.close()
        self.connection = database.Connect(self.settings, self.schema)
        self.connection.autocommit = True
        self.cursor = self.connection.cursor()
        for name in ("chara.sql", "chara_friend_list.sql", "chara_blacklist.sql"):
            for statement in statements_in(REPO_ROOT / "sql" / name):
                self.cursor.execute(statement)
        for identity, server, name, state in (
            (1, 1, "Owner", 2),
            (2, 1, "Other", 2),
            (10, 1, "Alice", 2),
            (11, 1, "Beta", 2),
            (20, 2, "CrossServer", 2),
            (21, 1, "Deleted", 1),
        ):
            self.cursor.execute(
                "INSERT INTO chara (id, account_id, server_id, slot, name, state) VALUES (?, ?, ?, 0, ?, ?)",
                (identity, identity, server, name, state),
            )

    def tearDown(self):
        self.cursor.close()
        self.connection.close()

    def rows(self, table):
        self.cursor.execute(f"SELECT * FROM {table} ORDER BY character_id, slot")
        return self.cursor.fetchall()

    def indexes(self, table):
        self.cursor.execute(
            "SELECT index_name, column_name, non_unique "
            "FROM information_schema.statistics WHERE table_schema = DATABASE() "
            "AND table_name = ? ORDER BY index_name, seq_in_index",
            (table,),
        )
        result = {}
        for name, column, non_unique in self.cursor.fetchall():
            result.setdefault(name, [non_unique, []])[1].append(column)
        return result

    def test_fresh_schema_has_multirow_owner_and_target_uniqueness(self):
        blacklist = self.indexes("chara_blacklist")
        self.assertEqual(blacklist["PRIMARY"], [0, ["character_id", "slot"]])
        self.assertEqual(
            blacklist["uq_social_target"], [0, ["character_id", "target_character_id"]]
        )
        friends = self.indexes("chara_friend_list")
        self.assertEqual(friends["uq_social_slot"], [0, ["character_id", "slot"]])
        self.assertEqual(
            friends["uq_social_target"], [0, ["character_id", "target_character_id"]]
        )
        self.cursor.execute(
            "INSERT INTO chara_blacklist VALUES (1, 0, 'Alice', 10), (1, 9, 'Beta', 11)"
        )
        self.assertEqual(len(self.rows("chara_blacklist")), 2)
        with self.assertRaises(Exception):
            self.cursor.execute(
                "INSERT INTO chara_blacklist VALUES (1, 9, 'Missing', NULL)"
            )
        with self.assertRaises(Exception):
            self.cursor.execute(
                "INSERT INTO chara_blacklist VALUES (1, 10, 'ALICE', 10)"
            )
        self.cursor.execute(
            "INSERT INTO chara_friend_list VALUES (101, 1, 3, 'Alice', 10)"
        )
        self.assertNotEqual(
            self.rows("chara_friend_list")[0][0], self.rows("chara_friend_list")[0][4]
        )

    def test_refresh_preserves_social_rows_for_both_owners(self):
        self.cursor.execute(
            "INSERT INTO chara_friend_list VALUES "
            "(101, 1, 3, 'aLiCe', 10), (102, 1, 52, 'Missing', NULL), "
            "(103, 2, 17, 'Beta', 11)"
        )
        self.cursor.execute(
            "INSERT INTO chara_blacklist VALUES "
            "(1, 9, 'Beta', 11), (1, 40, 'Missing', NULL), (2, 60, 'Alice', 10)"
        )
        tables = ("chara_friend_list", "chara_blacklist")
        before = {table: self.rows(table) for table in tables}
        dbtool.RefreshDatabase(self.settings)
        for table in tables:
            self.assertEqual(before[table], self.rows(table))
        self.assertEqual(len(before["chara_friend_list"]), 3)
        self.assertEqual(len(before["chara_blacklist"]), 3)


class RetainerInventorySchemaDatabaseTests(unittest.TestCase):
    """The sql/ definition of retainer_inventory enforces unique ownership."""

    @classmethod
    def setUpClass(cls):
        import uuid

        cls.schema = "bahamut_seed_test_retinv_" + uuid.uuid4().hex[:12]
        cls.settings = replace(base_settings(), database=cls.schema)
        cls.server = database.Connect(cls.settings, None)
        cursor = cls.server.cursor()
        cursor.execute(f"CREATE DATABASE `{cls.schema}`")
        cursor.close()

    @classmethod
    def tearDownClass(cls):
        cursor = cls.server.cursor()
        cursor.execute(f"DROP DATABASE `{cls.schema}`")
        cursor.close()
        cls.server.close()

    def setUp(self):
        self.connection = database.Connect(self.settings, self.schema)
        self.connection.autocommit = True
        self.cursor = self.connection.cursor()
        self.drop_tables()
        for name in ("retainers.sql", "retainer_inventory.sql"):
            for statement in statements_in(REPO_ROOT / "sql" / name):
                self.cursor.execute(statement)
        self.cursor.execute(
            "INSERT INTO retainers (id, name, actor_class_id, place_name, level) "
            "VALUES (1, 'Old', 3001101, 1, 1)"
        )

    def tearDown(self):
        self.drop_tables()
        self.cursor.close()
        self.connection.close()

    def drop_tables(self):
        self.cursor.execute("DROP TABLE IF EXISTS `retainer_inventory`")
        self.cursor.execute("DROP TABLE IF EXISTS `retainers`")

    def test_table_keeps_slots_instances_and_retainers_unique(self):
        self.cursor.execute("INSERT INTO retainer_inventory VALUES (1, 900, 0, 0)")
        for row in ((1, 901, 0, 0), (1, 900, 0, 1), (2, 902, 0, 0)):
            with self.assertRaises(Exception):
                self.cursor.execute(
                    "INSERT INTO retainer_inventory VALUES (?, ?, ?, ?)", row
                )


class ItemGraphicsSchemaDatabaseTests(unittest.TestCase):
    """item_graphics carries nullable off-hand columns; NULL differs from zero."""

    @classmethod
    def setUpClass(cls):
        import uuid

        cls.schema = "bahamut_seed_test_itemgfx_" + uuid.uuid4().hex[:12]
        cls.settings = replace(base_settings(), database=cls.schema)
        cls.server = database.Connect(cls.settings, None)
        cursor = cls.server.cursor()
        cursor.execute(f"CREATE DATABASE `{cls.schema}`")
        cursor.close()

    @classmethod
    def tearDownClass(cls):
        cursor = cls.server.cursor()
        cursor.execute(f"DROP DATABASE `{cls.schema}`")
        cursor.close()
        cls.server.close()

    def setUp(self):
        self.connection = database.Connect(self.settings, self.schema)
        self.connection.autocommit = True
        self.cursor = self.connection.cursor()
        for statement in statements_in(REPO_ROOT / "sql" / "item_graphics.sql"):
            self.cursor.execute(statement)

    def tearDown(self):
        self.cursor.execute("DROP TABLE IF EXISTS `item_graphics`")
        self.cursor.close()
        self.connection.close()

    def test_off_hand_columns_are_nullable_and_null_stays_distinct_from_zero(self):
        self.cursor.execute(
            "SELECT column_name, is_nullable, column_default "
            "FROM information_schema.columns WHERE table_schema = DATABASE() "
            "AND table_name = 'item_graphics' AND column_name LIKE 'off%'"
        )
        columns = {row[0]: tuple(row[1:]) for row in self.cursor.fetchall()}
        self.assertEqual(
            set(columns),
            {"off_hand_weapon_id", "off_hand_equipment_id", "off_hand_variant_id"},
        )
        for nullable, default in columns.values():
            self.assertEqual(nullable, "YES")
            # MariaDB reports a NULL default as the string 'NULL'.
            self.assertIn(default, (None, "NULL"))
        # An item without an off-hand model holds NULL; one with a model holds
        # its values, including an authored zero variant.
        self.cursor.execute(
            "SELECT item_id, off_hand_weapon_id, off_hand_equipment_id, "
            "off_hand_variant_id FROM item_graphics "
            "WHERE item_id IN (3910001, 4020001, 4020002) ORDER BY item_id"
        )
        self.assertEqual(
            [tuple(row) for row in self.cursor.fetchall()],
            [
                (3910001, None, None, None),
                (4020001, 58, 1, 0),
                (4020002, 59, 1, 10),
            ],
        )


if __name__ == "__main__":
    unittest.main(verbosity=2)
