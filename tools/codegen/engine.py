"""Schema-driven family generation for tools.codegen.

A family is a pin manifest under data/enums/ whose ``meta.targets`` names the
products rendered from it. Each run loads and validates every selected family
against the JSON Schema its yaml-language-server modeline declares, normalizes
the pinned members, renders every target through Jinja2 with StrictUndefined,
and only then compares or writes. Names always come from the pins; nothing
here derives an identifier.

A seed family is a descriptor under data/codegen/ that reads one record file
from every data/zones/<dir> and renders its tables the same way.
"""

from __future__ import annotations

import json
import re
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

import jinja2
import jsonschema
import yaml

from . import cpp_enum
from .build_bnpc_class_table import read_actorclass_ids
from .enum_pins import EnumPinError, load_pins, normalize_pins, pin_is_auto_named
from .zone_data import ZONES_DIR, ZoneDataError, load_zone_files

CODEGEN_DIR = Path(__file__).resolve().parent
TEMPLATE_DIR = CODEGEN_DIR / "templates"
FAMILY_GLOB = "data/enums/*.yaml"
SEED_GLOB = "data/codegen/*.yaml"

_SCHEMA_MODELINE = re.compile(r"^# yaml-language-server: \$schema=(\S+)$", re.M)

_LUA_MEMBER_NAME = re.compile(r"[A-Z][A-Z0-9_]*")

_UNDERLYING_LIMITS = {
    "std::uint16_t": 0xFFFF,
    "std::uint32_t": 0xFFFFFFFF,
}


def _unique_keys_loader(base: type) -> type:
    """Return a loader that rejects duplicate mapping keys instead of
    letting the later one replace a declaration."""

    class UniqueKeyLoader(base):
        def construct_mapping(self, node, deep=False):
            seen = set()
            for key_node, _ in node.value:
                key = self.construct_object(key_node, deep=deep)
                if key in seen:
                    raise CodegenError(f"duplicate key {key!r} {node.start_mark}")
                seen.add(key)
            return super().construct_mapping(node, deep=deep)

    return UniqueKeyLoader


# Discovery reads every manifest, including the large catalogs; the C parser
# keeps that cheap.
_LOADER = _unique_keys_loader(getattr(yaml, "CSafeLoader", yaml.SafeLoader))

_CPP_NUMBER = r"0[xX][0-9A-Fa-f]+|\d+"
_CPP_COMMENT = re.compile(r"//[^\n]*|/\*.*?\*/", re.S)
_CPP_ENUMERATOR = re.compile(rf"(\w+)\s*=\s*({_CPP_NUMBER})[uU]?")

# Lua literal spellings the committed enums already use.
_LUA_VALUE_FORMATS = {
    "decimal": "{:d}",
    "hex": "0x{:X}",
    "hex8": "0x{:08X}",
}


class CodegenError(ValueError):
    """Raised when a family's source, schema, or targets are inconsistent."""


@dataclass(frozen=True)
class Member:
    name: str
    value: int | str
    # Extra fields keyed by member, in the order the first member declares.
    record: dict[str, int | str] = field(default_factory=dict)
    comment: str | None = None


@dataclass(frozen=True)
class LuaTable:
    """One public Lua table: its members, then the members without a C++ name."""

    name: str
    comment: str | None
    value_format: str
    members: tuple[Member, ...]
    lua_only: tuple[Member, ...] = ()

    @property
    def comment_lines(self) -> list[str]:
        return self.comment.splitlines() if self.comment else []


@dataclass(frozen=True)
class FieldEntry:
    key: str
    value: Any
    comment: str | None = None


@dataclass(frozen=True)
class Field:
    """A further field of the primary table: one value, or a keyed table."""

    path: str
    value: Any = None
    entries: tuple[FieldEntry, ...] = ()
    comment: str | None = None


@dataclass(frozen=True)
class Family:
    name: str
    source: Path
    schema: Path
    meta: dict[str, Any]
    members: tuple[Member, ...]
    lua_only: tuple[Member, ...] = ()
    fields: tuple[Field, ...] = ()
    tables: tuple[LuaTable, ...] = ()
    rows: tuple[dict[str, Any], ...] = ()
    rows_path: Path | None = None
    # Other manifests whose pins fill this family's tables.
    inputs: tuple[Path, ...] = ()

    def source_path(self, root: Path) -> str:
        return self.source.relative_to(root).as_posix()

    def rows_file(self, root: Path) -> str:
        return self.rows_path.relative_to(root).as_posix() if self.rows_path else ""

    def origin(self, root: Path) -> str:
        """The file the generated numbers come from."""

        native = self.meta.get("native")
        if native:
            return native["header"]
        return self.rows_file(root) or self.source_path(root)

    def path_tables(self) -> tuple[LuaTable, ...]:
        """Members grouped by the first segment of their path, each sorted by value."""

        groups: dict[str, list[Member]] = {}
        for member in self.members:
            head, _, leaf = member.name.partition(".")
            groups.setdefault(head, []).append(
                Member(leaf, member.value, comment=member.comment)
            )
        return tuple(
            LuaTable(head, None, "decimal", tuple(sorted(rows, key=lambda m: m.value)))
            for head, rows in groups.items()
        )

    def lua_table(self) -> LuaTable:
        lua = self.meta["lua"]
        return LuaTable(
            lua["table"],
            lua.get("comment"),
            lua.get("value_format", "decimal"),
            self.members,
            self.lua_only,
        )


