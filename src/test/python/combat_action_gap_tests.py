"""Focused checks for combat action metadata and live usage."""

from __future__ import annotations

import pathlib
import re
import sys
import unittest

import yaml

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT))

# Baseline battle_commands metadata: id -> (action_type, base_potency,
# status_id, status_duration, status_chance, tp_cost).
COMMANDS = {
    23144: (2, 100, 0, 0, 0.5, 1000),
    23311: (2, 100, 0, 0, 0.5, 1000),
    23312: (2, 100, 0, 0, 0.5, 1000),
    23315: (4, 100, 223015, 5, 0.35, 1000),
}


def _catalog_rows() -> tuple[dict[str, int], dict[int, list[str]]]:
    from tools.codegen.build_action_definitions import read_rows

    definitions = read_rows(ROOT / "sql")
    columns = list(definitions["ability"][0])
    indexes = {name: index for index, name in enumerate(columns)}
    rows = {
        int(row["id"]): [row[column] for column in columns]
        for records in definitions.values()
        for row in records
        if int(row["id"]) in COMMANDS
    }
    return indexes, rows


class CombatActionGapTests(unittest.TestCase):
    def test_seed_uses_schema_columns_and_keeps_bad_breath_inactive(self) -> None:
        indexes, rows = _catalog_rows()
        self.assertEqual(set(rows), set(COMMANDS))
        for command_id, expected in COMMANDS.items():
            actual = rows[command_id]
            self.assertEqual(
                (
                    int(actual[indexes["action_type"]]),
                    int(actual[indexes["base_potency"]]),
                    int(actual[indexes["status_id"]]),
                    int(actual[indexes["status_duration"]]),
                    float(actual[indexes["status_chance"]]),
                    int(actual[indexes["tp_cost"]]),
                ),
                expected,
            )

        pools = yaml.safe_load((ROOT / "data" / "mob_pools.yaml").read_text())
        live_lists = {int(row["skill_list_id"]) for row in pools["pools"].values()}
        skill_sql = (ROOT / "sql" / "mob_skill_lists.sql").read_text()
        bad_breath_lists = {
            int(list_id)
            for list_id, skill_id in re.findall(
                r"INSERT INTO `mob_skill_lists` VALUES \((\d+), (\d+)\)",
                skill_sql,
            )
            if int(skill_id) == 23285
        }
        self.assertEqual(bad_breath_lists, {5041, 6007})
        self.assertTrue(live_lists.isdisjoint(bad_breath_lists))

    def test_pounce_chain_reaches_dragon_kick_in_seed(self) -> None:
        from tools.codegen.build_action_definitions import read_rows

        by_id = {int(row["id"]): row for row in read_rows(ROOT / "sql")["weaponskill"]}
        pounce, demolish, sucker = by_id[27114], by_id[27115], by_id[27117]
        self.assertEqual(
            {int(pounce["combo_id1"]), int(pounce["combo_id2"])}, {27115, 27117}
        )
        self.assertEqual(int(demolish["combo_id1"]), 27116)
        self.assertEqual(
            (int(sucker["combo_id1"]), int(sucker["combo_id2"])), (27118, 0)
        )


if __name__ == "__main__":
    unittest.main()
