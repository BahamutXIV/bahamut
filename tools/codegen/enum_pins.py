"""Shared append-only enum pin loading, validation, and name derivation.

Pins are the durable contract between a source row and an emitted enum.  A
source row without a pin is deliberately an error: choosing a name is a
human decision, especially when the derived candidate collides with a name
that is already in use.
"""

from __future__ import annotations

import re
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Callable, Hashable, Iterable, Mapping, TypeVar

import yaml


class EnumPinError(ValueError):
    """Raised when an enum pin manifest or source rows are inconsistent."""


@dataclass(frozen=True)
class EnumPin:
    """The emitted name and value pinned to one source id."""

    name: str
    value: int
    source_id: str | None = None


def canonical_source_key(source_id: Hashable) -> str:
    """Return the durable string key used by pin manifests."""

    if isinstance(source_id, bool) or not isinstance(source_id, (str, int)):
        raise EnumPinError(
            f"source id {source_id!r} must be a non-empty string or integer"
        )
    key = str(source_id)
    if not key:
        raise EnumPinError("source id must be a non-empty string or integer")
    return key


RowT = TypeVar("RowT")


def _pin_entries(data: Any) -> Mapping[Any, Any]:
    if not isinstance(data, Mapping):
        raise EnumPinError("enum pin manifest must be an object")
    # Manifests keep descriptive metadata beside the values map.
    if "values" in data:
        data = data["values"]
    if not isinstance(data, Mapping):
        raise EnumPinError("enum pin map must be an object")
    return data


def _pin_source_ids(data: Any) -> Mapping[Any, Any]:
    if not isinstance(data, Mapping) or "values" not in data:
        return {}
    source_ids = data.get("source_ids", {})
    if not isinstance(source_ids, Mapping):
        raise EnumPinError("enum pin source_ids must be an object")
    return source_ids


def normalize_pins(data: Mapping[Any, Any]) -> dict[str, EnumPin]:
    """Validate and normalize a pin map keyed by emitted name."""

    pins: dict[str, EnumPin] = {}
    names: dict[str, str] = {}
    values: dict[int, str] = {}
    pinned_source_ids: dict[str, str] = {}
    source_ids = {
        canonical_source_key(name): canonical_source_key(source_id)
        for name, source_id in _pin_source_ids(data).items()
    }
    entries = _pin_entries(data)
    unused_source_ids = sorted(set(source_ids) - {str(name) for name in entries})
    if unused_source_ids:
        raise EnumPinError(
            "source_ids name(s) missing from values: " + ", ".join(unused_source_ids)
        )
    for raw_source_id, raw_pin in entries.items():
        source_id = canonical_source_key(raw_source_id)
        if isinstance(raw_pin, EnumPin):
            raw_pin = {
                "name": raw_pin.name,
                "id": raw_pin.value,
                "source_id": raw_pin.source_id,
            }
        if type(raw_pin) is int:
            name = source_id
            value = raw_pin
            source_pin_id = source_ids.get(name)
        elif isinstance(raw_pin, Mapping):
            # Manifests key entries by emitted name and use ``id`` for the
            # numeric value, giving the source key a durable identity. When
            # source_id is omitted the numeric id is the source key, which is
            # the common case for families keyed by their own row id.
            name = raw_pin.get("name", source_id)
            value = raw_pin.get("id")
            source_pin_id = raw_pin.get("source_id", value)
            side_source_id = source_ids.get(name)
            if side_source_id is not None and side_source_id != source_pin_id:
                raise EnumPinError(
                    f"pin {source_id}: structured and side source_id disagree"
                )
        else:
            raise EnumPinError(f"pin {source_id}: expected name and value")
        if not isinstance(name, str) or not name:
            raise EnumPinError(f"pin {source_id}: name must be a non-empty string")
        if type(value) is not int:
            raise EnumPinError(f"pin {source_id}: value must be an integer")
        if source_pin_id is not None:
            source_pin_id = canonical_source_key(source_pin_id)
        prior_source = names.get(name)
        if prior_source is not None:
            raise EnumPinError(
                f"duplicate emitted name {name!r} pinned to sources "
                f"{prior_source} and {source_id}"
            )
        prior_source = values.get(value)
        if prior_source is not None:
            raise EnumPinError(
                f"duplicate emitted value {value} pinned to sources "
                f"{prior_source} and {source_id}"
            )
        if source_pin_id is not None:
            prior_name = pinned_source_ids.get(source_pin_id)
            if prior_name is not None:
                raise EnumPinError(
                    f"duplicate pinned source id {source_pin_id} for emitted names "
                    f"{prior_name!r} and {name!r}"
                )
            pinned_source_ids[source_pin_id] = name
        pins[name] = EnumPin(
            name=name,
            value=value,
            source_id=source_pin_id,
        )
        names[name] = source_id
        values[value] = source_id
    return pins