@dataclass(frozen=True)
class Rendered:
    family: Family | SeedFamily
    target: dict[str, Any]
    content: str


def _template_environment() -> jinja2.Environment:
    environment = jinja2.Environment(
        loader=jinja2.FileSystemLoader(TEMPLATE_DIR),
        undefined=jinja2.StrictUndefined,
        autoescape=False,
        keep_trailing_newline=True,
        trim_blocks=True,
        lstrip_blocks=True,
    )
    environment.filters["lua_value"] = _lua_value
    environment.filters["cpp_member"] = cpp_enum.cpp_member_name
    environment.filters["lua_literal"] = _lua_literal
    environment.filters["cpp_literal"] = _cpp_literal
    return environment


def _lua_value(value: int | str, style: str) -> str:
    if isinstance(value, str):
        return _lua_literal(value)
    return _LUA_VALUE_FORMATS[style].format(value)


def _lua_literal(value: int | str | dict[str, int | str]) -> str:
    if isinstance(value, dict):
        pairs = ", ".join(
            f"{key} = {_lua_literal(item)}" for key, item in value.items()
        )
        return "{ " + pairs + " }"
    if isinstance(value, int):
        return str(value)
    return "'" + value.replace("\\", "\\\\").replace("'", "\\'") + "'"


def _cpp_literal(value: int | str) -> str:
    if isinstance(value, int):
        return f"{value}U"
    return '"' + value.replace("\\", "\\\\").replace('"', '\\"') + '"'


def _declared_schema(source: Path, text: str) -> Path:
    match = _SCHEMA_MODELINE.search(text)
    if match is None:
        raise CodegenError(f"{source}: no yaml-language-server $schema modeline")
    return (source.parent / match.group(1)).resolve()


def _validate(
    source: Path, schema_path: Path, data: Any, *, meta_only: bool = False
) -> None:
    schema = json.loads(schema_path.read_text(encoding="utf-8"))
    if meta_only:
        schema = {
            **schema["properties"]["meta"],
            "$schema": schema["$schema"],
            "$defs": schema["$defs"],
        }
    validator = jsonschema.Draft202012Validator(schema)
    errors = sorted(validator.iter_errors(data), key=lambda error: error.json_path)
    if errors:
        details = "; ".join(f"{error.json_path}: {error.message}" for error in errors)
        raise CodegenError(f"{source}: schema {schema_path.name}: {details}")


def _validate_lua_table(label: str, table: LuaTable) -> None:
    """Reject member names and values the Lua spelling cannot carry."""

    members = table.members + table.lua_only
    for member in members:
        if not _LUA_MEMBER_NAME.fullmatch(str(member.name)):
            raise CodegenError(f"{label}: {member.name!r} is not a Lua member name")
    if table.value_format != "decimal" and any(
        type(member.value) is not int or member.value < 0 for member in members
    ):
        raise CodegenError(f"{label}: hex value_format needs numbers >= 0")


def _validate_targets(family: Family) -> None:
    """Reject target shapes the shared templates cannot render correctly."""

    lua = [t for t in family.meta["targets"] if t["template"] == "enum.lua.j2"]
    native = [t for t in family.meta["targets"] if "header" in t]
    if lua:
        _validate_lua_table(family.name, family.lua_table())
    if not native:
        return
    # CMake names the header after the family, so allow exactly that one.
    if [target["header"] for target in native] != [f"{family.name}.h"]:
        raise CodegenError(
            f"{family.name}: declare one C++ target with header {family.name}.h"
        )
    seen: dict[str, str] = {}
    underlying = native[0].get("underlying", "std::uint32_t")
    for member in family.members:
        if not 0 <= member.value <= _UNDERLYING_LIMITS[underlying]:
            raise CodegenError(
                f"{family.name}: {member.name} value {member.value} "
                f"does not fit {underlying}"
            )
        try:
            cpp_name = cpp_enum.cpp_member_name(member.name)
        except ValueError as exc:
            raise CodegenError(f"{family.name}: {exc}") from exc
        if cpp_name in seen:
            raise CodegenError(
                f"{family.name}: {member.name} and {seen[cpp_name]} "
                f"share C++ member {cpp_name}"
            )
        seen[cpp_name] = member.name


def _validate_records(family: Family) -> None:
    """Require the same record keys on every member once any member has one."""

    if not any(member.record for member in family.members):
        return
    first = family.members[0]
    keys = set(first.record)
    for member in family.members:
        if set(member.record) != keys or not member.record:
            raise CodegenError(
                f"{family.name}: {member.name} record keys "
                f"{sorted(member.record)} differ from {first.name} {sorted(keys)}"
            )


