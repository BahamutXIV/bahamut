#!/usr/bin/env python3
"""Build docs/protocol/opcodes.md from the opcode manifest and packet tree."""

from __future__ import annotations

import argparse
import json
import re
from pathlib import Path

from . import common

SECTIONS = (
    ("Lobby serverbound", "LobbyServerbound", ("LobbyOpcode",), "lobby_c2s"),
    ("Lobby clientbound", "LobbyClientbound", ("LobbyOpcode",), "lobby_s2c"),
    (
        "World serverbound",
        "WorldServerbound",
        ("WorldClientOpcode", "MapClientOpcode"),
        "game_c2s",
    ),
    (
        "World clientbound",
        "WorldClientbound",
        ("WorldServerOpcode", "MapServerOpcode"),
        "game_s2c",
    ),
    ("Map serverbound", "MapServerbound", ("MapClientOpcode",), "game_c2s"),
    ("Map clientbound", "MapClientbound", ("MapServerOpcode",), "game_s2c"),
    ("World-map backend", "WorldMapBackend", (), None),
)

PACKET_TREE_PATHS = {
    "lobby_c2s": Path("src/lobby/packets/c2s"),
    "lobby_s2c": Path("src/lobby/packets/s2c"),
    "game_c2s": Path("src/common/protocol/game/c2s"),
    "game_s2c": Path("src/common/protocol/game/s2c"),
}

PREFIXED_PACKET_RE = re.compile(r"^0x([0-9a-f]{4})_.+")
OPCODE_COMMENT_RE = re.compile(r"^// opcodes: (.+)$")
# A World-only packet whose id also names a Map packet in the same tree.
WORLD_COMMENT_RE = re.compile(r"^// world opcodes: (.+)$")
SINGLE_OPCODE_RE = re.compile(r"^0x([0-9a-f]{4})$")
OPCODE_RANGE_RE = re.compile(r"^0x([0-9a-f]{4})-0x([0-9a-f]{4})$")


def parse_enum(header: str, enum_name: str) -> dict[int, str]:
    match = re.search(
        rf"enum class {re.escape(enum_name)}\s*(?::[^{{]+)?\{{(.*?)\}}",
        header,
        re.S,
    )
    if match is None:
        raise SystemExit(f"could not find enum class {enum_name}")

    values: dict[int, str] = {}
    for name, raw_value in re.findall(
        r"(\w+)\s*=\s*(0[xX][0-9A-Fa-f]+|\d+)", match.group(1)
    ):
        values.setdefault(int(raw_value, 0), name)
    return values


def expand_opcodes(spec: str) -> list[int]:
    values: list[int] = []
    for raw_token in spec.split(","):
        token = raw_token.strip()
        single = SINGLE_OPCODE_RE.fullmatch(token)
        if single:
            values.append(int(single.group(1), 16))
            continue

        opcode_range = OPCODE_RANGE_RE.fullmatch(token)
        if opcode_range:
            first = int(opcode_range.group(1), 16)
            last = int(opcode_range.group(2), 16)
            if last < first:
                raise SystemExit(f"inverted opcode range: {token}")
            values.extend(range(first, last + 1))
            continue

        raise SystemExit(f"invalid opcode token: {token}")
    return values


def packet_sources(packet_dir: Path) -> dict[int, Path]:
    sources: dict[int, Path] = {}

    for path in sorted(packet_dir.glob("0x*")):
        match = PREFIXED_PACKET_RE.match(path.name)
        if match is None:
            continue
        opcode = int(match.group(1), 16)
        if opcode not in sources or path.suffix == ".h":
            sources[opcode] = path

    for path in sorted(packet_dir.glob("*.cpp")):
        if path.name.startswith("0x"):
            continue
        lines = path.read_text(encoding="utf-8").splitlines()
        if not lines:
            continue
        match = OPCODE_COMMENT_RE.fullmatch(lines[0].strip())
        if match is None:
            continue
        for opcode in expand_opcodes(match.group(1)):
            sources.setdefault(opcode, path)

    return sources


def world_packet_sources(packet_dir: Path) -> dict[int, Path]:
    sources: dict[int, Path] = {}

    for path in sorted(packet_dir.glob("*.cpp")):
        lines = path.read_text(encoding="utf-8").splitlines()
        match = WORLD_COMMENT_RE.fullmatch(lines[0].strip()) if lines else None
        if match is None:
            continue
        for opcode in expand_opcodes(match.group(1)):
            sources[opcode] = path

    return sources


def source_link(root: Path, source: Path) -> str:
    relative = source.relative_to(root).as_posix()
    target = Path("../..") / source.relative_to(root)
    return f"[`{relative}`]({target.as_posix()})"


def render(root: Path) -> str:
    manifest = json.loads((root / "data" / "opcodes.json").read_text(encoding="utf-8"))
    header = (root / "src" / "common" / "protocol" / "opcodes.h").read_text(
        encoding="utf-8"
    )
    enum_names = {
        enum_name: parse_enum(header, enum_name)
        for enum_name in {
            enum_name for _, _, enum_names, _ in SECTIONS for enum_name in enum_names
        }
    }
    packets = {
        packet_tree: packet_sources(root / PACKET_TREE_PATHS[packet_tree])
        for packet_tree in PACKET_TREE_PATHS
    }
    world_packets = {
        packet_tree: world_packet_sources(root / PACKET_TREE_PATHS[packet_tree])
        for packet_tree in PACKET_TREE_PATHS
    }

    lines = [
        "# Opcodes\n",
        "\n",
        "Opcode ids and directions come from [`data/opcodes.json`](../../data/opcodes.json).\n",
        "Names come from [`opcodes.h`](../../src/common/protocol/opcodes.h).\n",
        "Packet links identify the canonical source file when one exists.\n",
        "\n",
        "Regenerate with `python -m tools.codegen.build_opcode_reference`.\n",
    ]

    for heading, list_name, section_enums, packet_tree in SECTIONS:
        lines.extend(
            [
                "\n",
                f"## {heading}\n",
                "\n",
                "| Opcode | Name | Packet source |\n",
                "|---:|---|---|\n",
            ]
        )
        for opcode in manifest["lists"][list_name]:
            name = next(
                (
                    enum_names[enum_name][opcode]
                    for enum_name in section_enums
                    if opcode in enum_names[enum_name]
                ),
                "",
            )
            sources = packets.get(packet_tree, {})
            if list_name.startswith("World"):
                sources = {**sources, **world_packets.get(packet_tree, {})}
            packet = source_link(root, sources[opcode]) if opcode in sources else ""
            lines.append(f"| `0x{opcode:04X}` | {name} | {packet} |\n")

    return "".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", default=".", help="repository root")
    parser.add_argument(
        "--check",
        action="store_true",
        help="verify the committed reference without writing",
    )
    args = parser.parse_args(argv)

    root = Path(args.root).resolve()
    output = root / "docs" / "protocol" / "opcodes.md"
    return common.write_or_check(
        {output: render(root)},
        args.check,
        root,
        "python -m tools.codegen.build_opcode_reference",
    )


if __name__ == "__main__":
    raise SystemExit(main())
