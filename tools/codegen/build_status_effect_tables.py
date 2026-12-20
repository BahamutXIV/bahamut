#!/usr/bin/env python3
"""Build tool: emit the status-effect enum + SQL seed from one source.

Reads ``data/status_effects.yaml`` (the single authored source) and writes
two GENERATED files that must agree by value:

    scripts/enum/status_effect.lua   the full id enum (all ids, grouped + aligned),
                               followed by the extra tables of the pin manifest
    sql/status_effects.sql     the gameplay seed subset

A status effect's ``value`` is its Lua enum value and doubles as the SQL ``id``
for seeded rows, so the enum and the seed cannot drift apart. ``sql:`` present
on an effect means it seeds a DB row; ``sql.name`` defaults to ``lower(name)``
and appears only when it diverges.

The Lua enum carries the standard title box with the GENERATED line inside
it, and the build gate is a byte-identical regenerate (``--check``). The
"do not edit by hand" guidance also lives in the header.

Run from repo root:

    python -m tools.codegen.build_status_effect_tables            # regenerate
    python -m tools.codegen.build_status_effect_tables --check     # verify only
    python -m tools.codegen.build_status_effect_tables --build-dir build --cpp-only
"""

from __future__ import annotations

import argparse
import pathlib
import sys

import yaml

from . import common
from . import cpp_enum
from . import engine
from .enum_pins import EnumPinError, load_pins, resolve_pinned_enum

# SQL column order after (id, name), matching status_effects.sql.
SQL_COLS = [
    "flags",
    "overwrite",
    "tick_ms",
    "hidden",
    "silent_on_gain",
    "silent_on_loss",
    "gain_text",
    "loss_text",
]

# damage_taken phases in dispatch order, the holder kinds a declaration may
# name (player is the default), and the keys a declaration may carry.
DAMAGE_TAKEN_PHASES = ("before", "after")
HOLDER_KINDS = ("player", "mob")
DAMAGE_TAKEN_KEYS = {"phase", "order", "pulses", "exclusive", "holders"}

# Fields of the attack-spell MP rule; a status carries all of them or none.
MP_RULE_KEYS = (
    "mp_cost_divisor",
    "damage_return_permille",
    "damage_return_tier1_quarters",
    "damage_return_tier2_quarters",
)
PERMILLE_SCALE = 1000
QUARTER_SCALE = 4

# Enmity rule fields. A status carries enmity_scale (with optional tier 2 and
# damage-only fields) or enmity_magnitude_sign, never both.
ENMITY_SCALE_MAX = 10
ENMITY_KEYS = (
    "enmity_scale",
    "enmity_scale_tier2",
    "enmity_damage_only",
    "enmity_magnitude_sign",
)

# Movement speed rule fields; tier 2 needs the base scale.
SPEED_SCALE_MAX = 10
SPEED_KEYS = ("speed_scale", "speed_scale_tier2")

# Static framing reproduced verbatim from the committed files. The manifest
# carries only the coupled per-row data; the generator owns the file framing.
LUA_HEADER = (
    "-----------------------------------\n"
    "-- Status Effects\n"
    "-- GENERATED from data/status_effects.yaml; names pinned in data/enums/status_effect.yaml. Do not edit.\n"
    "-----------------------------------\n"
    "\nbahamut = bahamut or {}\n"
    "\n"
    "---@enum bahamut.statusEffect\n"
    "bahamut.statusEffect =\n"
    "{\n"
)

SQL_HEADER = (
    "-- Generated from data/status_effects.yaml by tools/codegen/build_status_effect_tables.py. Do not edit.\n"
    "DROP TABLE IF EXISTS `status_effects`;\n"
    "CREATE TABLE IF NOT EXISTS `status_effects` (\n"
    "  `id` int(10) unsigned NOT NULL,\n"
    "  `name` varchar(128) NOT NULL,\n"
    "  `flags` int(10) unsigned NOT NULL DEFAULT 10,\n"
    "  `overwrite` tinyint(3) unsigned NOT NULL DEFAULT 1,\n"
    "  `tick_ms` int(10) unsigned NOT NULL DEFAULT 3000,\n"
    "  `hidden` tinyint(4) NOT NULL DEFAULT 0,\n"
    "  `silent_on_gain` tinyint(4) NOT NULL DEFAULT 0,\n"
    "  `silent_on_loss` tinyint(4) NOT NULL DEFAULT 0,\n"
    "  `status_gain_text_id` smallint(6) NOT NULL DEFAULT 30328,\n"
    "  `status_loss_text_id` int(11) NOT NULL DEFAULT 30331,\n"
    "  PRIMARY KEY (`id`)\n"
    ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_general_ci;\n"
    "\n"
)