def _load_yaml(source: Path, text: str) -> Any:
    try:
        return yaml.load(text, Loader=_LOADER)
    except CodegenError as exc:
        raise CodegenError(f"{source}: {exc}") from exc


def _read_native(root: Path, label: str, native: dict[str, Any]) -> dict[str, int]:
    """Read the numeric constants or enumerators a native header defines."""

    try:
        text = (root / native["header"]).read_text(encoding="utf-8")
    except OSError as exc:
        raise CodegenError(f"{label}: {exc}") from exc
    text = _CPP_COMMENT.sub("", text)
    if "constants" in native:
        found = []
        for name, value in re.findall(
            rf"\b{re.escape(native['constants'])}(\w+)\s*=(?!=)\s*([^;]+);", text
        ):
            match = re.fullmatch(rf"({_CPP_NUMBER})[uU]?", value.strip())
            if match is None:
                raise CodegenError(
                    f"{label}: {native['constants']}{name} has no literal value"
                )
            found.append((name, match.group(1)))
    else:
        body = re.search(
            rf"\benum\s+class\s+{native['enum']}\b[^{{;]*\{{([^}}]*)\}}", text
        )
        if body is None:
            raise CodegenError(
                f"{label}: enum class {native['enum']} not found in {native['header']}"
            )
        found = []
        for item in (part.strip() for part in body.group(1).split(",")):
            if not item:
                continue
            match = _CPP_ENUMERATOR.fullmatch(item)
            if match is None:
                raise CodegenError(
                    f"{label}: {native['enum']} enumerator {item!r} has no literal value"
                )
            found.append(match.groups())
    values: dict[str, int] = {}
    for name, number in found:
        if name in values:
            raise CodegenError(f"{label}: {native['header']} defines {name} twice")
        values[name] = int(number, 16 if number[:2] in ("0x", "0X") else 10)
    return values


def _bind_native(
    root: Path, label: str, native: dict[str, Any], entries: dict[str, str]
) -> list[tuple[str, int]]:
    """Resolve Lua keys to the numbers C++ gives their bound names."""

    found = _read_native(root, label, native)
    bound = set(entries.values())
    skipped = set(native.get("not_mirrored", ()))
    problems = [
        (f"{native['header']} does not define", sorted(bound - set(found))),
        ("not bound or listed in not_mirrored", sorted(set(found) - bound - skipped)),
    ]
    details = "; ".join(
        f"{what}: {', '.join(names)}" for what, names in problems if names
    )
    if details:
        raise CodegenError(f"{label}: native names {details}")
    return [(key, found[name]) for key, name in entries.items()]


def _table_pairs(
    root: Path,
    label: str,
    lua: dict[str, Any],
    native: dict[str, Any] | None,
    entries: dict[str, Any],
) -> list[tuple[str, int | str]]:
    """Resolve one table's entries to (name, value) pairs."""

    if native:
        return _bind_native(root, label, native, entries)
    kind = str if lua.get("strings") else int
    for name, value in entries.items():
        if type(value) is not kind:
            raise CodegenError(f"{label}: {name} needs a {kind.__name__} value")
    return list(entries.items())


def _ordered(
    pairs: list[tuple[str, int | str]], lua: dict[str, Any]
) -> list[tuple[str, int | str]]:
    if lua.get("order") == "declared":
        return pairs
    return sorted(pairs, key=lambda item: item[1])


def _check_distinct(
    label: str,
    values: list[tuple[str, int | str]],
    lua_only: list[tuple[str, int | str]],
    *,
    duplicates: bool,
) -> None:
    repeated = {name for name, _ in values} & {name for name, _ in lua_only}
    if repeated:
        raise CodegenError(f"{label}: lua_only repeats {', '.join(sorted(repeated))}")
    if duplicates:
        return
    seen: dict[int | str, str] = {}
    for name, value in values + lua_only:
        if value in seen:
            raise CodegenError(f"{label}: {name} and {seen[value]} share value {value}")
        seen[value] = name


def _lower_camel(text: str) -> str:
    """Spell QUEST_NAME as questName, the form pin paths use for a group."""

    head, *rest = text.split("_")
    return head.lower() + "".join(part.title() for part in rest)


def _flatten_nest(
    label: str, name: str, nest: str, items: list[Any]
) -> list[dict[str, Any]]:
    """Join each item's other fields onto the rows of its ``nest`` list."""

    flat: list[dict[str, Any]] = []
    for item in items:
        if not isinstance(item, dict):
            raise CodegenError(f"{label}: {name} items must be objects")
        inner = item.get(nest)
        if (
            not isinstance(inner, list)
            or not inner
            or not all(isinstance(row, dict) for row in inner)
        ):
            raise CodegenError(
                f"{label}: {name} {nest} must be a non-empty list of objects"
            )
        outer = {k: v for k, v in item.items() if k != nest}
        if not all(isinstance(v, str) and v for v in outer.values()):
            raise CodegenError(f"{label}: {name} item fields must be non-empty strings")
        if any(k in row for row in inner for k in outer):
            raise CodegenError(f"{label}: {name} rows repeat an item field")
        flat.extend({**outer, **row} for row in inner)
    return flat


