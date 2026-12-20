"""Check the lossless shop definitions and the local GC stock producer."""

from __future__ import annotations

import hashlib
import json
import re
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT))
from tools.codegen import build_gc_seal_shop_items as gc  # noqa: E402


NORMAL_DIGEST = "03a2765287c3a68de5e88eba554c0abc4fd43cae3e5fddc5c7281679c6dcabef"
GC_DIGEST = "ac2b63b7002e7cc5bb55c3589c22bdf885c524bd2799a9930e6a4759b591eb48"
ITEM_SYMBOL = r"bahamut\.item\.[A-Z][A-Z0-9_]*"
ITEM_VALUES = {
    f"bahamut.item.{name}": int(value)
    for name, value in re.findall(
        r"^    ([A-Z][A-Z0-9_]*)\s*= (\d+),$",
        (ROOT / "scripts/enum/item.lua").read_text(encoding="utf-8"),
        re.MULTILINE,
    )
}
COMPANY_SYMBOL = r"bahamut\.grandCompany\.[A-Z][A-Z0-9_]*"
COMPANY_VALUES = {
    f"bahamut.grandCompany.{name}": int(value)
    for name, value in re.findall(
        r"^    ([A-Z][A-Z0-9_]*)\s*= (\d+),$",
        (ROOT / "scripts/enum/grand_company.lua").read_text(encoding="utf-8"),
        re.MULTILINE,
    )
}
NORMAL_ROW = re.compile(
    r"\[(\d+)\] = \{ itemId = ("
    + ITEM_SYMBOL
    + r"), itemQuality = (\d+), price = (-?\d+) \},"
)


def tuple_digest(rows: list[tuple[int, ...]]) -> str:
    return hashlib.sha256(
        json.dumps(rows, separators=(",", ":")).encode("ascii")
    ).hexdigest()


def item_id(symbol: str, path: Path) -> int:
    try:
        return ITEM_VALUES[symbol]
    except KeyError as error:
        raise ValueError(f"{path}: unknown item enum {symbol}") from error


def definition_lines(path: Path) -> list[str]:
    lines = [
        line.strip()
        for line in path.read_text(encoding="utf-8").splitlines()
        if line.strip() and not line.strip().startswith("--")
    ]
    if lines[:2] != ["return", "{"] or lines[-1:] != ["}"]:
        raise ValueError(f"{path}: expected returned definition table")
    return lines[2:-1]


def normal_rows(path: Path) -> list[tuple[int, ...]]:
    rows: list[tuple[int, ...]] = []
    shops: set[int] = set()
    keys: set[tuple[int, int]] = set()
    shop: int | None = None
    opening = False
    for line in definition_lines(path):
        if group := re.fullmatch(r"\[(\d+)\]\s*=", line):
            if shop is not None or opening:
                raise ValueError(f"{path}: unclosed shop")
            shop = int(group[1])
            if shop in shops:
                raise ValueError(f"{path}: duplicate shop {shop}")
            shops.add(shop)
            opening = True
        elif line == "{" and opening:
            opening = False
        elif line == "}," and shop is not None and not opening:
            shop = None
        elif (match := NORMAL_ROW.fullmatch(line)) and shop is not None and not opening:
            row_key_text, item_symbol, quality_text, price_text = match.groups()
            row_key, quality, price = map(int, (row_key_text, quality_text, price_text))
            item = item_id(item_symbol, path)
            if (shop, row_key) in keys:
                raise ValueError(f"{path}: duplicate composite key")
            if not all(0 <= value <= 0xFFFFFFFF for value in (shop, row_key, item)):
                raise ValueError(f"{path}: ID outside uint32")
            if not 0 <= quality <= 0xFF or not -0x80000000 <= price <= 0x7FFFFFFF:
                raise ValueError(f"{path}: quality/price outside schema domain")
            keys.add((shop, row_key))
            rows.append((row_key, shop, item, quality, price))
        else:
            raise ValueError(f"{path}: unsupported definition: {line}")
    if shop is not None or opening:
        raise ValueError(f"{path}: unclosed shop")
    return rows


def gc_rows(path: Path) -> list[tuple[int, ...]]:
    fields = ", ".join(
        f"{name} = ({ITEM_SYMBOL})"
        if name == "itemId"
        else f"{name} = ({COMPANY_SYMBOL})"
        if name == "companyId"
        else f"{name} = (-?\\d+)"
        for name in gc.LUA_FIELDS
    )
    pattern = re.compile(r"\[(\d+)\] = \{ " + fields + r" \},")
    rows: list[tuple[int, ...]] = []
    for line in definition_lines(path):
        match = pattern.fullmatch(line)
        if match is None:
            raise ValueError(f"{path}: unsupported definition: {line}")
        key, *matched_values = match.groups()
        values = tuple(
            item_id(value, path)
            if name == "itemId"
            else COMPANY_VALUES[value]
            if name == "companyId"
            else int(value)
            for name, value in zip(gc.LUA_FIELDS, matched_values)
        )
        if int(key) != values[0]:
            raise ValueError(f"{path}: row key does not match shopRowId")
        rows.append(values)
    if len({row[0] for row in rows}) != len(rows):
        raise ValueError(f"{path}: duplicate row key")
    return rows


