"""Vendored opcode manifest: derive ids from an opcode research catalog.

Usage:

    python -m tools.codegen.build_opcodes --source <path to opcodes.json>
    python -m tools.codegen.build_opcodes --source <path> --check

Background
==========
`tools/ci/check_packet_tree.py` verifies that every opcode-prefixed file in
`src/common/protocol/game/{c2s,s2c}` names an id the catalog knows, on the
matching side. That check needs ids and direction, nothing else, so only the
id lists are vendored here as `data/opcodes.json`; the evidence prose
(names, anchors, pcap observations, payload lengths) stays in the research
catalog. Vendoring is what makes the gate unconditional and in-repo: the
checker reads the vendored file and nothing else.

Refreshing is a maintainer action, run by hand when the research catalog
moves. `--source` is required and has no default: nothing here assumes a
sibling checkout exists, and no gate or regeneration chain calls this tool.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

# The catalog's seven lists, kept in source order. Direction is carried by the
# list name, which is also how the checker buckets ids.
LIST_NAMES = (
    "LobbyServerbound",
    "LobbyClientbound",
    "WorldServerbound",
    "WorldClientbound",
    "MapServerbound",
    "MapClientbound",
    "WorldMapBackend",
)

MANIFEST_RELATIVE_PATH = Path("data") / "opcodes.json"


def find_repo_root() -> Path:
    return Path(__file__).resolve().parents[2]  # codegen -> tools -> bahamut


def manifest_path(repo_root: Path) -> Path:
    return repo_root / MANIFEST_RELATIVE_PATH


def extract_lists(catalog: object) -> dict[str, list[int]]:
    """id-only lists, sorted and de-duplicated, keyed by catalog list name.

    Every expected list must be present: a source that lost one would
    otherwise generate an empty list, and an empty list silently accepts
    nothing rather than failing loudly.
    """
    top = catalog[0] if isinstance(catalog, list) else catalog
    lists = top["lists"]
    missing = [name for name in LIST_NAMES if name not in lists]
    if missing:
        raise KeyError(f"source catalog is missing list(s): {', '.join(missing)}")
    return {
        name: sorted({int(entry["opcode"]) for entry in lists[name]})
        for name in LIST_NAMES
    }


def build_manifest(catalog: object) -> dict:
    top = catalog[0] if isinstance(catalog, list) else catalog
    lists = extract_lists(catalog)
    return {
        "_provenance": {
            "description": (
                "Opcode ids and direction for 1.23b, derived from the "
                "source research catalog. Ids only: the evidence prose "
                "(names, anchors, pcap observations, payload lengths) stays in "
                "that catalog. Not edited by hand."
            ),
            "note": (
                "Ids are de-duplicated per list, so the totals here are below "
                "the catalog's entry count: WorldMapBackend carries both "
                "backbone directions on shared opcode integers, 24 entries "
                "over 20 ids."
            ),
            "source": "xivl-opcodes:opcodes.json",
            "version": top.get("version"),
            "region": top.get("region"),
            "generator": "tools/codegen/build_opcodes.py",
            "entry_count": sum(len(ids) for ids in lists.values()),
        },
        "lists": lists,
    }


def render(manifest: dict) -> str:
    return json.dumps(manifest, indent=2, ensure_ascii=False) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--source",
        required=True,
        type=Path,
        help="path to the research catalog's opcodes.json",
    )
    parser.add_argument(
        "--check",
        action="store_true",
        help="verify the manifest matches the source catalog without writing",
    )
    args = parser.parse_args()

    if not args.source.is_file():
        print(f"opcodes: source catalog not found at {args.source}", file=sys.stderr)
        return 1

    manifest = build_manifest(json.loads(args.source.read_text(encoding="utf-8")))
    text = render(manifest)
    target = manifest_path(find_repo_root())
    name = MANIFEST_RELATIVE_PATH.as_posix()

    if args.check:
        current = target.read_text(encoding="utf-8") if target.is_file() else None
        if current == text:
            print(f"opcodes: {name} is current")
            return 0
        print(
            f"opcodes: {name} differs from {args.source}; regenerate with "
            f'python -m tools.codegen.build_opcodes --source "{args.source}"',
            file=sys.stderr,
        )
        return 1

    target.write_text(text, encoding="utf-8")
    print(f"opcodes: wrote {name} ({manifest['_provenance']['entry_count']} ids)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