def _load_rows(
    root: Path, label: str, spec: dict[str, Any]
) -> tuple[Path, tuple[dict[str, Any], ...]]:
    """Read a rows file: its path and its rows sorted by id."""

    name = spec["file"]
    by_name = spec.get("match", "name") == "name"
    path = root / name
    try:
        data = yaml.load(path.read_bytes().decode("utf-8"), Loader=_LOADER)
    except (OSError, ValueError, yaml.YAMLError, CodegenError) as exc:
        raise CodegenError(f"{label}: {name}: {exc}") from exc
    items = data.get(spec.get("list", "entries")) if isinstance(data, dict) else None
    nest = spec.get("nest")
    if nest and isinstance(items, list):
        items = _flatten_nest(label, name, nest, items)
    allowed = (int,) if by_name else (int, str)
    if not isinstance(items, list) or not all(
        isinstance(row, dict)
        and type(row.get("id")) is int
        and (not by_name or isinstance(row.get("name"), str))
        and all(type(v) in allowed for k, v in row.items() if k != "name")
        for row in items
    ):
        raise CodegenError(
            f"{label}: {name} needs a list of objects with an int id"
            + (" and a str name" if by_name else "")
            + (" and int fields" if by_name else " and int or str fields")
        )
    group = spec.get("group")
    if group:
        if not all(isinstance(row.get(group), str) and row[group] for row in items):
            raise CodegenError(f"{label}: {name} needs a non-empty str {group} per row")
        items = [{**row, "group": _lower_camel(row[group])} for row in items]
    if by_name:
        counts = Counter(row["name"] for row in items)
        repeated = sorted(n for n, count in counts.items() if count > 1)
    else:
        counts = Counter((row.get("group"), row["id"]) for row in items)
        repeated = sorted(f"id {k[1]}" for k, count in counts.items() if count > 1)
    if repeated:
        raise CodegenError(f"{label}: {name} repeats {', '.join(map(str, repeated))}")
    return path, tuple(sorted(items, key=lambda row: row["id"]))


def _pin_group(name: str, grouped: bool) -> str | None:
    return name.partition(".")[0] if grouped else None


def _check_row_ids(
    label: str,
    rows: tuple[dict[str, Any], ...],
    grouped: bool,
    pairs: list[tuple[str, int | str]],
) -> None:
    """Require the pins to carry every row id (per group), once each."""

    pinned = Counter((_pin_group(name, grouped), value) for name, value in pairs)
    wanted = {(row.get("group"), row["id"]) for row in rows}

    def show(keys: Any) -> list[str]:
        return sorted(f"{g}.{i}" if g else str(i) for g, i in keys)

    problems = [
        ("rows without a pin", show(wanted - set(pinned))),
        ("pins without a row", show(set(pinned) - wanted)),
        ("ids pinned twice", show(k for k, count in pinned.items() if count > 1)),
    ]
    details = "; ".join(
        f"{what}: {', '.join(names)}" for what, names in problems if names
    )
    if details:
        raise CodegenError(f"{label}: pins disagree with rows ({details})")


_PREVIEW_LENGTH = 60


def _preview(text: str) -> str:
    text = text.replace('"', "'")
    if len(text) <= _PREVIEW_LENGTH:
        return text
    return text[: _PREVIEW_LENGTH - 3].rsplit(" ", 1)[0] + "..."


def _row_comments(
    label: str,
    spec: dict[str, Any],
    rows: tuple[dict[str, Any], ...],
    pairs: list[tuple[str, int | str]],
) -> dict[str, str]:
    """Trailing member comments taken from each member's row, by id."""

    field, form = spec["comment"]["field"], spec["comment"]["form"]
    grouped = "group" in spec
    by_key = {(row.get("group"), row["id"]): row for row in rows}
    comments: dict[str, str] = {}
    for name, value in pairs:
        text = by_key[_pin_group(name, grouped), value].get(field)
        if not isinstance(text, str):
            raise CodegenError(f"{label}: {name} row needs a str {field}")
        if form == "preview" or not pin_is_auto_named(name, value, text):
            comments[name] = f'"{_preview(text)}"'
    return comments


def _check_rows(
    label: str,
    rows: tuple[dict[str, Any], ...],
    value_key: str,
    pairs: list[tuple[str, int | str]],
) -> None:
    """Require the pins to name every row and carry its value, nothing else."""

    pinned = dict(pairs)
    wanted = {row["name"]: row.get(value_key) for row in rows}
    if pinned == wanted:
        return
    problems = [
        ("rows without a pin", sorted(set(wanted) - set(pinned))),
        ("pins without a row", sorted(set(pinned) - set(wanted))),
        (
            f"pinned value differs from row {value_key}",
            sorted(n for n in wanted if n in pinned and pinned[n] != wanted[n]),
        ),
    ]
    details = "; ".join(
        f"{what}: {', '.join(names)}" for what, names in problems if names
    )
    raise CodegenError(f"{label}: pins disagree with rows ({details})")