def _check_path_names(pins: Mapping[str, EnumPin], data: Any, path: Path) -> None:
    """Reject a path-qualified pin unless the family opted in.

    A generator that does not split the path emits the dot into an identifier,
    so an accidental dotted pin has to fail here rather than in the Lua it
    would otherwise produce.
    """

    opted_in = False
    if isinstance(data, Mapping):
        meta = data.get("meta")
        opted_in = isinstance(meta, Mapping) and meta.get("paths") is True
    dotted = sorted(name for name in pins if "." in name)
    if dotted and not opted_in:
        raise EnumPinError(
            f"{path.name}: path-qualified pin name(s) require meta.paths: true: "
            + ", ".join(dotted)
        )
    if opted_in:
        undotted = sorted(name for name in pins if "." not in name)
        if undotted:
            raise EnumPinError(
                f"{path.name}: meta.paths families pin every name by path: "
                + ", ".join(undotted)
            )


def load_pins(path: Path) -> dict[str, EnumPin]:
    """Load and validate a YAML enum pin manifest."""

    try:
        data = yaml.safe_load(path.read_text(encoding="utf-8"))
    except (OSError, yaml.YAMLError) as exc:
        raise EnumPinError(f"could not read enum pins from {path}: {exc}") from exc
    pins = normalize_pins(data)
    _check_path_names(pins, data, path)
    return pins


def load_pin_section(path: Path, section: str) -> Mapping[Any, Any]:
    """Load one top-level metadata mapping from an enum pin manifest."""

    try:
        data = yaml.safe_load(path.read_text(encoding="utf-8"))
    except (OSError, yaml.YAMLError) as exc:
        raise EnumPinError(f"could not read enum pins from {path}: {exc}") from exc
    if not isinstance(data, Mapping):
        raise EnumPinError("enum pin manifest must be an object")
    values = data.get(section, {})
    if not isinstance(values, Mapping):
        raise EnumPinError(f"enum pin {section} must be an object")
    return values


def resolve_pinned_enum(
    rows: Iterable[RowT],
    pins: Mapping[Any, Any],
    *,
    source_id: Callable[[RowT], Hashable],
    derive_name: Callable[[RowT], str],
    derive_value: Callable[[RowT], int] | None = None,
) -> list[tuple[str, int]]:
    """Resolve rows through an append-only pin map.

    Existing pins own the emitted name and value.  A changed source value,
    duplicate name/value, stale source pin, or missing pin fails before an
    output is returned.  In particular, a derived candidate is never given an
    automatic suffix; every new row needs a human-authored pin.
    """

    normalized = normalize_pins(pins)
    rows_by_id: dict[str, RowT] = {}
    for row in rows:
        sid = canonical_source_key(source_id(row))
        if sid in rows_by_id:
            raise EnumPinError(f"duplicate source id {sid}")
        rows_by_id[sid] = row

    value_for = derive_value or source_id
    candidates: dict[str, str] = {}
    candidate_counts: dict[str, int] = {}
    candidate_sources: dict[str, list[str]] = {}
    for sid, row in rows_by_id.items():
        candidate = derive_name(row)
        if not isinstance(candidate, str) or not candidate:
            raise EnumPinError(f"source id {sid}: derived name must be non-empty")
        candidates[sid] = candidate
        candidate_counts[candidate] = candidate_counts.get(candidate, 0) + 1
        candidate_sources.setdefault(candidate, []).append(sid)

    output: list[tuple[str, int]] = []
    names: dict[str, str] = {}
    values: dict[int, str] = {}
    missing: list[tuple[str, str, int, str]] = []
    errors: list[str] = []
    pinned_source_ids: dict[str, str] = {}
    for name, pin in normalized.items():
        if pin.source_id is None:
            continue
        pinned_source_ids[pin.source_id] = name
    used_pin_names: set[str] = set()

    # Plain string sort interleaves 1-2 digit ids ("3" falls between "29" and
    # "30"); sort numerically whenever every id parses as one so ids stay in
    # id order, not lexical order.
    try:
        sort_key: Callable[[str], object] = {
            sid: int(sid) for sid in rows_by_id
        }.__getitem__
    except ValueError:
        sort_key = str
    for sid in sorted(rows_by_id, key=sort_key):
        row = rows_by_id[sid]
        value = value_for(row)
        if type(value) is not int:
            errors.append(f"source id {sid}: derived value {value!r} is not an integer")
            continue
        candidate = candidates[sid]
        candidate_pin = normalized.get(candidate)
        source_pin_name = pinned_source_ids.get(sid)
        candidate_pin_matches = candidate_pin is not None and (
            (candidate_pin.source_id is None and candidate_counts[candidate] == 1)
            or candidate_pin.source_id == sid
        )
        if candidate_pin_matches and source_pin_name is not None:
            if source_pin_name != candidate_pin.name:
                errors.append(
                    f"source id {sid} has conflicting pins for derived name "
                    f"{candidate!r} and source id"
                )
            pin = candidate_pin
        elif candidate_pin_matches:
            pin = candidate_pin
        elif source_pin_name is not None:
            pin = normalized[source_pin_name]
        else:
            pin = None
        if pin is None:
            collision = ""
            if candidate in normalized and candidate_sources.get(candidate):
                collision = (
                    f"already emitted by source id {candidate_sources[candidate][0]}"
                )
            missing.append((sid, candidate, value, collision))
            name = candidate
        else:
            used_pin_names.add(pin.name)
            if pin.value != value:
                errors.append(
                    f"pinned source id {sid} value changed: "
                    f"was {pin.value}, now {value}"
                )
            name = pin.name

        prior_sid = names.get(name)
        if prior_sid is not None:
            if pin is None:
                if not missing[-1][3]:
                    missing[-1] = (
                        sid,
                        name,
                        value,
                        f"already emitted by source id {prior_sid}",
                    )
            else:
                errors.append(
                    f"duplicate emitted name {name!r} for source ids "
                    f"{prior_sid} and {sid}"
                )
        else:
            names[name] = sid

        prior_sid = values.get(value)
        if prior_sid is not None and prior_sid != sid:
            errors.append(
                f"duplicate emitted value {value} for source ids {prior_sid} and {sid}"
            )
        else:
            values[value] = sid
        output.append((name, value if pin is None else pin.value))

    stale = sorted(set(normalized) - used_pin_names, key=str)
    if stale:
        errors.append(
            "pinned emitted name(s) missing from current source: " + ", ".join(stale)
        )

    if missing:
        for sid, candidate, _value, collision in missing:
            if collision:
                errors.append(
                    f"source id {sid} candidate collision for emitted name "
                    f"{candidate!r} ({collision}); requires a human pin"
                )
            else:
                errors.append(
                    f"source id {sid} derives unpinned emitted name "
                    f"{candidate!r}; requires a human pin"
                )
    if errors:
        raise EnumPinError("; ".join(errors))
    return output