class ShopCatalogTests(unittest.TestCase):
    def test_normal_full_composite_projection(self):
        rows = normal_rows(ROOT / "scripts/data/shops.lua")
        self.assertEqual(len(rows), 1793)
        self.assertEqual(len({row[1] for row in rows}), 239)
        self.assertEqual(len({row[0] for row in rows}), 1782)
        self.assertEqual(rows, sorted(rows, key=lambda row: (row[1], row[0])))
        self.assertEqual(
            tuple_digest(sorted(rows, key=lambda row: (row[0], row[1]))),
            NORMAL_DIGEST,
        )
        indexed = {(row[1], row[0]): row[2:] for row in rows}
        for key in range(1064001, 1064012):
            self.assertIn((4001, key), indexed)
            self.assertIn((4002, key), indexed)
            self.assertEqual(indexed[4001, key], indexed[4002, key])

    def test_gc_full_input_and_generated_projection(self):
        rows = gc.load_rows(ROOT / gc.INPUT)
        self.assertEqual(len(rows), 402)
        self.assertEqual(tuple_digest(rows), GC_DIGEST)
        for company in (1, 2, 3):
            self.assertEqual(sum(row[6] == company for row in rows), 134)
        output = ROOT / gc.OUTPUT
        item_names = gc.load_item_names(ROOT / gc.ITEM_PINS)
        self.assertEqual(
            output.read_bytes(), gc.render(rows, item_names).encode("utf-8")
        )
        self.assertEqual(gc_rows(output), rows)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            for relative in (gc.INPUT, gc.ITEM_PINS):
                target = root / relative
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes((ROOT / relative).read_bytes())
            self.assertEqual(gc.main(["--root", str(root)]), 0)
            self.assertEqual((root / gc.OUTPUT).read_bytes(), output.read_bytes())

    def source(self, text: str) -> Path:
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        path = Path(directory.name) / "stock.csv"
        path.write_text(text, encoding="utf-8", newline="")
        return path

    def test_gc_rejects_wrong_header_and_short_row(self):
        header = ",".join(gc.COLUMNS) + "\n"
        with self.assertRaisesRegex(ValueError, r"stock.csv:1: expected columns"):
            gc.load_rows(self.source("item_id,shop_row_id\n"))
        with self.assertRaisesRegex(ValueError, r"stock.csv:2: expected 9 fields"):
            gc.load_rows(self.source(header + "1,2\n"))

    def test_gc_rejects_invalid_field_and_duplicate_key(self):
        header = ",".join(gc.COLUMNS) + "\n"
        valid = ["1", "2", "1", "1", "3", "0", "1", "0", "1"]
        for index, value, message in (
            (1, "x", "item_id: expected integer"),
            (3, "-1", "item_quantity: outside"),
            (0, "4294967296", "shop_row_id: outside"),
            (2, "256", "item_quality: outside"),
            (5, "256", "rank_requirement: outside"),
            (4, "2147483648", "seal_cost: outside"),
            (4, "-2147483649", "seal_cost: outside"),
        ):
            with self.subTest(field=gc.COLUMNS[index], value=value):
                cells = valid.copy()
                cells[index] = value
                with self.assertRaisesRegex(ValueError, "stock.csv:2:" + message):
                    gc.load_rows(self.source(header + ",".join(cells) + "\n"))
        row = ",".join(valid) + "\n"
        with self.assertRaisesRegex(
            ValueError, r"stock.csv:3:shop_row_id: duplicate key 1"
        ):
            gc.load_rows(self.source(header + row + row))

    def test_gc_preserves_schema_endpoints_and_sorts_keys(self):
        # SQL permits zero quantities and signed costs; these are schema controls.
        path = self.source(
            ",".join(gc.COLUMNS) + "\n"
            "4294967295,4294967295,255,4294967295,2147483647,255,4294967295,4294967295,4294967295\n"
            "0,0,0,0,-2147483648,0,0,0,0\n"
        )
        rows = gc.load_rows(path)
        self.assertEqual(rows[0], (0, 0, 0, 0, -2147483648, 0, 0, 0, 0))
        self.assertEqual(
            rows[1],
            (
                4294967295,
                4294967295,
                255,
                4294967295,
                2147483647,
                255,
                4294967295,
                4294967295,
                4294967295,
            ),
        )


if __name__ == "__main__":
    unittest.main()