def _manifest_values(root: Path, label: str, name: str) -> tuple[Path, dict[str, int]]:
    """Read the pins of another manifest, as ``tables[].from`` names it."""

    source = root / FAMILY_GLOB.replace("*", name)
    if not source.is_file():
        raise CodegenError(f"{label}: from {name!r} names no manifest")
    data, schema = _read_manifest(source)
    _validate(source, schema, data)
    try:
        pins = normalize_pins(data)
    except EnumPinError as exc:
        raise CodegenError(f"{source}: {exc}") from exc
    return source, {pin.name: pin.value for pin in pins.values()}


def _read_manifest(source: Path) -> tuple[dict[str, Any], Path]:
    text = source.read_text(encoding="utf-8")
    data = _load_yaml(source, text)
    if not isinstance(data, dict):
        raise CodegenError(f"{source}: expected a mapping")
    if "targets" in data:
        raise CodegenError(f"{source}: targets belongs under meta")
    schema = _declared_schema(source, text)
    # Every manifest's meta is checked so a misspelled targets key fails
    # instead of silently dropping the family from generation.
    _validate(source, schema, data.get("meta"), meta_only=True)
    return data, schema


def _build_fields(
    label: str, table: str, names: set[str], specs: list[dict[str, Any]]
) -> tuple[Field, ...]:
    fields: list[Field] = []
    for spec in specs:
        if any(field.path == f"{table}.{spec['path']}" for field in fields):
            raise CodegenError(f"{label}: field {spec['path']} appears twice")
        entries: list[FieldEntry] = []
        for entry in spec.get("entries", ()):
            key = entry["key"]
            if isinstance(key, str) and key not in names:
                raise CodegenError(
                    f"{label}: field {spec['path']} key {key} is no member"
                )
            text = f"[{table}.{key}]" if isinstance(key, str) else f"[{key}]"
            if any(prior.key == text for prior in entries):
                raise CodegenError(f"{label}: field {spec['path']} repeats key {key}")
            entries.append(FieldEntry(text, entry["value"], entry.get("comment")))
        fields.append(
            Field(
                f"{table}.{spec['path']}",
                spec.get("value"),
                tuple(entries),
                spec.get("comment"),
            )
        )
    return tuple(fields)


def _build_family(
    source: Path, root: Path, data: dict[str, Any], schema: Path
) -> Family:
    meta = data["meta"]
    _validate(source, schema, data)
    label = source.stem
    lua = meta["lua"]
    entries = data.get("values", {})
    records: dict[str, dict[str, int | str]] = {}
    if "native" in meta or lua.get("strings") or lua.get("duplicates") or not entries:
        values = _table_pairs(root, label, lua, meta.get("native"), entries)
    else:
        try:
            pins = normalize_pins(data)
        except EnumPinError as exc:
            raise CodegenError(f"{source}: {exc}") from exc
        values = [(name, pin.value) for name, pin in pins.items()]
        records = {
            name: dict(entry.get("record", {}))
            for name, entry in entries.items()
            if isinstance(entry, dict)
        }
    lua_only = _table_pairs(root, label, lua, None, data.get("lua_only", {}))
    _check_distinct(label, values, lua_only, duplicates=bool(lua.get("duplicates")))
    rows_path, rows = None, ()
    row_comments: dict[str, str] = {}
    if "rows" in meta:
        spec = meta["rows"]
        spec = {"file": spec} if isinstance(spec, str) else spec
        rows_path, rows = _load_rows(root, label, spec)
        if spec.get("match", "name") == "id":
            _check_row_ids(label, rows, "group" in spec, values)
        else:
            _check_rows(label, rows, "id", values)
        if "comment" in spec:
            row_comments = _row_comments(label, spec, rows, values)
    if meta.get("validate_actor_class"):
        try:
            known = read_actorclass_ids(root / "sql" / "actor_class.sql")
        except (OSError, ValueError) as exc:
            raise CodegenError(f"{label}: {exc}") from exc
        unknown = sorted({value for _, value in values + lua_only} - known)
        if unknown:
            raise CodegenError(
                f"{label}: values not in sql/actor_class.sql: "
                + ", ".join(map(str, unknown))
            )
    comments = data.get("comments", {})
    comments = {**comments, **row_comments}
    ordered = _ordered(values, lua)
    # Every row renders its fields in the first row's order; the key sets are
    # compared before that order is imposed.
    first = records.get(ordered[0][0], {}) if ordered else {}
    members = tuple(
        Member(
            name,
            value,
            {key: records[name][key] for key in first}
            if set(records.get(name, {})) == set(first)
            else records.get(name, {}),
            comments.get(name),
        )
        for name, value in ordered
    )
    lua_only_members = tuple(
        Member(name, value, comment=comments.get(name))
        for name, value in _ordered(lua_only, lua)
    )
    tables = []
    inputs = []
    for spec in data.get("tables", ()):
        table_lua = spec["lua"]
        table_label = f"{label}: {table_lua['table']}"
        table_values = spec.get("values", {})
        if "from" in spec:
            other, table_values = _manifest_values(root, table_label, spec["from"])
            inputs.append(other)
        pairs = _table_pairs(
            root, table_label, table_lua, spec.get("native"), table_values
        )
        if "row_value" in spec:
            if "rows" not in meta:
                raise CodegenError(f"{table_label}: row_value needs meta.rows")
            _check_rows(table_label, rows, spec["row_value"], pairs)
        table_only = _table_pairs(
            root, table_label, table_lua, None, spec.get("lua_only", {})
        )
        _check_distinct(
            table_label,
            pairs,
            table_only,
            duplicates=bool(table_lua.get("duplicates")),
        )
        tables.append(
            LuaTable(
                table_lua["table"],
                table_lua.get("comment"),
                table_lua.get("value_format", "decimal"),
                tuple(
                    Member(name, value, comment=comments.get(name))
                    for name, value in _ordered(pairs, table_lua)
                ),
                tuple(
                    Member(name, value, comment=comments.get(name))
                    for name, value in _ordered(table_only, table_lua)
                ),
            )
        )
        _validate_lua_table(table_label, tables[-1])
    names = [lua["table"]] + [t.name for t in tables]
    repeated = {name for name in names if name and names.count(name) > 1}
    if repeated:
        raise CodegenError(
            f"{label}: table {', '.join(sorted(repeated))} appears twice"
        )
    counts = Counter(
        member.name
        for group in (
            members + lua_only_members,
            *(t.members + t.lua_only for t in tables),
        )
        for member in group
    )
    unmatched = sorted(name for name in comments if counts[name] != 1)
    if unmatched:
        raise CodegenError(
            f"{label}: comments must name exactly one member: {', '.join(unmatched)}"
        )
    fields = _build_fields(
        label,
        lua["table"],
        {member.name for member in members + lua_only_members},
        data.get("fields", []),
    )
    family = Family(
        label,
        source,
        schema,
        meta,
        members,
        lua_only_members,
        fields,
        tuple(tables),
        rows,
        rows_path,
        tuple(inputs),
    )
    _validate_records(family)
    if "targets" in meta:
        _validate_targets(family)
    return family