_MARKUP_RE = re.compile(r"\[@([^\]]+)\]")
_APOSTROPHES = "'\u2018\u2019"


def decode_markup(value: str) -> str:
    """Decode the zone rich-text markers used when deriving identifiers."""

    def replace(match: re.Match[str]) -> str:
        marker = match.group(1).split(":", 1)[0].lower()
        return "-" if marker in {"1f", "hyphen"} else " "

    return _MARKUP_RE.sub(replace, value)


_KEY_PLUS = re.compile(r"\+(\d+)")
_KEY_MINUS = re.compile(r"-(\d+)")
_KEY_PUNCTUATION = re.compile(r"[\"',.():?!&/]")
_KEY_SEPARATORS = re.compile(r"[\s\-_]+")
_KEY_OTHER = re.compile(r"[^a-z0-9_]")


def prefix_leading_digit(key: str) -> str:
    """Give a key that starts with a digit the ``I_`` prefix."""

    return f"I_{key}" if key[:1].isdigit() else key


def key_body(value: str) -> str:
    """Spell source text as an upper-snake key body, without the digit prefix.

    Lowercase, ``+N``/``-N`` to ``pN``/``mN``, drop quotes and the other
    punctuation of the set above, turn separator runs into ``_``, drop any
    other character (non-ASCII letters included), then uppercase. Zone markup
    is decoded and curly apostrophes are dropped first.
    """

    value = decode_markup(value).translate({ord(char): None for char in _APOSTROPHES})
    value = value.lower()
    value = _KEY_PLUS.sub(r"p\1", value)
    value = _KEY_MINUS.sub(r"m\1", value)
    value = _KEY_PUNCTUATION.sub("", value)
    value = _KEY_SEPARATORS.sub("_", value)
    value = _KEY_OTHER.sub("", value)
    return re.sub(r"_+", "_", value).strip("_").upper()


def spell_key(value: str) -> str:
    """Spell source text as an enum key: the one rule every family shares.

    ``key_body`` plus the ``I_`` prefix for a leading digit. Returns ``""``
    when nothing survives, so a caller can fall back to its own name.
    """

    return prefix_leading_digit(key_body(value))


def pin_is_auto_named(name: str, source_id: Hashable, en: str) -> bool:
    """True when the pin is the spelled name or that name plus ``_<id>``.

    A pin that differs from both is a deliberate human name worth a comment.
    """

    candidate = spell_key(en)
    if name == candidate:
        return True
    return name == f"{candidate}_{canonical_source_key(source_id)}"


def derive_identifier(display_name: str, internal_name: str | None = None) -> str:
    """Derive a zone identifier from display and internal names."""

    name = spell_key(display_name)
    if not name and internal_name:
        name = spell_key(internal_name)
    return name or "NONE"
