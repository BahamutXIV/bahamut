#!/usr/bin/env python3
"""Generate each subsystem's command identities and explicit Lua routes."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import re

from . import common

# The SQL family selects a typed owner; Lua headers supply explicit routes.
OWNERS = {
    "ability": ("Ability", "ability", "Ability", "Abilities"),
    "spell": ("Spell", "spell", "Magic", "Spells"),
    "weaponskill": ("WeaponSkill", "weapon_skill", "WeaponSkill", "WeaponSkills"),
    "mobskill": ("MobSkill", "mobskill", "WeaponSkill", "MobSkills"),
    "gathering": (
        "GatheringAction",
        "gathering/gathering_actions",
        None,
        "GatheringActions",
    ),
    "synthesis": (
        "SynthesisAction",
        "crafting/synthesis_actions",
        None,
        "SynthesisActions",
    ),
    "parley": ("ParleyAction", "command/parley_actions", None, "ParleyActions"),
    "mob_transition": (
        "std::uint32_t",
        "mob/mob_transitions",
        None,
        "MobTransitions",
    ),
}
CATEGORIES = {
    "abilities": "ability",
    "spells": "spell",
    "weaponskills": "weaponskill",
    "mobskills": "mobskill",
    "gathering": "gathering",
}
# The local each family's leaves return; the metadata reader accepts only it.
LEAF_OBJECTS = {
    "abilities": "abilityObject",
    "spells": "spellObject",
    "weaponskills": "weaponskillObject",
    "mobskills": "mobskillObject",
    "gathering": "abilityObject",
}

# Leaf-declared metadata, in BattleCommandSpec member order (designated
# initializers must follow it). A value maps to its C++ expression; a boolean
# member accepts only `true`.
LEAF_METADATA = {
    "targetPolicy": {
        '"self"': "BattleCommandTargetPolicy::Self",
        '"friendly"': "BattleCommandTargetPolicy::FriendlyAlive",
        '"friendly_ko"': "BattleCommandTargetPolicy::FriendlyKO",
        '"hostile"': "BattleCommandTargetPolicy::HostileAlive",
    },
    "aoeRelation": {
        '"hostile"': "AoeRelation::Hostile",
        '"all_combatants"': "AoeRelation::AllCombatants",
    },
    "areaConversion": {"true": "true"},
    "recastFollowsWeaponDelay": {"true": "true"},
    "ownClassScaledMp": {"true": "true"},
    "enmityCutMax": {},
    "partyEnmity": {"true": "true"},
    "comboHalvesCast": {"true": "true"},
    "manualShot": {"true": "true"},
    "throwingWeapon": {"true": "true"},
    "selfEnmityCut": {},
    "activationEnmity": {},
}
# Spell-leaf fields for a hostile mob's cast. They stay out of the shared
# BattleCommandSpec, so players and allied mobs keep the row's behavior.
MOB_ROUTE_METADATA = {
    # A hostile mob casts the shared leaf at its foe.
    "hostileMobAtFoe": {"true": "true"},
    # Only a hostile mob takes the leaf, at its foe. Others keep the generic path.
    "hostileMobOnly": {"true": "true"},
}
ALL_METADATA = {**LEAF_METADATA, **MOB_ROUTE_METADATA}
# Unsigned integer members: the literal is a decimal from 1 through the bound.
INTEGER_METADATA = {
    "enmityCutMax": 65535,
    "selfEnmityCut": 65535,
    "activationEnmity": 65535,
}
LEAF_FIELDS = "|".join(ALL_METADATA)
# Any family's object name followed by a metadata field, used to reject a leaf
# that declares metadata on another family's name.
ANY_LEAF_OBJECT = re.compile(
    r"^\s*("
    + "|".join(sorted(set(LEAF_OBJECTS.values())))
    + r"|commandObject)\.("
    + LEAF_FIELDS
    + r")\b"
)


# Thunder for the placed MSQ ally casters, Blizzard and Fire for the
# thaumaturge companion behavior, Aero for the conjurer behavior.
ALLIED_MOB_SPELLS = frozenset({27308, 27310, 27313, 27353})

# The class spells in seeded mob spell lists 1-6 that hostile mobs may cast. No
# retail capture shows which spells ambient mobs cast.
HOSTILE_MOB_SPELLS = frozenset(
    {27308, 27309, 27310, 27313, 27314, 27346, 27350, 27353, 27355, 27356}
)


def split_values(values: str) -> list[str]:
    result = []
    start, index, quoted = 0, 0, False
    while index < len(values):
        if values[index] == "'":
            if quoted and index + 1 < len(values) and values[index + 1] == "'":
                index += 2
                continue
            quoted = not quoted
        elif values[index] == "," and not quoted:
            result.append(values[start:index].strip())
            start = index + 1
        index += 1
    if quoted:
        raise ValueError("unterminated SQL string")
    return result + [values[start:].strip()]


def read_rows(sql_dir: Path) -> dict[str, list[dict]]:
    text = (sql_dir / "actions.sql").read_text(encoding="utf-8")
    ddl = re.search(
        r"CREATE TABLE(?: IF NOT EXISTS)? `actions`\s*\((.*?)\) ENGINE=", text, re.S
    )
    if ddl is None:
        raise ValueError("actions: missing DDL")
    columns = re.findall(r"^\s*`(\w+)`", ddl[1], re.M)
    variables = dict(re.findall(r"^SET (@\w+) = (-?\d+|'(?:''|[^'])*');", text, re.M))
    result = {family: [] for family in OWNERS}
    seen = set()
    raw_types = {
        "ability": 3,
        "spell": 4,
        "weaponskill": 2,
        "mobskill": 2,
        "gathering": 3,
        "synthesis": 2,
        "parley": 2,
        "mob_transition": 0,
    }
    for line in text.splitlines():
        match = re.match(r"INSERT INTO `actions` VALUES \((.*)\);", line)
        if match is None:
            continue
        values = split_values(match[1])
        if len(values) != len(columns):
            raise ValueError("actions: invalid field count")
        row = dict(zip(columns, (variables.get(v, v) for v in values)))
        family = row["family"].strip("'")
        if family not in OWNERS or int(row["command_type"]) != raw_types[family]:
            raise ValueError(f"invalid action family/type: {row['id']} {family}")
        command_id = int(row["id"])
        if command_id in seen or 29902 <= command_id <= 29918:
            raise ValueError(f"duplicate or obsolete command ID {command_id}")
        seen.add(command_id)
        result[family].append(row)
    for family, rows in result.items():
        if not rows:
            raise ValueError(f"{family}: no definitions")
        rows.sort(key=lambda row: int(row["id"]))
    return result


def read_leaves(root: Path, rows: dict):
    """Yield (path, script text, first id, last id) for every routed leaf."""
    owners = {
        int(row["id"]): table for table, records in rows.items() for row in records
    }
    for category in sorted((root / "scripts/actions").iterdir()):
        if not category.is_dir():
            continue
        if category.name not in CATEGORIES:
            raise ValueError(f"unsupported action directory {category.name}")
        for path in sorted(category.rglob("*.lua")):
            if path.name == "default.lua":
                continue
            # The native placed-Gigantoad guard owns this shared dispatcher;
            # it must not create global routes for unrelated mob skill users.
            if (
                path.relative_to(root / "scripts/actions").as_posix()
                == "mobskills/gigantoad.lua"
            ):
                continue
            text = path.read_text(encoding="utf-8")
            headers = re.findall(
                r"^-- Command IDs?: (\d+)(?:-(\d+))?\s*$",
                text,
                re.M,
            )
            if len(headers) != 1:
                raise ValueError(f"{path}: expected one Command ID header")
            lo, hi = int(headers[0][0]), int(headers[0][1] or headers[0][0])
            for command_id in range(lo, hi + 1):
                if owners.get(command_id) != CATEGORIES[category.name]:
                    raise ValueError(f"{path}: wrong owner for {command_id}")
            name = LEAF_OBJECTS[category.name]
            if not re.search(rf"^local {name} = {{}}$", text, re.M):
                raise ValueError(f"{path}: expected `local {name} = {{}}`")
            yield path, text, lo, hi


def read_routes(root: Path, rows: dict) -> dict[int, str]:
    routes = {}
    for path, _text, lo, hi in read_leaves(root, rows):
        for command_id in range(lo, hi + 1):
            if command_id in routes:
                raise ValueError(f"{path}: duplicate route for {command_id}")
            routes[command_id] = (
                path.relative_to(root / "scripts").with_suffix("").as_posix()
            )
    return routes


LONG_COMMENT = re.compile(r"--\[(=*)\[.*?\]\1\]", re.S)
BLOCK_OPEN = re.compile(r"\b(?:function|if|for|while|repeat)\b")
BLOCK_CLOSE = re.compile(r"\b(?:end|until)\b")
# A field that looks like metadata: a plain literal string, boolean or number
# assigned to the leaf object. Hooks (functions) and tables such as aoeOverride do not.
LEAF_METADATA_LOOKALIKE = (
    r"^\s*{name}\.(\w+)\s*=\s*"
    r"""(?:"[^"]*"|'[^']*'|true|false|-?[0-9]+(?:\.[0-9]*)?|-?\.[0-9]+)\s*$"""
)
# A single-quoted Lua string, read like the double-quoted keys of ALL_METADATA.
SINGLE_QUOTED = re.compile(r"'([^'\"\\]*)'")