def load_family(source: Path, root: Path) -> Family | None:
    """Load one manifest, or return None when it declares no targets."""

    data, schema = _read_manifest(source)
    if "targets" not in data["meta"]:
        return None
    return _build_family(source, root, data, schema)


def render_extra_tables(root: Path, manifest_path: Path) -> str:
    """Render only a manifest's ``tables``, for a generator that appends them."""

    data, schema = _read_manifest(manifest_path)
    family = _build_family(manifest_path, root, data, schema)
    template = _template_environment().get_template("lua_tables.j2")
    try:
        return template.module.tables(family.tables)
    except jinja2.TemplateError as exc:
        raise CodegenError(f"{family.name}: lua_tables.j2: {exc}") from exc


@dataclass(frozen=True)
class SeedColumn:
    name: str
    kind: str
    path: tuple[str, ...]
    owner: bool = False


@dataclass(frozen=True)
class SeedRow:
    """One record: raw values and SQL text by column name, in column order."""

    comment_lines: tuple[str, ...]
    raw: dict[str, Any]
    values: dict[str, str]
    # The values of every column except a label, for an INSERT.
    sql_values: tuple[str, ...]


@dataclass(frozen=True)
class SeedFamily:
    name: str
    source: Path
    schema: Path
    meta: dict[str, Any]
    source_glob: str
    rows: tuple[SeedRow, ...]
    constants: tuple[str, ...] = ()


_KIND_WORDS = {"label": "printable ASCII str"}


def _is_int(value: object) -> bool:
    return isinstance(value, int) and not isinstance(value, bool)


def _kind_accepts(kind: str, value: object) -> bool:
    if kind == "int":
        return _is_int(value)
    if kind in ("float", "float_or_null"):
        number = _is_int(value) or isinstance(value, float)
        return number or (kind == "float_or_null" and value is None)
    if kind == "str_or_null" and value is None:
        return True
    if kind == "label":
        return isinstance(value, str) and value.isascii() and value.isprintable()
    return isinstance(value, str)


def sql_string(value: str | None) -> str:
    if value is None:
        return "NULL"
    return "'" + value.replace("'", "''") + "'"


def _seed_text(kind: str, value: Any) -> str:
    if value is None:
        return "NULL"
    if kind in ("float", "float_or_null"):
        return f"{float(value):.3f}"
    if kind in ("str", "str_or_null"):
        return sql_string(value)
    return value if kind == "label" else str(value)


def _seed_columns(specs: list[dict[str, Any]]) -> tuple[SeedColumn, ...]:
    return tuple(
        SeedColumn(
            spec["name"],
            spec.get("kind", "int"),
            tuple(spec.get("path", spec["name"]).split(".")),
            bool(spec.get("owner")),
        )
        for spec in specs
    )


