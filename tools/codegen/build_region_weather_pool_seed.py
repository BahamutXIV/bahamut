"""region_weather_pool seed writer.

Usage:

    python -m tools.codegen.build_region_weather_pool_seed
    python -m tools.codegen.build_region_weather_pool_seed --check

Each `data/regions/<slug>/region.yaml` may carry a `weather_pool` list of
weather IDs. `data/weather.yaml` owns the IDs and their names; the SET
constants in the output are generated from it, one per ID a pool uses.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

import yaml

from .common import load_yaml, write_or_check

REGIONS_DIR = Path("data") / "regions"
WEATHER_YAML = Path("data") / "weather.yaml"
OUT_SQL = Path("sql") / "region_weather_pool.sql"

HEADER = """\
-- Generated from data/regions/*/region.yaml by tools/codegen/build_region_weather_pool_seed.py. Do not edit.
-- data/weather.yaml owns weather IDs.
DROP TABLE IF EXISTS `region_weather_pool`;
CREATE TABLE IF NOT EXISTS `region_weather_pool` (
  `region_id` smallint(6) unsigned NOT NULL,
  `weather_id` smallint(6) unsigned NOT NULL,
  PRIMARY KEY (`region_id`, `weather_id`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;
"""

_U16_MAX = 0xFFFF


def _weather_names(path: Path) -> dict[int, str]:
    entries = load_yaml(path)["entries"]
    return {entry["id"]: entry["name"] for entry in entries}


def _is_u16(value: object) -> bool:
    return type(value) is int and 0 < value <= _U16_MAX


def _pools(regions_dir: Path, names: dict[int, str]) -> dict[int, list[int]]:
    """Return each region's sorted weather pool, validating against weather.yaml."""
    pools: dict[int, list[int]] = {}
    for path in sorted(regions_dir.glob("*/region.yaml")):
        record = yaml.safe_load(path.read_text(encoding="utf-8"))
        if not isinstance(record, dict) or not _is_u16(record.get("region")):
            raise SystemExit(f"{path}: expected a mapping with a u16 region id")
        region = record["region"]
        if "weather_pool" not in record:
            continue
        pool = record["weather_pool"]
        if not isinstance(pool, list) or not pool:
            raise SystemExit(f"{path}: weather_pool must be a nonempty list")
        unknown = [w for w in pool if w not in names]
        if unknown:
            raise SystemExit(f"{path}: unknown weather id {unknown[0]!r}")
        if len(set(pool)) != len(pool):
            raise SystemExit(f"{path}: duplicate weather id in weather_pool")
        if region in pools:
            raise SystemExit(f"{path}: region {region} has two weather pools")
        pools[region] = sorted(pool)
    if not pools:
        raise SystemExit(f"{regions_dir}: no weather_pool found")
    return pools


def build_sql(root: Path) -> str:
    names = _weather_names(root / WEATHER_YAML)
    pools = _pools(root / REGIONS_DIR, names)
    used = sorted({weather for pool in pools.values() for weather in pool})
    width = max(len(names[weather]) for weather in used)
    chunks = [HEADER.rstrip("\n"), ""]
    chunks.extend(f"SET @WEATHER_{names[w]:<{width}} = {w};" for w in used)
    chunks.append("")
    for region in sorted(pools):
        chunks.extend(
            f"INSERT INTO region_weather_pool VALUES ({region}, @WEATHER_{names[w]});"
            for w in pools[region]
        )
    chunks.append("")
    return "\n".join(chunks)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build the region_weather_pool seed")
    parser.add_argument("--root", default=".", help="repo root")
    parser.add_argument(
        "--check", action="store_true", help="verify generated output is current"
    )
    args = parser.parse_args(argv)
    root = Path(args.root).resolve()
    return write_or_check(
        {root / OUT_SQL: build_sql(root)},
        args.check,
        root,
        "python -m tools.codegen.build_region_weather_pool_seed",
    )


if __name__ == "__main__":
    sys.exit(main())
