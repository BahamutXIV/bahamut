from __future__ import annotations

import copy
import sys
import unittest
from pathlib import Path

if len(sys.argv) != 2:
    raise RuntimeError("usage: aetheryte_topology_tests.py <repo-root>")

REPO_ROOT = Path(sys.argv.pop()).resolve()
sys.path.insert(0, str(REPO_ROOT))

from tools.codegen import build_aetheryte_topology as topology  # noqa: E402

_VALID = {
    "regions": [
        {
            "id": 1,
            "aetherytes": {"first": 100, "last": 119},
            "zones": [10, 11],
            "city": 100,
            "parents": {101: [102, 103]},
        },
        {
            "id": 2,
            "aetherytes": {"first": 200, "last": 219},
            "zones": [20],
            "parents": {201: [202]},
        },
    ]
}


class AetheryteTopologyTests(unittest.TestCase):
    def _rejects(self, mutate) -> None:
        data = copy.deepcopy(_VALID)
        mutate(data)
        with self.assertRaises(topology.AetheryteTopologyError):
            topology.parse_topology(data)

    def test_overlapping_aetheryte_ranges_are_rejected(self) -> None:
        self._rejects(lambda d: d["regions"][1]["aetherytes"].update(first=119))

    def test_child_under_two_parents_is_rejected(self) -> None:
        self._rejects(lambda d: d["regions"][0]["parents"].update({104: [102]}))

    def test_more_than_five_children_are_rejected(self) -> None:
        self._rejects(
            lambda d: d["regions"][0]["parents"].update(
                {101: [102, 103, 104, 105, 106, 107]}
            )
        )

    def test_child_outside_region_range_is_rejected(self) -> None:
        self._rejects(lambda d: d["regions"][0]["parents"].update({101: [202]}))

    def test_city_outside_region_range_is_rejected(self) -> None:
        self._rejects(lambda d: d["regions"][0].update(city=200))

    def test_zone_in_two_regions_is_rejected(self) -> None:
        self._rejects(lambda d: d["regions"][1]["zones"].append(10))

    def test_unknown_region_key_is_rejected(self) -> None:
        self._rejects(lambda d: d["regions"][0].update(cty=101))

    def test_parent_listed_as_child_is_rejected(self) -> None:
        self._rejects(lambda d: d["regions"][1]["parents"].update({201: [201]}))


if __name__ == "__main__":
    unittest.main()
