"""Unified entry point for the tools.codegen generators.

    python -m tools.codegen            # regenerate every gate-checked table
    python -m tools.codegen --check    # verify they match their sources
    python -m tools.codegen --family command --build-dir build --cpp-only

Families that declare ``meta.targets`` and the seed descriptors under
data/codegen render through the engine module; the remaining build_*
generators run after them and are each also runnable on their own (python -m tools.codegen.build_*).
"""

from __future__ import annotations

import argparse
import sys
import tempfile
from pathlib import Path

from . import common, cpp_enum, engine
from . import (
    build_actor_class_graphic_table,
    build_aetheryte_topology,
    build_action_definitions,
    build_action_table,
    build_bnpc_class_table,
    build_class_name_table,
    build_constant_tables,
    build_consumable_lua_table,
    build_crafting_facility,
    build_materia_conversion,
    build_gc_seal_shop_items,
    build_guildleve_table,
    build_item_table,
    build_journal_marker_table,
    build_lua_specs,
    build_opcode_reference,
    build_quest_enpc_registry,
    build_region_weather_pool_seed,
    build_zone_spawn_seeds,
    build_zone_table,
    build_spell_magnitudes,
    build_status_effect_tables,
    build_starter_profiles,
)


CODE_ROOT = Path(__file__).resolve().parents[2]

# Generators whose C++ product exists only in the build tree.
BUILD_ONLY_GENERATORS = (
    build_status_effect_tables,
    build_consumable_lua_table,
)


def _render_build_only() -> int:
    """Render the build-only headers into a scratch tree so that generator
    validation failures fail --check; the headers themselves are untracked."""
    result = 0
    with tempfile.TemporaryDirectory() as scratch:
        for generator in BUILD_ONLY_GENERATORS:
            result |= generator.main(["--build-dir", scratch, "--cpp-only"])
    return result


def _run_engine(args: argparse.Namespace) -> int:
    root = Path(args.root).resolve()
    families = engine.load_families(root, args.family)
    rendered = engine.render(root, families, native=args.cpp_only)
    if not args.cpp_only:
        return common.write_or_check(
            engine.committed_targets(root, rendered),
            args.check,
            root,
            "python -m tools.codegen",
        )

    result = 0
    for product in rendered:
        result |= cpp_enum.write_or_check(
            root=root,
            build_dir=Path(args.build_dir),
            family=product.family.name,
            header=product.target["header"],
            content=product.content,
            inputs=engine.native_inputs(product),
            check=args.check,
            regen_hint=(
                f"python -m tools.codegen --family {product.family.name} --cpp-only"
            ),
        )
    return result


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Generate or check codegen tables")
    parser.add_argument("--root", default=".", help="repo root")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--family", help="limit the run to one engine family")
    parser.add_argument("--build-dir", help="build tree for --cpp-only headers")
    parser.add_argument("--cpp-only", action="store_true")
    args = parser.parse_args(sys.argv[1:] if argv is None else argv)
    if args.cpp_only and not args.build_dir:
        parser.error("--cpp-only requires --build-dir")
    engine_only = bool(args.family or args.cpp_only)
    # The build_* generators below resolve their sources from the current
    # directory or their own checkout, so a full run cannot honor another root.
    root = Path(args.root).resolve()
    if not engine_only and not root == Path.cwd().resolve() == CODE_ROOT:
        parser.error("--root needs --family or --cpp-only")

    try:
        result = _run_engine(args)
    except engine.CodegenError as exc:
        print(f"codegen failed: {exc}", file=sys.stderr)
        return 1
    if engine_only:
        return result

    passthrough = ["--check"] if args.check else []
    result |= build_actor_class_graphic_table.main(passthrough)
    result |= build_aetheryte_topology.main(passthrough)
    result |= build_action_definitions.main(passthrough)
    result |= build_action_table.main(passthrough)
    result |= build_bnpc_class_table.main(passthrough)
    result |= build_class_name_table.main(passthrough)
    result |= build_gc_seal_shop_items.main(passthrough)
    result |= build_spell_magnitudes.main(passthrough)
    result |= build_constant_tables.main(passthrough)
    result |= build_consumable_lua_table.main(passthrough)
    result |= build_crafting_facility.main(passthrough)
    result |= build_materia_conversion.main(passthrough)
    result |= build_guildleve_table.main(passthrough)
    result |= build_item_table.main(passthrough)
    result |= build_journal_marker_table.main(passthrough)
    result |= build_lua_specs.main(passthrough)
    result |= build_opcode_reference.main(passthrough)
    result |= build_quest_enpc_registry.main(passthrough)
    result |= build_zone_table.main(passthrough)
    result |= build_zone_spawn_seeds.main(passthrough)
    result |= build_region_weather_pool_seed.main(passthrough)
    result |= build_status_effect_tables.main(passthrough)
    result |= build_starter_profiles.main(passthrough)
    if args.check:
        result |= _render_build_only()

    return result


if __name__ == "__main__":
    sys.exit(main())