def load_manifest(root: pathlib.Path) -> dict:
    path = root / "data" / "status_effects.yaml"
    with path.open(encoding="utf-8") as f:
        return yaml.safe_load(f)


def load_flag_bits(pin_path: pathlib.Path) -> dict[str, int]:
    """Read the named flags from the bahamut.statusEffectFlags table."""
    with pin_path.open(encoding="utf-8") as f:
        pins = yaml.safe_load(f)
    return next(
        table["values"]
        for table in pins["tables"]
        if table["lua"]["table"] == "bahamut.statusEffectFlags"
    )


def pack_flags(names: list[str], bits: dict[str, int]) -> int:
    packed = 0
    for name in names:
        packed |= bits[name]
    return packed


def check_holders(name: str, holders: object, what: str) -> None:
    """Validate a holders list: non-empty, unique, player and mob only."""
    assert (
        isinstance(holders, list)
        and holders
        and all(holder in HOLDER_KINDS for holder in holders)
        and len(set(holders)) == len(holders)
    ), f"{name}: {what} holders must be a non-empty list of unique {HOLDER_KINDS}"


def modifier_holders(eff: dict) -> list[str]:
    """The holder kinds that run an effect's onGain and onLose hooks."""
    if eff.get("script") != "modifier":
        return []
    return eff.get("holders", ["player"])


def check_damage_taken(
    name: str, damage: object, claimed: set[tuple[str, int]]
) -> None:
    """Validate one damage_taken declaration and claim its (phase, order)."""
    assert isinstance(damage, dict), f"{name}: damage_taken must be a mapping"
    unknown = set(damage) - DAMAGE_TAKEN_KEYS
    assert not unknown, f"{name}: unknown damage_taken keys {sorted(unknown)}"
    phase = damage.get("phase")
    assert phase in DAMAGE_TAKEN_PHASES, (
        f"{name}: damage_taken phase must be before or after"
    )
    order = damage.get("order")
    assert (
        isinstance(order, int) and not isinstance(order, bool) and 1 <= order <= 255
    ), f"{name}: damage_taken order must be an int in 1..255"
    assert isinstance(damage.get("pulses", False), bool), f"{name}: pulses must be bool"
    group = damage.get("exclusive", "")
    assert isinstance(group, str) and (group == "" or group.isidentifier()), (
        f"{name}: exclusive must be an identifier"
    )
    check_holders(name, damage.get("holders", ["player"]), "damage_taken")
    assert (phase, order) not in claimed, (
        f"{name}: damage_taken order {order} already used in phase {phase}"
    )
    claimed.add((phase, order))


def check_mp_rule(name: str, eff: dict) -> None:
    """Validate the attack-spell MP rule fields: all present, 1 to 65535."""
    present = [key for key in MP_RULE_KEYS if key in eff]
    if not present:
        return
    assert len(present) == len(MP_RULE_KEYS), (
        f"{name}: MP rule needs all of {MP_RULE_KEYS}"
    )
    for key in MP_RULE_KEYS:
        value = eff[key]
        assert (
            isinstance(value, int)
            and not isinstance(value, bool)
            and 1 <= value <= 0xFFFF
        ), f"{name}: {key} must be an int from 1 to 65535"