def leaf_metadata(path: Path, text: str, name: str) -> dict[str, str]:
    """Read the top-level `<name>.<field> = <literal>` lines of a leaf.

    `name` is the family's object name (LEAF_OBJECTS); metadata declared on any
    other leaf object name is rejected.

    Long comments may not mention a metadata field and a declaration must sit
    at block depth zero. Any other plain string or boolean assignment to
    `commandObject.<name>` with an unknown name is rejected as a misspelling;
    functions, tables and fields assigned expressions are not metadata.
    """
    line_re = re.compile(
        r"^" + re.escape(name) + r"\.(" + LEAF_FIELDS + r")\s*=\s*(.+?)\s*$", re.M
    )
    mention_re = re.compile(r"\b" + re.escape(name) + r"\.(?:" + LEAF_FIELDS + r")\b")
    lookalike_re = re.compile(LEAF_METADATA_LOOKALIKE.format(name=re.escape(name)))
    for match in LONG_COMMENT.finditer(text):
        if mention_re.search(match[0]):
            raise ValueError(f"{path}: metadata inside a long comment")
    code = LONG_COMMENT.sub(lambda m: chr(10) * m[0].count(chr(10)), text)
    found: dict[str, str] = {}
    depth = 0
    declared = 0
    for line in code.splitlines():
        line = re.sub(r"\s*--.*$", "", line)
        other = ANY_LEAF_OBJECT.match(line)
        if other and other[1] != name:
            raise ValueError(
                f"{path}: metadata must be declared on {name}, not {other[1]}"
            )
        match = line_re.match(line)
        if match:
            field, literal = match[1], match[2]
            if depth != 0:
                raise ValueError(f"{path}: {field} declared inside a block")
            if field in INTEGER_METADATA:
                valid = (
                    re.fullmatch(r"[1-9][0-9]*", literal) is not None
                    and int(literal) <= INTEGER_METADATA[field]
                )
                value = f"{literal}U"
            else:
                key = SINGLE_QUOTED.sub(r'"\1"', literal)
                valid = key in ALL_METADATA[field]
                value = ALL_METADATA[field].get(key)
            if field in MOB_ROUTE_METADATA and name != "spellObject":
                valid = False
            if not valid or field in found:
                raise ValueError(f"{path}: invalid or repeated {field} = {literal}")
            found[field] = value
        else:
            lookalike = lookalike_re.match(line)
            if lookalike and lookalike[1] not in ALL_METADATA:
                raise ValueError(
                    f"{path}: unknown metadata field {name}.{lookalike[1]}"
                )
        declared += len(mention_re.findall(line))
        depth += len(BLOCK_OPEN.findall(line)) - len(BLOCK_CLOSE.findall(line))
    if declared != len(found):
        raise ValueError(
            f"{path}: declare metadata as one top-level `{name}.<field> = <literal>` line"
        )
    # Shared metadata would reach the players a mob-only leaf leaves alone.
    if "hostileMobOnly" in found and len(found) != 1:
        raise ValueError(f"{path}: hostileMobOnly takes no other metadata")
    return found