def _seed_zone_names(root: Path, manifest: str) -> dict[int, str]:
    try:
        pins = load_pins(root / manifest)
    except EnumPinError as exc:
        raise CodegenError(f"{root / manifest}: {exc}") from exc
    return {pin.value: pin.name for pin in pins.values()}


def _seed_record(
    path: Path,
    label: str,
    item: Any,
    columns: tuple[SeedColumn, ...],
    *,
    comment: bool,
) -> tuple[dict[str, Any], str | None]:
    """Check one mapping against the columns and return its values by name."""

    where = f"{path}: {label}" if label else f"{path}:"
    if not isinstance(item, dict):
        raise CodegenError(f"{where} must be a mapping")
    leaves = [column for column in columns if not column.owner]
    heads = list(dict.fromkeys(column.path[0] for column in leaves))
    extra = set(item) - set(heads) - ({"comment"} if comment else set())
    missing = set(heads) - set(item)
    if extra or missing:
        raise CodegenError(
            f"{where} keys must be exactly {', '.join(heads)}"
            + (" (optional comment)" if comment else "")
            + f"; extra {sorted(extra)}, missing {sorted(missing)}"
        )
    for head in heads:
        leaf_keys = [c.path[1] for c in leaves if c.path[0] == head and len(c.path) > 1]
        if leaf_keys and (
            not isinstance(item[head], dict) or set(item[head]) != set(leaf_keys)
        ):
            raise CodegenError(
                f"{where} {head} keys must be exactly {', '.join(leaf_keys)}"
            )
    values: dict[str, Any] = {}
    for column in leaves:
        value = item[column.path[0]]
        if len(column.path) > 1:
            value = value[column.path[1]]
        if not _kind_accepts(column.kind, value):
            raise CodegenError(
                f"{where} {column.name} must be {_KIND_WORDS.get(column.kind, column.kind)}"
            )
        values[column.name] = value
    text = item.get("comment")
    if text is not None and not isinstance(text, str):
        raise CodegenError(f"{where} comment must be a string")
    return values, text


def _comment_lines(text: str | None) -> tuple[str, ...]:
    if text is None:
        return ()
    return tuple(
        f"-- {line}" if line else "--" for line in text.rstrip("\n").split("\n")
    )


def _read_seed_records(
    root: Path, spec: dict[str, Any], columns: tuple[SeedColumn, ...]
) -> list[tuple[int, Path, dict[str, Any], str | None]]:
    """Every record as (owner zone id, file, values, comment), sorted by id."""

    key = spec.get("list")
    records: list[tuple[int, Path, dict[str, Any], str | None]] = []
    seen: dict[int, Path] = {}
    for zone_id, path, document in load_zone_files(root, spec["file"]):
        if key is None:
            items = [(document, "")]
        else:
            if not isinstance(document, dict) or set(document) != {key}:
                raise CodegenError(f"{path}: top level must be a single `{key}` list")
            if not isinstance(document[key], list) or not document[key]:
                raise CodegenError(f"{path}: `{key}` must be a non-empty list")
            items = [(item, f"{key}[{i}]") for i, item in enumerate(document[key])]
        for item, label in items:
            values, text = _seed_record(
                path, label, item, columns, comment=key is not None
            )
            if values["id"] in seen:
                raise CodegenError(
                    f"{path}: duplicate id {values['id']} (also {seen[values['id']]})"
                )
            seen[values["id"]] = path
            records.append((zone_id, path, values, text))
    records.sort(key=lambda record: record[2]["id"])
    return records


def _build_seed(
    source: Path, root: Path, data: dict[str, Any], schema: Path
) -> SeedFamily:
    meta = data["meta"]
    spec = meta["seed"]
    name = source.stem
    columns = _seed_columns(spec["columns"])
    constants_spec = spec.get("constants")
    records = _read_seed_records(root, spec, columns)
    names = _seed_zone_names(root, constants_spec["manifest"]) if constants_spec else {}
    rows: list[SeedRow] = []
    used: set[int] = set()
    for zone_id, path, values, text in records:
        raw = dict(values)
        texts = {}
        for column in columns:
            if column.owner:
                raw[column.name] = zone_id
                if constants_spec:
                    if zone_id not in names:
                        raise CodegenError(
                            f"{path}: zone id {zone_id} has no pin in "
                            f"{constants_spec['manifest']}"
                        )
                    used.add(zone_id)
                    texts[column.name] = f"{constants_spec['prefix']}{names[zone_id]}"
                else:
                    texts[column.name] = str(zone_id)
            else:
                texts[column.name] = _seed_text(column.kind, raw[column.name])
        ordered = {column.name: texts[column.name] for column in columns}
        rows.append(
            SeedRow(
                _comment_lines(text),
                {column.name: raw[column.name] for column in columns},
                ordered,
                tuple(
                    ordered[column.name] for column in columns if column.kind != "label"
                ),
            )
        )
    set_lines: tuple[str, ...] = ()
    if constants_spec:
        pad = constants_spec["pad"]
        width = max((len(names[z]) for z in used), default=0) if pad == "fit" else pad
        prefix = constants_spec["prefix"]
        set_lines = tuple(
            f"SET {prefix}{names[z]:<{width}} = {z};" for z in sorted(used)
        )
    return SeedFamily(
        name,
        source,
        schema,
        meta,
        f"{ZONES_DIR.as_posix()}/*/{spec['file']}",
        tuple(rows),
        set_lines,
    )