def check_enmity_rule(name: str, eff: dict) -> None:
    """Validate the enmity rule fields of one status."""
    if not any(key in eff for key in ENMITY_KEYS):
        return
    assert ("enmity_scale" in eff) != ("enmity_magnitude_sign" in eff), (
        f"{name}: enmity rule needs exactly one of enmity_scale, enmity_magnitude_sign"
    )
    for key in ("enmity_scale", "enmity_scale_tier2"):
        if key in eff:
            value = eff[key]
            assert (
                isinstance(value, (int, float))
                and not isinstance(value, bool)
                and 0 < value <= ENMITY_SCALE_MAX
            ), f"{name}: {key} must be a number above 0 and at most {ENMITY_SCALE_MAX}"
    assert "enmity_scale_tier2" not in eff or "enmity_scale" in eff, (
        f"{name}: enmity_scale_tier2 needs enmity_scale"
    )
    assert isinstance(eff.get("enmity_damage_only", False), bool), (
        f"{name}: enmity_damage_only must be bool"
    )
    assert not eff.get("enmity_damage_only") or "enmity_scale" in eff, (
        f"{name}: enmity_damage_only needs enmity_scale"
    )
    if "enmity_magnitude_sign" in eff:
        sign = eff["enmity_magnitude_sign"]
        assert (
            isinstance(sign, int) and not isinstance(sign, bool) and sign in (1, -1)
        ), f"{name}: enmity_magnitude_sign must be 1 or -1"


def check_speed_rule(name: str, eff: dict) -> None:
    """Validate the movement speed rule fields of one status."""
    for key in SPEED_KEYS:
        if key in eff:
            value = eff[key]
            assert (
                isinstance(value, (int, float))
                and not isinstance(value, bool)
                and 0 < value <= SPEED_SCALE_MAX
            ), f"{name}: {key} must be a number above 0 and at most {SPEED_SCALE_MAX}"
    assert "speed_scale_tier2" not in eff or "speed_scale" in eff, (
        f"{name}: speed_scale_tier2 needs speed_scale"
    )


def validate(data: dict) -> None:
    """Sanity guard: catch a corrupt manifest before it writes a bad file."""
    groups = data["groups"]
    assert isinstance(groups, list) and groups, "groups must be a non-empty list"

    names: set[str] = set()
    values: set[int] = set()
    sql_ids: set[int] = set()
    damage_orders: set[tuple[str, int]] = set()

    def claim_sql(sid: int, where: str) -> None:
        assert isinstance(sid, int), f"{where}: sql id must be int, got {sid!r}"
        assert 200000 <= sid < 400000, f"{where}: sql id {sid} out of range"
        assert sid not in sql_ids, f"{where}: duplicate sql id {sid}"
        sql_ids.add(sid)

    def check_sql_cols(sql: dict, where: str) -> None:
        for col in SQL_COLS:
            assert col in sql, f"{where}: sql missing column {col!r}"
            if col != "flags":
                assert isinstance(sql[col], int), f"{where}: sql {col} must be int"

    for gi, group in enumerate(groups):
        pad = group["pad"]
        assert isinstance(pad, int) and pad >= 1, f"group {gi}: pad must be int >= 1"
        effects = group["effects"]
        assert isinstance(effects, list) and effects, f"group {gi}: effects empty"
        for eff in effects:
            name = eff["name"]
            value = eff["value"]
            assert isinstance(name, str) and name, f"group {gi}: bad name {name!r}"
            assert name not in names, f"duplicate effect name {name}"
            assert isinstance(value, int), f"{name}: value must be int, got {value!r}"
            assert 200000 <= value < 400000, f"{name}: value {value} out of range"
            assert value not in values, f"duplicate effect value {value} ({name})"
            names.add(name)
            values.add(value)
            assert eff.get("script") in (None, "leaf", "modifier"), (
                f"{name}: script must be leaf or modifier"
            )
            assert not eff.get("replace_hooks") or eff.get("script") == "modifier", (
                f"{name}: replace_hooks needs script: modifier"
            )
            if "holders" in eff:
                assert eff.get("script") == "modifier", (
                    f"{name}: holders needs script: modifier"
                )
                check_holders(name, eff["holders"], "script")
            assert not eff.get("replace_hooks") or "player" in modifier_holders(eff), (
                f"{name}: replace_hooks needs the player holder"
            )
            if "damage_taken" in eff:
                check_damage_taken(name, eff["damage_taken"], damage_orders)
            check_mp_rule(name, eff)
            check_enmity_rule(name, eff)
            check_speed_rule(name, eff)
            assert isinstance(eff.get("damage_clears_pending", False), bool), (
                f"{name}: damage_clears_pending must be bool"
            )
            sql = eff.get("sql")
            if sql is not None:
                check_sql_cols(sql, name)
                claim_sql(value, name)


