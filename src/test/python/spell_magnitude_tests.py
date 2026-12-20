"""Check the client spell magnitude import into routed spell potency."""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT))
from tools.codegen import build_spell_magnitudes as magnitudes  # noqa: E402
from tools.codegen.build_action_definitions import read_rows  # noqa: E402


def potencies() -> dict[int, int]:
    rows = read_rows(ROOT / "sql")
    return {
        int(row["id"]): int(row["base_potency"])
        for records in rows.values()
        for row in records
    }


class SpellMagnitudeTests(unittest.TestCase):
    def test_routed_spells_carry_client_magnitudes(self) -> None:
        values = potencies()
        expected = {
            27313: 1050,
            27310: 950,
            27308: 800,
            27346: 1000,
            27347: 2000,
            27315: 2150,
        }
        for command_id, magnitude in expected.items():
            self.assertEqual(values[command_id], magnitude, command_id)

    def test_unrouted_and_zero_magnitude_rows_keep_native_potency(self) -> None:
        values = potencies()
        # Scourge has a client magnitude but no Lua route; Raise has none.
        self.assertEqual(values[28592], 100)
        self.assertEqual(values[27349], 100)
        # Weaponskills stay outside the spell import.
        self.assertEqual(values[27110], 105)

    def test_input_rejects_duplicate_ids(self) -> None:
        text = "id,name_en,magnitude\n27313,Thunder,1050\n27313,Thunder,1050\n"
        with self.assertRaisesRegex(ValueError, "duplicate id 27313"):
            magnitudes.load_magnitudes(text, "input")


if __name__ == "__main__":
    unittest.main()
