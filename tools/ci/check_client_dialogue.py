"""Check that delegated dialogue methods exist on their client classes.

A delegated event names a method of a client quest or default-talk class, and
the client has nothing to run for a name its class does not define. The class
method names are held in ``data/client_quest_methods.json``.

Zone ``DefaultActions.lua`` talk entries are checked against the one class each
entry delegates to. In every other script a literal method name must exist on
one of the classes that script names: its own quest class, a static actor
literal or a ``bahamut.defaultActor`` member. A literal ending in ``_`` is a
prefix of a composed name. Scripts that name no class are not checked.

``--refresh <registry.json>`` rebuilds the snapshot from a script registry in
the ``lua/registry.json`` format of xivl-client-scripts.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import re
import sys


ROOT = Path(__file__).resolve().parents[2]
SNAPSHOT = "data/client_quest_methods.json"
SKIPPED = ("scripts/enum/", "scripts/specs/", "scripts/tests/")

EVENT_PREFIX = re.compile(r"(?:processEvent|processTtr|defaultTalk)")
LITERAL = re.compile(r"""(['"])([A-Za-z_]\w*)\1""")
QUEST_NEW = re.compile(r"Quest:new\(\s*bahamut\.quest\.([\w.]+)")
DEFAULT_ACTOR = re.compile(r"bahamut\.defaultActor\.(\w+)")
ENUM_MEMBER = re.compile(r"^(\w+)\s*=\s*'(\w+)',")
TALK_KEY = r"""(?:\w+|\['[^']*'\]|\["[^"]*"\])"""
TALK_NAME = re.compile(rf"^{TALK_KEY}\s*=\s*'(\w+)',$")
TALK_TABLE = re.compile(
    rf"^{TALK_KEY}\s*=\s*\{{(?: actor = bahamut\.defaultActor\.(\w+),)?"
    r" eventName = '(\w+)'(?:, args = \{[^{}]*\})? \},$"
)


def load_classes(root: Path) -> dict[str, set[str]]:
    """Return each client class with its own and inherited method names."""
    rows = json.loads((root / SNAPSHOT).read_text(encoding="utf-8"))["classes"]

    def methods(name: str) -> set[str]:
        row = rows[name]
        found = set(row["methods"])
        for parent in row["inherits"]:
            found |= methods(parent)
        return found

    return {name: methods(name) for name in rows}


def default_actors(root: Path) -> dict[str, str]:
    text = (root / "scripts/enum/default_actor.lua").read_text(encoding="utf-8")
    return dict(
        match.groups()
        for line in text.splitlines()
        if (match := ENUM_MEMBER.match(line.strip()))
    )


def quest_classes(root: Path) -> dict[str, str]:
    """Return the client class of each ``bahamut.quest`` member path."""
    text = (root / "scripts/enum/quest.lua").read_text(encoding="utf-8")
    found: dict[str, str] = {}
    scope: list[str] = []
    for line in text.splitlines():
        stripped = line.strip()
        if match := re.match(r"^bahamut\.quest\.([\w.]+) =", stripped):
            scope = match.group(1).split(".")
        elif match := re.match(r"^(\w+) =$", stripped):
            scope.append(match.group(1))
        elif stripped.startswith("}") and scope:
            scope.pop()
        elif match := re.match(r"^(\w+) = \d+, -- actor_name=(\w+)", stripped):
            found[".".join([*scope, match.group(1)])] = match.group(2)
    return found


def code_lines(text: str) -> list[str]:
    return [line.split("--")[0] for line in text.splitlines()]


def check_default_actions(
    path: str,
    text: str,
    classes: dict[str, set[str]],
    actors: dict[str, str],
) -> list[str]:
    findings = []
    zone_actor = None
    in_talk = False
    for number, raw in enumerate(code_lines(text), start=1):
        line = raw.strip()
        if match := re.match(r"^actor = bahamut\.defaultActor\.(\w+),$", line):
            zone_actor = match.group(1)
        elif line == "talk =":
            in_talk = True
        elif not in_talk or line in ("", "{"):
            continue
        elif line.startswith("}"):
            in_talk = False
        else:
            actor, event = zone_actor, None
            if match := TALK_NAME.match(line):
                event = match.group(1)
            elif match := TALK_TABLE.match(line):
                actor = match.group(1) or zone_actor
                event = match.group(2)
            class_name = actors.get(actor or "")
            if event is None or class_name not in classes:
                findings.append(f"{path}:{number}: unreadable talk entry")
            elif event not in classes[class_name]:
                findings.append(f"{path}:{number}: {class_name} has no method {event}")
    return findings


def check_script(
    path: str,
    text: str,
    classes: dict[str, set[str]],
    actors: dict[str, str],
    quests: dict[str, str],
    known: set[str],
) -> list[str]:
    lines = code_lines(text)
    code = "\n".join(lines)
    named = {match.group(2) for match in LITERAL.finditer(code)} & classes.keys()
    named |= {actors.get(member) for member in DEFAULT_ACTOR.findall(code)}
    named |= {quests.get(member) for member in QUEST_NEW.findall(code)}
    named &= classes.keys()
    if not named:
        return []

    methods = set().union(*(classes[name] for name in named))
    findings = []
    for number, line in enumerate(lines, start=1):
        for match in LITERAL.finditer(line):
            name = match.group(2)
            if not (EVENT_PREFIX.match(name) or name in known):
                continue
            if name in methods or (
                name.endswith("_") and any(item.startswith(name) for item in methods)
            ):
                continue
            owners = ", ".join(sorted(named))
            findings.append(f"{path}:{number}: {owners} has no method {name}")
    return findings


def check(root: Path) -> list[str]:
    classes = load_classes(root)
    actors = default_actors(root)
    quests = quest_classes(root)
    # Inherited helpers share names with ordinary strings, so only methods a
    # default-talk or quest class declares itself mark a literal as a dialogue name.
    rows = json.loads((root / SNAPSHOT).read_text(encoding="utf-8"))["classes"]
    known = {
        method
        for row in rows.values()
        if row["inherits"] == ["ScenarioBaseClass"]
        for method in row["methods"]
    } - {"initText"}

    findings = []
    for source in sorted((root / "scripts").rglob("*.lua")):
        path = source.relative_to(root).as_posix()
        if path.startswith(SKIPPED):
            continue
        text = source.read_text(encoding="utf-8")
        if source.name == "DefaultActions.lua":
            findings += check_default_actions(path, text, classes, actors)
        else:
            findings += check_script(path, text, classes, actors, quests, known)
    return findings


def snapshot_from_registry(registry: dict) -> dict[str, dict]:
    """Return the method names and parents of every class under ``quest/``."""
    scripts = {
        path: entry
        for path, entry in registry["scripts"].items()
        if path.startswith("quest/") and entry["classes"]
    }
    rows: dict[str, dict] = {}
    for path, entry in scripts.items():
        name = entry["classes"][0]
        row = rows.setdefault(name, {"inherits": set(), "methods": set()})
        row["methods"].update(entry["methods"])
        for required in entry["requires"]:
            parent = scripts.get(required.lstrip("/").lower())
            if parent and parent["classes"][0] != name:
                row["inherits"].add(parent["classes"][0])
    return {
        name: {key: sorted(value) for key, value in row.items()}
        for name, row in sorted(rows.items())
    }


def render_snapshot(classes: dict[str, dict]) -> str:
    provenance = {
        "description": "Method names of the client quest and default-talk "
        "classes. Names only. Generated, not edited by hand.",
        "source": "client 1.23b (2012.09.19.0001) /Quest scripts, in the "
        "xivl-client-scripts:lua/registry.json format",
        "generator": "python -m tools.ci.check_client_dialogue --refresh",
        "evidence_class": "client_extraction",
    }
    rows = ",\n".join(
        f"    {json.dumps(name)}: {json.dumps(row)}" for name, row in classes.items()
    )
    header = json.dumps(provenance, indent=2).replace("\n", "\n  ")
    return f'{{\n  "_provenance": {header},\n  "classes": {{\n{rows}\n  }}\n}}\n'


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--refresh", type=Path, metavar="REGISTRY")
    args = parser.parse_args(argv)

    if args.refresh:
        registry = json.loads(args.refresh.read_text(encoding="utf-8"))
        (ROOT / SNAPSHOT).write_text(
            render_snapshot(snapshot_from_registry(registry)),
            encoding="utf-8",
            newline="\n",
        )
        return 0

    findings = check(ROOT)
    if findings:
        print("\n".join(findings), file=sys.stderr)
        return 1
    print("OK")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