def validate_scripts(data: dict, root: pathlib.Path) -> None:
    """Every effect that declares a script or a damage_taken hook has its leaf."""
    for eff in enum_rows(data):
        if eff.get("script") is None and "damage_taken" not in eff:
            continue
        leaf = root / "scripts" / "effects" / f"{eff['name'].lower()}.lua"
        assert leaf.is_file(), f"{eff['name']}: missing effect script {leaf}"


def enum_rows(data: dict) -> list[dict]:
    return [effect for group in data["groups"] for effect in group["effects"]]


def enum_members(data: dict, pins: dict) -> list[tuple[str, int]]:
    try:
        return resolve_pinned_enum(
            enum_rows(data),
            pins,
            source_id=lambda effect: effect["name"],
            derive_name=lambda effect: effect["name"],
            derive_value=lambda effect: effect["value"],
        )
    except EnumPinError as exc:
        raise SystemExit(f"status effect pin validation failed: {exc}") from exc


def emit_lua(
    data: dict,
    pins: dict,
    members: list[tuple[str, int]] | None = None,
    *,
    extra_tables: str,
) -> str:
    resolved = members if members is not None else enum_members(data, pins)
    names_by_value = {value: name for name, value in resolved}
    out: list[str] = [LUA_HEADER]
    for gi, group in enumerate(data["groups"]):
        if gi > 0:
            out.append("\n")
        pad = group["pad"]
        for eff in group["effects"]:
            name = names_by_value[eff["value"]]
            gap = " " * max(1, pad - len(name))
            out.append(f"    {name}{gap}= {eff['value']},\n")
    out.append("}\n")
    out.append(extra_tables)
    return "".join(out)


# PREVENT_* flag names and the C++ constants that carry their packed bits.
PREVENT_CONSTANTS = [
    ("PREVENT_SPELL", "kStatusPreventSpell"),
    ("PREVENT_WEAPON_SKILL", "kStatusPreventWeaponSkill"),
    ("PREVENT_ABILITY", "kStatusPreventAbility"),
    ("PREVENT_ATTACK", "kStatusPreventAttack"),
    ("PREVENT_MOVEMENT", "kStatusPreventMovement"),
    ("PREVENT_TURN", "kStatusPreventTurn"),
    ("PREVENT_UNTARGET", "kStatusPreventUntarget"),
]


def emit_control_body(data: dict, bits: dict[str, int]) -> str:
    """Render the PREVENT_* bits and the statuses that carry any of them."""
    prevent_mask = 0
    out: list[str] = []
    for flag, constant in PREVENT_CONSTANTS:
        prevent_mask |= bits[flag]
        out.append(f"inline constexpr std::uint32_t {constant} = {bits[flag]}U;\n")
    rows: list[tuple[int, int]] = []
    for eff in enum_rows(data):
        sql = eff.get("sql")
        if sql is None:
            continue
        flags = pack_flags(sql["flags"], bits) & prevent_mask
        if flags:
            rows.append((eff["value"], flags))
    rows.sort()
    out.append("\nstruct StatusControlPrevent\n{\n")
    out.append("    std::uint32_t id;\n    std::uint32_t flags;\n};\n\n")
    out.append(
        "// Statuses whose SQL flags carry any PREVENT_* bit, with those bits only.\n"
    )
    out.append(
        f"inline constexpr std::array<StatusControlPrevent, {len(rows)}> "
        "kStatusControlPrevents = { {\n"
    )
    for sid, flags in rows:
        out.append(f"    {{ {sid}U, 0x{flags:08X}U }},\n")
    out.append("} };\n\n")
    return "".join(out)


