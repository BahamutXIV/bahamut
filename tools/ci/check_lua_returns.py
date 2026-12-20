#!/usr/bin/env python3
"""Enforce the return-a-table convention in converted script families.

Dispatch-loaded script files in converted families must end with
`return <table>`: the loader caches the returned table, and a file that
drops its trailing return silently caches an empty environment instead -
the dispatch then swallows every hook as optional-missing and the content
just never fires, with no error anywhere. This gate check makes that
failure mode loud at build time instead.

The rule is deliberately strict: the last effective (non-blank,
non-comment) line of each file must be `return <identifier>`. Files that
end in anything else - including a trailing long comment after the
return - fail and should be reordered so the return is last.

Exit code 0 when clean, 1 when any offender is found.
"""

import os
import re
import sys

# Families converted to the return-a-table convention. Extend this list
# as each family migrates.
CONVERTED_FAMILIES = [
    "actions",
    "effects",
    "commands",
    "actor_templates",
]

# zones/ converts by file kind, not whole-directory: Zone.lua plus the
# Dispatch-cached zone and instance scripts must return their tables.
ZONE_ENFORCED_SUBDIRS = [
    "mobs",
    "npcs",
]

# npcs/ files that deliberately return nothing: one empty placeholder.
# Anything else under npcs/ must return its entity table.
NPC_EXEMPT_FILES = {
    "zones/Limsa_Lominsa/npcs/Limsa_Aetheryte.lua",
}

RETURN_PATTERN = re.compile(r"^\s*return\s+[A-Za-z_][A-Za-z0-9_]*\s*;?\s*$")


def LastEffectiveLine(text: str) -> str:
    for line in reversed(text.splitlines()):
        stripped = line.strip()
        if not stripped or stripped.startswith("--"):
            continue
        return stripped
    return ""


def CheckFile(scripts_root: str, path: str) -> str | None:
    relative = os.path.relpath(path, scripts_root).replace(os.sep, "/")
    if relative in NPC_EXEMPT_FILES:
        return None
    with open(path, "r", encoding="utf-8", errors="replace") as handle:
        text = handle.read()
    if RETURN_PATTERN.match(LastEffectiveLine(text)):
        return None
    return relative


def CheckTree(scripts_root: str, tree_dir: str) -> list[str]:
    offenders: list[str] = []
    for dirpath, _dirnames, filenames in os.walk(tree_dir):
        for filename in sorted(filenames):
            if not filename.endswith(".lua"):
                continue
            offender = CheckFile(scripts_root, os.path.join(dirpath, filename))
            if offender is not None:
                offenders.append(offender)
    return offenders


def CheckFamily(scripts_root: str, family: str) -> list[str]:
    family_dir = os.path.join(scripts_root, family)
    if not os.path.isdir(family_dir):
        return []
    return CheckTree(scripts_root, family_dir)


def CheckZones(scripts_root: str) -> list[str]:
    offenders: list[str] = []
    zones_dir = os.path.join(scripts_root, "zones")
    if not os.path.isdir(zones_dir):
        return offenders

    for zone in sorted(os.listdir(zones_dir)):
        zone_dir = os.path.join(zones_dir, zone)
        if not os.path.isdir(zone_dir):
            continue
        zone_script = os.path.join(zone_dir, "Zone.lua")
        if os.path.isfile(zone_script):
            offender = CheckFile(scripts_root, zone_script)
            if offender is not None:
                offenders.append(offender)
        for subdir in ZONE_ENFORCED_SUBDIRS:
            offenders.extend(CheckTree(scripts_root, os.path.join(zone_dir, subdir)))
    return offenders


def CheckInstances(scripts_root: str) -> list[str]:
    instances_dir = os.path.join(scripts_root, "instances")
    if not os.path.isdir(instances_dir):
        return []
    return CheckTree(scripts_root, instances_dir)


def main() -> int:
    scripts_root = sys.argv[1] if len(sys.argv) > 1 else "scripts"
    offenders: list[str] = []
    for family in CONVERTED_FAMILIES:
        offenders.extend(CheckFamily(scripts_root, family))
    offenders.extend(CheckZones(scripts_root))
    offenders.extend(CheckInstances(scripts_root))

    if offenders:
        for offender in offenders:
            print(f"{offender}: last effective line is not 'return <table>'")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