def load_seed(source: Path, root: Path) -> SeedFamily:
    """Load and validate one seed descriptor and the zone records it names."""

    text = source.read_text(encoding="utf-8")
    data = _load_yaml(source, text)
    if not isinstance(data, dict):
        raise CodegenError(f"{source}: expected a mapping")
    schema = _declared_schema(source, text)
    _validate(source, schema, data)
    try:
        return _build_seed(source, root, data, schema)
    except ZoneDataError as exc:
        raise CodegenError(str(exc)) from exc


def load_seed_family(root: Path, name: str) -> SeedFamily:
    source = root / SEED_GLOB.replace("*", name)
    if not source.is_file():
        raise CodegenError(f"unknown seed family {name!r}")
    return load_seed(source, root)


def load_families(root: Path, selected: str | None = None) -> list[Family | SeedFamily]:
    if selected is None:
        families: list[Family | SeedFamily] = [
            family
            for source in sorted(root.glob(FAMILY_GLOB))
            if (family := load_family(source, root)) is not None
        ]
        families += [load_seed(source, root) for source in sorted(root.glob(SEED_GLOB))]
        return families
    # A selected family loads alone, so an unrelated manifest cannot break
    # its native build rule.
    source = root / FAMILY_GLOB.replace("*", selected)
    family = load_family(source, root) if source.is_file() else None
    if family is not None:
        return [family]
    seed = root / SEED_GLOB.replace("*", selected)
    if seed.is_file():
        return [load_seed(seed, root)]
    raise CodegenError(f"unknown codegen family {selected!r}")


def _render_seed(
    environment: jinja2.Environment, family: SeedFamily, target: dict[str, Any]
) -> str:
    try:
        return environment.get_template(target["template"]).render(
            source_glob=family.source_glob,
            rows=family.rows,
            constants=family.constants,
        )
    except jinja2.TemplateError as exc:
        raise CodegenError(f"{family.name}: {target['template']}: {exc}") from exc


def render(
    root: Path, families: list[Family | SeedFamily], *, native: bool
) -> list[Rendered]:
    """Render every committed (or, with ``native``, build-tree) target."""

    environment = _template_environment()
    rendered: list[Rendered] = []
    for family in families:
        if isinstance(family, SeedFamily):
            if not native:
                rendered += [
                    Rendered(family, target, _render_seed(environment, family, target))
                    for target in family.meta["targets"]
                ]
            continue
        for target in family.meta["targets"]:
            if ("header" in target) != native:
                continue
            context = {
                key: value
                for key, value in target.items()
                if key not in {"template", "output", "header"}
            }
            fields = (
                [
                    (key, isinstance(value, str))
                    for key, value in family.members[0].record.items()
                ]
                if family.members
                else []
            )
            try:
                content = environment.get_template(target["template"]).render(
                    source=family.source_path(root),
                    origin=family.origin(root),
                    primary=family.lua_table(),
                    fields=family.fields,
                    tables=family.tables,
                    record_fields=fields,
                    members=family.members,
                    path_tables=family.path_tables()
                    if family.meta.get("paths")
                    else (),
                    rows=family.rows,
                    sources=[family.source_path(root)]
                    + [path.relative_to(root).as_posix() for path in family.inputs],
                    **context,
                )
            except jinja2.TemplateError as exc:
                raise CodegenError(
                    f"{family.name}: {target['template']}: {exc}"
                ) from exc
            rendered.append(Rendered(family, target, content))
    return rendered


def committed_targets(root: Path, rendered: list[Rendered]) -> dict[Path, str]:
    targets: dict[Path, str] = {}
    for product in rendered:
        path = root / product.target["output"]
        if path in targets:
            raise CodegenError(f"{product.target['output']} has two producers")
        targets[path] = product.content
    return targets


def native_inputs(product: Rendered) -> tuple[Path, ...]:
    """Every file CMake tracks for one build-tree header, both shared templates included."""

    family = product.family
    shared = ("enum.h.j2", "constants.h.j2")
    own = product.target["template"]
    return (
        CODEGEN_DIR / "engine.py",
        CODEGEN_DIR / "cpp_enum.py",
        CODEGEN_DIR / "enum_pins.py",
        *(TEMPLATE_DIR / name for name in shared),
        *([TEMPLATE_DIR / own] if own not in shared else []),
        family.schema,
        family.source,
        *([family.rows_path] if family.rows_path else []),
    )