def emit_script_body(data: dict) -> str:
    """Render the effect leaves and which of them dispatch onGain and onLose."""
    rows = sorted(
        (
            eff["value"],
            eff["name"].lower(),
            "player" in modifier_holders(eff),
            bool(eff.get("replace_hooks")),
            "mob" in modifier_holders(eff),
        )
        for eff in enum_rows(data)
        if eff.get("script") is not None
    )
    out: list[str] = [
        "struct StatusScript\n{\n",
        "    std::uint32_t    id;\n",
        "    std::string_view name;\n",
        "    bool             modifierHooks;\n",
        "    bool             replaceHooks;\n",
        "    bool             mobModifierHooks;\n",
        "};\n\n",
        "// Effect leaves under scripts/effects; modifierHooks marks the leaves whose\n",
        "// onGain and onLose run when a player gains or loses the status, and\n",
        "// replaceHooks also runs them when a replacement swaps it in or out.\n",
        "// mobModifierHooks runs them for a mob holder on every gain and loss.\n",
        f"inline constexpr std::array<StatusScript, {len(rows)}> kStatusScripts = {{ {{\n",
    ]
    for sid, name, modifier, replace, mob in rows:
        out.append(
            f'    {{ {sid}U, "{name}", {"true" if modifier else "false"}, '
            f"{'true' if replace else 'false'}, {'true' if mob else 'false'} }},\n"
        )
    out.append("} };\n\n")
    out.append(emit_damage_taken_body(data))
    out.append(emit_damage_clears_pending_body(data))
    out.append(emit_mp_rule_body(data))
    out.append(emit_enmity_rule_body(data))
    out.append(emit_speed_rule_body(data))
    return "".join(out)


def emit_speed_rule_body(data: dict) -> str:
    """Render the statuses that scale their holder's movement speed."""
    rows = sorted(
        (
            eff["value"],
            float(eff["speed_scale"]),
            float(eff.get("speed_scale_tier2", eff["speed_scale"])),
        )
        for eff in enum_rows(data)
        if "speed_scale" in eff
    )
    out: list[str] = [
        "struct StatusSpeedRule\n{\n",
        "    std::uint32_t id;\n",
        "    double        scale;\n",
        "    double        tier2Scale;\n",
        "};\n\n",
        "// Statuses that scale their holder's movement speed while live: scale, or\n",
        "// tier2Scale at status tier 2.\n",
        f"inline constexpr std::array<StatusSpeedRule, {len(rows)}> kSpeedRules = {{ {{\n",
    ]
    for sid, scale, tier2 in rows:
        out.append(f"    {{ {sid}U, {scale!r}, {tier2!r} }},\n")
    out.append("} };\n\n")
    return "".join(out)


def emit_enmity_rule_body(data: dict) -> str:
    """Render the statuses that scale the enmity their holder generates."""
    rows = sorted(
        (
            eff["value"],
            float(eff.get("enmity_scale", 1)),
            float(eff.get("enmity_scale_tier2", eff.get("enmity_scale", 1))),
            eff.get("enmity_magnitude_sign", 0),
            bool(eff.get("enmity_damage_only")),
        )
        for eff in enum_rows(data)
        if "enmity_scale" in eff or "enmity_magnitude_sign" in eff
    )
    out: list[str] = [
        "struct StatusEnmityRule\n{\n",
        "    std::uint32_t id;\n",
        "    double        scale;\n",
        "    double        tier2Scale;\n",
        "    std::int32_t  magnitudeSign;\n",
        "    bool          damageOnly;\n",
        "};\n\n",
        "// Statuses that scale the enmity their holder generates while live. A\n",
        "// nonzero magnitudeSign scales by 1 plus the sign times magnitude / 100, never\n",
        "// below 0, and ignores the scale fields. Otherwise scale applies, or\n",
        "// tier2Scale at status tier 2; damageOnly leaves healing enmity unscaled.\n",
        f"inline constexpr std::array<StatusEnmityRule, {len(rows)}> kEnmityRules = {{ {{\n",
    ]
    for sid, scale, tier2, sign, damage_only in rows:
        out.append(
            f"    {{ {sid}U, {scale!r}, {tier2!r}, {sign}, "
            f"{'true' if damage_only else 'false'} }},\n"
        )
    out.append("} };\n\n")
    return "".join(out)