def read_metadata(root: Path, rows: dict) -> dict[int, dict[str, str]]:
    """Read the metadata each routed leaf declares, keyed by command id."""
    metadata = {}
    for path, text, lo, hi in read_leaves(root, rows):
        name = LEAF_OBJECTS[path.relative_to(root / "scripts/actions").parts[0]]
        found = leaf_metadata(path, text, name)
        if found:
            for command_id in range(lo, hi + 1):
                metadata[command_id] = found
    return metadata


def shared_routes(root: Path, rows: dict) -> dict[int, str]:
    """The routes players and allied mobs take: all but hostile-mob-only leaves."""
    metadata = read_metadata(root, rows)
    return {
        command_id: route
        for command_id, route in read_routes(root, rows).items()
        if "hostileMobOnly" not in metadata.get(command_id, {})
    }


def render_owner(
    table: str, rows: list[dict], routes: dict, metadata: dict | None = None
) -> str:
    kind, _path, battle_type, _plural = OWNERS[table]
    lines = [
        "// GENERATED from sql/actions.sql and scripts/actions. Do not edit.\n",
        f"const std::array<{kind}, {len(rows)}> kDefinitions = {{ {{\n",
    ]
    if table == "mob_transition":
        # Mob transitions carry no definition; only their ids are routed.
        lines.extend(f"    {int(row['id'])}U,\n" for row in rows)
        lines.append("} };\n")
        return "".join(lines)
    for row in rows:
        command_id = int(row["id"])
        values = [f"{command_id}U", row["class_job"], row["level"]]
        declared = (metadata or {}).get(command_id, {})
        shared = "hostileMobOnly" not in declared
        script = json.dumps(routes.get(command_id, "") if shared else "")
        if battle_type:
            extra = "".join(
                f", .{name} = {declared[name]}"
                for name in LEAF_METADATA
                if name in declared
            )
            values.append(
                f"BattleCommandSpec{{ .commandType = BattleCommandType::{battle_type}, .scriptName = {script}{extra} }}"
            )
            if table == "mobskill":
                # The action name drives the part-requirement keyword map.
                values.append(json.dumps(row["name"].strip("'").replace("''", "'")))
            if table == "spell":
                # Class-zero spells retain their mob context. Hostile list
                # casters share the class spells in HOSTILE_MOB_SPELLS. Placed
                # MSQ ally casters and the companion behaviors share those in
                # ALLIED_MOB_SPELLS.
                values.extend(
                    [
                        "true"
                        if int(row["class_job"]) == 0
                        or command_id in HOSTILE_MOB_SPELLS
                        else "false",
                        "true" if command_id in ALLIED_MOB_SPELLS else "false",
                    ]
                )
        else:
            values.append(row["recast_time"] if row["recast_time"] != "NULL" else "0")
            if table == "gathering":
                values.extend(
                    [
                        row["status_id"],
                        row["status_duration"] + "U",
                        row["status_chance"]
                        + ("F" if "." in row["status_chance"] else ".0F"),
                        script,
                    ]
                )
        lines.append("    { " + ", ".join(values) + " },\n")
    lines.append("} };\n")
    if table == "spell":
        # A hostile mob's cast takes these leaves and aims them at its foe.
        mob_routes = [
            (command_id, routes[command_id])
            for command_id, declared in sorted((metadata or {}).items())
            if MOB_ROUTE_METADATA.keys() & declared.keys()
        ]
        lines.append(
            f"const std::array<HostileMobSpellRoute, {len(mob_routes)}> kHostileMobRoutes = {{ {{\n"
        )
        lines.extend(
            f"    {{ {command_id}U, {json.dumps(route)} }},\n"
            for command_id, route in mob_routes
        )
        lines.append("} };\n")
    return "".join(lines)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", default=".")
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args(argv)
    root = Path(args.root).resolve()
    rows = read_rows(root / "sql")
    routes = read_routes(root, rows)
    metadata = read_metadata(root, rows)
    outputs = {
        root / f"src/map/{path}.generated.inc": render_owner(
            table, rows[table], routes, metadata
        )
        for table, (_, path, _, _) in OWNERS.items()
    }
    ids = {int(row["id"]) for records in rows.values() for row in records}
    records = json.loads(
        (root / "data/staticactor_class_paths.json").read_text(encoding="utf-8")
    )["records"]
    client_ids = sorted(
        {
            r["id"]
            for r in records
            if r["classPath"].startswith("/Command/")
            and 26000 <= r["id"] < 30096
            and r["id"] not in ids
            and not 29902 <= r["id"] <= 29918
        }
    )
    outputs[root / "src/map/command/client_command_ids.generated.inc"] = (
        "// GENERATED from data/staticactor_class_paths.json. Identity only.\n"
        f"constexpr std::array<std::uint16_t, {len(client_ids)}> kClientOnlyAcquirableCommandIds = {{ {{\n"
        + "".join(
            "    " + ", ".join(f"{n}U" for n in client_ids[i : i + 12]) + ",\n"
            for i in range(0, len(client_ids), 12)
        )
        + "} };\n"
    )
    return common.write_or_check(
        outputs, args.check, root, "python -m tools.codegen.build_action_definitions"
    )


if __name__ == "__main__":
    raise SystemExit(main())
