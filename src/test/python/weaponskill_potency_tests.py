"""Check the TP-keyed base potency of the player weaponskills."""

from __future__ import annotations

import math
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT))
from tools.codegen.build_action_definitions import read_rows  # noqa: E402

# Fitted to the Lv26-27 anchors of the battle-result join.
FITTED = {
    "fast_blade": 105,
    "shield_bash": 91,
    "phalanx": 92,
    "skull_sunder": 104,
    "brutal_swing": 91,
    "fracture": 85,
    "vorpal_thrust": 130,
}
# DESIGN: the skills the 1.22a hotfix raised the physical damage of.
HOTFIX = {"aura_pulse", "dragon_kick", "goring_blade", "riot_blade"}
OPENER = 105
# DESIGN: rows the scale under- or over-prices for their recast, proc or
# combo role; the doc lists the weight behind each value.
WEIGHTED = {
    "concussive_blow": 105,
    "pounce": 105,
    "simian_thrash": 20,
    "haymaker": 102,
    "rage_of_halone": 28,
    "dragon_kick": 78,
    "steel_cyclone": 84,
    "bloodletter": 137,
    "chaos_thrust": 38,
    "full_thrust": 95,
}
# DESIGN: whole-action multiplier per TP cost; costs under 1000 interpolate
# from 0.85 at 250 TP to 1.0 at 1000 TP.
TP_SCALE = {1000: 1.0, 1500: 1.1, 2000: 1.35, 3000: 1.8}


def tp_multiplier(tp_cost: int) -> float:
    if tp_cost < 1000:
        return 0.8 + tp_cost / 5000
    return TP_SCALE[tp_cost]


def derived(row: dict) -> int:
    area = 0.8 if int(row["aoe_type"]) != 0 else 1.0
    hotfix = 1.1 if row["name"].strip("'") in HOTFIX else 1.0
    hits = int(row["num_hits"])
    value = OPENER * tp_multiplier(int(row["tp_cost"])) * area * hotfix / hits
    return math.floor(value + 0.5 + 1e-9)


def weaponskills() -> dict[str, dict]:
    return {
        row["name"].strip("'"): row for row in read_rows(ROOT / "sql")["weaponskill"]
    }


class WeaponskillPotencyTests(unittest.TestCase):
    def test_fitted_rows_keep_their_values(self) -> None:
        rows = weaponskills()
        for name, potency in FITTED.items():
            self.assertEqual(int(rows[name]["base_potency"]), potency, name)

    def test_weighted_rows_keep_their_values(self) -> None:
        rows = weaponskills()
        for name, potency in WEIGHTED.items():
            self.assertEqual(int(rows[name]["base_potency"]), potency, name)
        self.assertEqual(int(rows["dragon_kick"]["num_hits"]), 2)
        self.assertEqual(int(rows["steel_cyclone"]["tp_cost"]), 1000)

    def test_every_other_row_follows_the_tp_scale(self) -> None:
        rows = weaponskills()
        self.assertEqual(len(rows), 50)
        for name, row in rows.items():
            if name not in FITTED and name not in WEIGHTED:
                self.assertEqual(int(row["base_potency"]), derived(row), name)

    def test_selected_rows_are_pinned(self) -> None:
        rows = weaponskills()
        expected = {
            "pummel": 105,
            "heavy_swing": 105,
            "true_thrust": 105,
            "heavy_shot": 105,
            "maim": 116,
            "howling_fist": 189,
            "spirits_within": 189,
            "dragon_kick": 78,
            "simian_thrash": 20,
            "chaos_thrust": 38,
            "quick_nock": 84,
            "war_drum": 76,
            "haymaker": 102,
        }
        for name, potency in expected.items():
            self.assertEqual(int(rows[name]["base_potency"]), potency, name)


if __name__ == "__main__":
    unittest.main()