def emit_mp_rule_body(data: dict) -> str:
    """Render the status that cuts an attack spell's MP and returns MP."""
    rows = sorted(
        (
            eff["value"],
            eff["mp_cost_divisor"],
            eff["damage_return_permille"] * eff["damage_return_tier1_quarters"],
            eff["damage_return_permille"] * eff["damage_return_tier2_quarters"],
        )
        for eff in enum_rows(data)
        if "mp_cost_divisor" in eff
    )
    # The battle path looks up one live holder; a second rule would shadow it.
    assert len(rows) <= 1, "at most one status may carry the MP rule fields"
    denominator = PERMILLE_SCALE * QUARTER_SCALE
    out: list[str] = [
        "struct StatusMpRule\n{\n",
        "    std::uint32_t id;\n",
        "    std::uint32_t costDivisor;\n",
        "    std::uint64_t returnNumeratorTier1;\n",
        "    std::uint64_t returnNumeratorTier2;\n",
        "};\n\n",
        f"inline constexpr std::uint64_t kMpRuleReturnDenominator = {denominator}U;\n\n",
        "// The status that divides an attack spell's MP cost by costDivisor and\n",
        "// returns ceil(damage * returnNumerator / kMpRuleReturnDenominator) MP, the\n",
        "// numerator chosen by status tier.\n",
        f"inline constexpr std::array<StatusMpRule, {len(rows)}> kMpRules = {{ {{\n",
    ]
    for sid, divisor, tier1, tier2 in rows:
        out.append(f"    {{ {sid}U, {divisor}U, {tier1}U, {tier2}U }},\n")
    out.append("} };\n\n")
    return "".join(out)


def emit_damage_taken_body(data: dict) -> str:
    """Render the onDamageTaken dispatch table in phase and order."""
    rows = sorted(
        (
            DAMAGE_TAKEN_PHASES.index(eff["damage_taken"]["phase"]),
            eff["damage_taken"]["order"],
            eff["value"],
            eff["name"].lower(),
            bool(eff["damage_taken"].get("pulses")),
            eff["damage_taken"].get("exclusive", ""),
            "player" in eff["damage_taken"].get("holders", ["player"]),
            "mob" in eff["damage_taken"].get("holders", ["player"]),
        )
        for eff in enum_rows(data)
        if "damage_taken" in eff
    )
    out: list[str] = [
        "enum class StatusDamagePhase : std::uint8_t\n{\n",
        "    Before,\n",
        "    After,\n",
        "};\n\n",
        "struct StatusDamageTakenHook\n{\n",
        "    std::uint32_t     id;\n",
        "    std::string_view  name;\n",
        "    StatusDamagePhase phase;\n",
        "    std::uint32_t     order;\n",
        "    bool              pulses;\n",
        "    std::string_view  exclusive;\n",
        "    bool              players;\n",
        "    bool              mobs;\n",
        "};\n\n",
        "// Statuses whose effect leaf (name) runs onDamageTaken, sorted by phase and\n",
        "// order; independent of kStatusScripts.\n",
        "// pulses also runs it for damage-over-time hits; statuses sharing a\n",
        "// non-empty exclusive name run only their first holder. players and mobs\n",
        "// say which kinds of holder the hook runs for.\n",
        f"inline constexpr std::array<StatusDamageTakenHook, {len(rows)}> "
        "kDamageTakenHooks = { {\n",
    ]
    for phase, order, sid, leaf, pulses, group, players, mobs in rows:
        phase_name = "Before" if phase == 0 else "After"
        out.append(
            f'    {{ {sid}U, "{leaf}", StatusDamagePhase::{phase_name}, {order}U, '
            f'{"true" if pulses else "false"}, "{group}", '
            f"{'true' if players else 'false'}, {'true' if mobs else 'false'} }},\n"
        )
    out.append("} };\n\n")
    return "".join(out)


def emit_damage_clears_pending_body(data: dict) -> str:
    """Render the statuses whose pending application a landed hit clears."""
    ids = sorted(
        eff["value"] for eff in enum_rows(data) if eff.get("damage_clears_pending")
    )
    out: list[str] = [
        "// Statuses whose pending application clears when the amount after mitigation\n",
        "// is above zero, before HP is written, including when a minimum-HP lock\n",
        "// prevents HP loss, whether or not the mob holds the status.\n",
        f"inline constexpr std::array<std::uint32_t, {len(ids)}> "
        "kDamageClearsPending = { {\n",
    ]
    for sid in ids:
        out.append(f"    {sid}U,\n")
    out.append("} };\n\n")
    return "".join(out)


def emit_cpp(data: dict, members: list[tuple[str, int]], bits: dict[str, int]) -> str:
    return cpp_enum.emit_header(
        source_comment=(
            "data/status_effects.yaml; names pinned in data/enums/status_effect.yaml."
        ),
        class_name="StatusEffect",
        members=members,
        extra_includes=("array", "string_view"),
        extra_body=emit_control_body(data, bits) + emit_script_body(data),
    )


def emit_sql(data: dict, bits: dict[str, int]) -> str:
    def columns(row: dict) -> list[int]:
        return [pack_flags(row[c], bits) if c == "flags" else row[c] for c in SQL_COLS]

    rows: list[tuple[int, str, list[int]]] = []
    for group in data["groups"]:
        for eff in group["effects"]:
            sql = eff.get("sql")
            if sql is None:
                continue
            sname = sql.get("name", eff["name"].lower())
            rows.append((eff["value"], sname, columns(sql)))

    rows.sort(key=lambda r: r[0])

    out: list[str] = [SQL_HEADER]
    for sid, sname, cols in rows:
        tail = ", ".join(str(c) for c in cols)
        out.append(f"INSERT INTO `status_effects` VALUES ({sid}, '{sname}', {tail});\n")
    return "".join(out)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Build status-effect Lua, SQL and build-only C++ identities"
    )
    parser.add_argument("--root", default=".", help="repo root")
    parser.add_argument("--build-dir", default=None)
    parser.add_argument("--cpp-only", action="store_true")
    parser.add_argument(
        "--check",
        action="store_true",
        help="verify the committed files match the manifest; do not write",
    )
    args = parser.parse_args(argv)

    root = pathlib.Path(args.root).resolve()
    data = load_manifest(root)
    pin_path = root / "data" / "enums" / "status_effect.yaml"
    bits = load_flag_bits(pin_path)
    validate(data)
    pins = load_pins(pin_path)
    members = enum_members(data, pins)

    if args.cpp_only:
        if not args.build_dir:
            parser.error("--cpp-only requires --build-dir")
        return cpp_enum.write_or_check(
            root=root,
            build_dir=pathlib.Path(args.build_dir),
            family="status_effect",
            header="status_effect.h",
            content=emit_cpp(data, members, bits),
            inputs=(
                pathlib.Path(__file__),
                pathlib.Path(cpp_enum.__file__),
                root / "tools" / "codegen" / "common.py",
                root / "tools" / "codegen" / "enum_pins.py",
                root / "data" / "status_effects.yaml",
                pin_path,
            ),
            check=args.check,
            regen_hint="python -m tools.codegen.build_status_effect_tables --cpp-only",
        )

    validate_scripts(data, root)
    try:
        extra_tables = engine.render_extra_tables(root, pin_path)
    except engine.CodegenError as exc:
        print(f"codegen failed: {exc}", file=sys.stderr)
        return 1
    targets = {
        root / "scripts" / "enum" / "status_effect.lua": emit_lua(
            data, pins, members, extra_tables=extra_tables
        ),
        root / "sql" / "status_effects.sql": emit_sql(data, bits),
    }

    return common.write_or_check(
        targets,
        args.check,
        root,
        "python -m tools.codegen.build_status_effect_tables",
    )


if __name__ == "__main__":
    sys.exit(main())
