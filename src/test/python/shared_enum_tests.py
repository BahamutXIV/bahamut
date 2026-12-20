from __future__ import annotations

import os
import re
import sys
import tempfile
import unittest
from pathlib import Path

if len(sys.argv) != 2:
    raise RuntimeError("usage: shared_enum_tests.py <repo-root>")

REPO_ROOT = Path(sys.argv.pop()).resolve()
sys.path.insert(0, str(REPO_ROOT))

from tools.codegen import build_action_table  # noqa: E402
from tools.codegen import cli, engine  # noqa: E402
from tools.codegen import build_item_table  # noqa: E402
from tools.codegen.build_enum_catalog import item_members  # noqa: E402
from tools.codegen import build_status_effect_tables  # noqa: E402


_LUA_MEMBER_RE = re.compile(r"^\s+([A-Z][A-Z0-9_]*)\s*=\s*(\d+),$", re.MULTILINE)
_CPP_MEMBER_RE = re.compile(
    r"^    ([A-Za-z0-9]+) = (\d+)U,$",
    re.MULTILINE,
)


def _command_members() -> list[tuple[str, int]]:
    (family,) = engine.load_families(REPO_ROOT, "command")
    return [(member.name, member.value) for member in family.members]


def _command_main(argv: list[str]) -> int:
    return cli.main([*argv, "--family", "command"])


class SharedEnumTests(unittest.TestCase):
    def test_cpp_scoped_enums_share_lua_names_and_values(self) -> None:
        root = REPO_ROOT
        cases = (
            (
                "StatusEffect",
                build_status_effect_tables.enum_members(
                    build_status_effect_tables.load_manifest(root),
                    build_status_effect_tables.load_pins(
                        root / "data" / "enums" / "status_effect.yaml"
                    ),
                ),
                root / "scripts" / "enum" / "status_effect.lua",
                build_status_effect_tables.main,
                "status_effect.h",
            ),
            (
                "Action",
                build_action_table.enum_members(
                    root / "sql", root / "data" / "enums" / "action.yaml"
                ),
                root / "scripts" / "enum" / "action.lua",
                build_action_table.main,
                "action.h",
            ),
            (
                "Command",
                _command_members(),
                root / "scripts" / "enum" / "command.lua",
                _command_main,
                "command.h",
            ),
            (
                "Item",
                item_members(root),
                root / "scripts" / "enum" / "item.lua",
                build_item_table.main,
                "item.h",
            ),
        )
        with tempfile.TemporaryDirectory() as build_dir:
            for prefix, members, lua_path, generate, header_name in cases:
                with self.subTest(prefix=prefix):
                    # The primary table comes first; later tables share the file.
                    primary_table = lua_path.read_text(encoding="utf-8").split(
                        "\n}\n", 1
                    )[0]
                    lua_members = {
                        name: int(value)
                        for name, value in _LUA_MEMBER_RE.findall(primary_table)
                    }
                    self.assertEqual(lua_members, dict(members))
                    self.assertEqual(
                        generate(
                            [
                                "--root",
                                str(root),
                                "--build-dir",
                                build_dir,
                                "--cpp-only",
                            ]
                        ),
                        0,
                    )
                    header = (
                        Path(build_dir) / "generated" / "data" / "enums" / header_name
                    ).read_text(encoding="utf-8")
                    self.assertIn(f"enum class {prefix} : std::uint32_t", header)
                    cpp_members = dict(
                        (name, int(value))
                        for name, value in _CPP_MEMBER_RE.findall(header)
                    )
                    expected_cpp = {
                        "".join(part.title() for part in name.split("_")): value
                        for name, value in members
                    }
                    self.assertEqual(cpp_members, expected_cpp)

    def test_cpp_only_check_detects_missing_and_stale_outputs(self) -> None:
        generators = (
            (
                build_status_effect_tables.main,
                "status_effect",
                "status_effect.h",
            ),
            (build_action_table.main, "action", "action.h"),
            (_command_main, "command", "command.h"),
            (build_item_table.main, "item", "item.h"),
        )
        with tempfile.TemporaryDirectory() as build_dir:
            for generate, family, header_name in generators:
                args = [
                    "--root",
                    str(REPO_ROOT),
                    "--build-dir",
                    build_dir,
                    "--cpp-only",
                ]
                with self.subTest(family=family):
                    self.assertEqual(generate(args), 0)
                    self.assertEqual(generate([*args, "--check"]), 0)
                    generated = (
                        Path(build_dir) / "generated" / "data" / "enums" / header_name
                    )
                    stamp = Path(build_dir) / "generated" / f".{family}_codegen.stamp"
                    generated.unlink()
                    self.assertEqual(generate([*args, "--check"]), 1)
                    self.assertEqual(generate(args), 0)
                    generated.write_bytes(b"stale\n")
                    self.assertEqual(generate([*args, "--check"]), 1)
                    self.assertEqual(generate(args), 0)
                    header_mtime = generated.stat().st_mtime_ns
                    stamp_mtime = stamp.stat().st_mtime_ns
                    self.assertEqual(generate(args), 0)
                    self.assertEqual(generated.stat().st_mtime_ns, header_mtime)
                    self.assertEqual(stamp.stat().st_mtime_ns, stamp_mtime)
                    generated_bytes = generated.read_bytes()
                    old_mtime = 1_700_000_000_000_000_000
                    os.utime(generated, ns=(old_mtime, old_mtime))
                    generated_mtime = generated.stat().st_mtime_ns
                    stamp.write_text("stale\n", encoding="utf-8")
                    os.utime(stamp, ns=(old_mtime, old_mtime))
                    self.assertEqual(generate(args), 0)
                    self.assertNotEqual(generated.stat().st_mtime_ns, generated_mtime)
                    self.assertNotEqual(stamp.stat().st_mtime_ns, old_mtime)
                    self.assertEqual(generated.read_bytes(), generated_bytes)
                    self.assertTrue(stamp.read_text(encoding="utf-8").strip())

    def test_invalid_pin_and_missing_build_dir_are_rejected(self) -> None:
        for generate in (
            build_status_effect_tables.main,
            build_action_table.main,
            _command_main,
            build_item_table.main,
        ):
            with self.subTest(generator=generate.__qualname__):
                with self.assertRaises(SystemExit):
                    generate(["--root", str(REPO_ROOT), "--cpp-only"])

    def test_status_control_table_lists_every_prevent_status(self) -> None:
        root = REPO_ROOT
        data = build_status_effect_tables.load_manifest(root)
        bits = build_status_effect_tables.load_flag_bits(
            root / "data" / "enums" / "status_effect.yaml"
        )
        # Literal expectation, independent of the YAML: any further status that
        # gains a PREVENT_* flag must be added here on purpose.
        expected = {
            223004: 0x0FC00000,  # Petrification
            223006: 0x00400000,  # Silence
            223008: 0x00400000,  # Mute
            223012: 0x10000000,  # Transfixion
            223013: 0x00800000,  # Pacification
            223014: 0x01000000,  # Amnesia
            223015: 0x0FC00000,  # Stun
            223016: 0x0FC00000,  # Daze
            228001: 0x0FC00000,  # Sleep
            228011: 0x04000000,  # Bind
        }
        body = build_status_effect_tables.emit_control_body(data, bits)
        actual = {
            int(sid): int(flags, 16)
            for sid, flags in re.findall(r"\{ (\d+)U, 0x([0-9A-F]{8})U \}", body)
        }
        self.assertEqual(actual, expected)

    def test_status_script_table_marks_modifier_leaves(self) -> None:
        data = build_status_effect_tables.load_manifest(REPO_ROOT)
        body = build_status_effect_tables.emit_script_body(data)
        rows = re.findall(
            r'\{ (\d+)U, "[a-z0-9_]+", (true|false), (true|false), (true|false) \}',
            body,
        )
        actual = {int(sid): player == "true" for sid, player, _, _ in rows}
        mobs = {int(sid) for sid, _, _, mob in rows if mob == "true"}
        # Statuses whose gain and lose modifiers belong to their effect leaf.
        modifier = {
            223007,
            223038,
            223039,
            223064,
            223129,
            223130,
            223133,
            223240,
            *range(223139, 223147),
        }
        # Leaves with a native owner name a script without dispatching it.
        native = {223209, 223210, 223211, 223228}
        for sid in modifier:
            self.assertTrue(actual[sid], sid)
        for sid in native:
            self.assertFalse(actual[sid], sid)
        # Mob holders run the leaf for exactly the statuses a mob carries
        # modifiers for; Taunted, Attack Down and Bloodletter are mob only.
        mob_modifier = {
            223007,  # Blind
            223011,  # Poison
            223034,  # Attack Down
            223038,  # Defense Down
            223039,  # Evasion Up
            223073,  # Taunted
            223127,  # Bloodletter
            223133,  # Stoneskin
            223134,  # Scourge
            *range(223139, 223147),
            223148,  # Burn
            223149,  # Frost
            223150,  # Shock
            223206,  # Goring Blade
            223235,  # Aero
            223241,  # Bloodletter II
            223262,  # Flare II
        }
        self.assertEqual(mobs, mob_modifier)
        for sid in (223034, 223073, 223127):
            self.assertFalse(actual[sid], sid)

    def test_modifier_holders_are_validated(self) -> None:
        def manifest(**extra: object) -> dict:
            return {
                "groups": [
                    {
                        "pad": 1,
                        "effects": [{"name": "X", "value": 223001, **extra}],
                    }
                ]
            }

        def row(**extra: object) -> str:
            return build_status_effect_tables.emit_script_body(
                manifest(script="modifier", **extra)
            )

        build_status_effect_tables.validate(manifest(script="modifier"))
        build_status_effect_tables.validate(
            manifest(script="modifier", holders=["mob"])
        )
        build_status_effect_tables.validate(
            manifest(script="modifier", holders=["player", "mob"], replace_hooks=True)
        )
        self.assertIn('"x", true, false, false }', row())
        self.assertIn('"x", false, false, true }', row(holders=["mob"]))
        self.assertIn(
            '"x", true, true, true }',
            row(holders=["mob", "player"], replace_hooks=True),
        )
        bad = (
            manifest(holders=["mob"]),
            manifest(script="leaf", holders=["mob"]),
            manifest(script="modifier", holders=[]),
            manifest(script="modifier", holders="mob"),
            manifest(script="modifier", holders=["npc"]),
            manifest(script="modifier", holders=["mob", "mob"]),
            manifest(script="modifier", holders=[["mob"]]),
            manifest(script="modifier", holders=None),
            manifest(script="modifier", holders=["mob"], replace_hooks=True),
        )
        for data in bad:
            with self.assertRaises(AssertionError, msg=repr(data)):
                build_status_effect_tables.validate(data)

    def test_damage_taken_table_runs_phases_in_declared_order(self) -> None:
        data = build_status_effect_tables.load_manifest(REPO_ROOT)
        body = build_status_effect_tables.emit_damage_taken_body(data)
        actual = re.findall(
            r'\{ (\d+)U, "([a-z0-9_]+)", StatusDamagePhase::(Before|After), (\d+)U, (true|false), "([a-z]*)", (true|false), (true|false) \}',
            body,
        )
        # Vengeance, Stoneskin, Dread Spike, Sentinel; then Sleep, Sanguine Rite III and
        # II (one exclusive name), Cover. Only Stoneskin runs for pulses. Every
        # status runs for players; only Vengeance, Stoneskin and Sleep run for mobs.
        expected = [
            ("223250", "vengeance", "Before", "10", "false", "", "true", "true"),
            ("223133", "stoneskin", "Before", "20", "true", "", "true", "true"),
            ("223218", "dread_spike", "Before", "30", "false", "", "true", "false"),
            ("223062", "sentinel", "Before", "40", "false", "", "true", "false"),
            ("228001", "sleep", "After", "10", "false", "", "true", "true"),
            (
                "223240",
                "sanguine_rite3",
                "After",
                "20",
                "false",
                "sanguine",
                "true",
                "false",
            ),
            (
                "223234",
                "sanguine_rite2",
                "After",
                "21",
                "false",
                "sanguine",
                "true",
                "false",
            ),
            ("223063", "cover", "After", "30", "false", "", "true", "false"),
        ]
        self.assertEqual(actual, expected)
        self.assertIn("kDamageTakenHooks", body)

    def test_damage_taken_registration_is_separate_from_scripts(self) -> None:
        data = build_status_effect_tables.load_manifest(REPO_ROOT)
        scripts = build_status_effect_tables.emit_script_body(data)
        table = scripts[: scripts.index("enum class StatusDamagePhase")]
        registered = {int(sid) for sid in re.findall(r"\{ (\d+)U, \"", table)}
        # Vengeance, Dread Spike, Sentinel, Sleep, Sanguine Rite II and Cover
        # declare a hook only; the declaration must not register them as status
        # scripts.
        for sid in (223250, 223218, 223062, 228001, 223234, 223063):
            self.assertNotIn(sid, registered, sid)
        # Stoneskin and Sanguine Rite III keep their modifier registration.
        for sid in (223133, 223240):
            self.assertIn(sid, registered, sid)

    def test_damage_taken_declarations_are_validated(self) -> None:
        check = build_status_effect_tables.check_damage_taken

        check("X", {"phase": "before", "order": 1}, set())
        check("X", {"phase": "after", "order": 255, "pulses": True}, set())
        check("X", {"phase": "before", "order": 1, "holders": ["mob"]}, set())
        check("X", {"phase": "before", "order": 1, "holders": ["player", "mob"]}, set())
        claimed: set[tuple[str, int]] = set()
        check("X", {"phase": "before", "order": 5}, claimed)
        # The same order may repeat in the other phase, never within one.
        check("Y", {"phase": "after", "order": 5}, claimed)
        bad = (
            ("X", {"phase": "during", "order": 1}),
            ("X", {"phase": "before"}),
            ("X", {"phase": "before", "order": 0}),
            ("X", {"phase": "before", "order": 256}),
            ("X", {"phase": "before", "order": True}),
            ("X", {"phase": "before", "order": 1, "pulses": 1}),
            ("X", {"phase": "before", "order": 1, "exclusive": "a b"}),
            ("X", {"phase": "before", "order": 1, "unknown": 1}),
            ("X", {"phase": "before", "order": 1, "holders": []}),
            ("X", {"phase": "before", "order": 1, "holders": "mob"}),
            ("X", {"phase": "before", "order": 1, "holders": ["npc"]}),
            ("X", {"phase": "before", "order": 1, "holders": ["mob", "mob"]}),
            ("X", {"phase": "before", "order": 1, "holders": [["mob"]]}),
            ("X", {"phase": "before", "order": 1, "holders": None}),
            ("X", "before"),
            ("X", None),
            ("Y", {"phase": "before", "order": 5}),
        )
        for name, damage in bad:
            with self.assertRaises(AssertionError, msg=repr(damage)):
                check(name, damage, claimed)

    def test_damage_taken_holders_default_to_players(self) -> None:
        def row(damage: dict) -> str:
            data = {
                "groups": [
                    {
                        "pad": 1,
                        "effects": [
                            {"name": "X", "value": 223001, "damage_taken": damage}
                        ],
                    }
                ]
            }
            return build_status_effect_tables.emit_damage_taken_body(data)

        base = {"phase": "before", "order": 1}
        self.assertIn('"", true, false }', row(base))
        self.assertIn('"", false, true }', row({**base, "holders": ["mob"]}))
        self.assertIn('"", true, true }', row({**base, "holders": ["mob", "player"]}))

    def test_damage_clears_pending_table_lists_sleep_only(self) -> None:
        data = build_status_effect_tables.load_manifest(REPO_ROOT)
        body = build_status_effect_tables.emit_damage_clears_pending_body(data)
        self.assertIn("std::array<std::uint32_t, 1> kDamageClearsPending", body)
        self.assertEqual(re.findall(r"^    (\d+)U,$", body, re.MULTILINE), ["228001"])
        self.assertIn(body, build_status_effect_tables.emit_script_body(data))

    def test_damage_clears_pending_must_be_bool(self) -> None:
        def manifest(value: object) -> dict:
            return {
                "groups": [
                    {
                        "pad": 1,
                        "effects": [
                            {
                                "name": "X",
                                "value": 223001,
                                "damage_clears_pending": value,
                            }
                        ],
                    }
                ]
            }

        build_status_effect_tables.validate(manifest(True))
        with self.assertRaises(AssertionError):
            build_status_effect_tables.validate(manifest(1))
        with self.assertRaises(AssertionError):
            build_status_effect_tables.validate(manifest("yes"))

    def test_mp_rule_table_lists_parsimony_and_validates_fields(self) -> None:
        data = build_status_effect_tables.load_manifest(REPO_ROOT)
        body = build_status_effect_tables.emit_mp_rule_body(data)
        self.assertIn("std::array<StatusMpRule, 1> kMpRules", body)
        self.assertEqual(
            re.findall(r"^    \{ (\d+U, \d+U, \d+U, \d+U) \},$", body, re.M),
            ["223233U, 2U, 860U, 1075U"],
        )
        self.assertIn("kMpRuleReturnDenominator = 4000U;", body)
        self.assertIn(body, build_status_effect_tables.emit_script_body(data))

        def manifest(**extra: object) -> dict:
            return {
                "groups": [
                    {
                        "pad": 1,
                        "effects": [{"name": "X", "value": 223001, **extra}],
                    }
                ]
            }

        full = {
            "mp_cost_divisor": 2,
            "damage_return_permille": 215,
            "damage_return_tier1_quarters": 4,
            "damage_return_tier2_quarters": 5,
        }
        build_status_effect_tables.validate(manifest(**full))
        for bad in (
            {"mp_cost_divisor": 2},
            {**full, "mp_cost_divisor": 0},
            {**full, "mp_cost_divisor": 0x10000},
            {**full, "damage_return_permille": "215"},
            {**full, "damage_return_tier2_quarters": True},
        ):
            with self.assertRaises(AssertionError, msg=repr(bad)):
                build_status_effect_tables.validate(manifest(**bad))

    def test_enmity_rule_table_lists_the_scaled_statuses_and_validates_fields(
        self,
    ) -> None:
        data = build_status_effect_tables.load_manifest(REPO_ROOT)
        body = build_status_effect_tables.emit_enmity_rule_body(data)
        self.assertIn("std::array<StatusEnmityRule, 5> kEnmityRules", body)
        self.assertEqual(
            re.findall(r"^    \{ (\d+U, [^}]*) \},$", body, re.M),
            [
                "223062U, 1.2, 1.2, 0, true",
                "223087U, 1.0, 1.0, 1, false",
                "223192U, 1.0, 1.0, -1, false",
                "223226U, 0.5, 0.5, 0, false",
                "223251U, 1.5, 1.65, 0, false",
            ],
        )
        self.assertIn(body, build_status_effect_tables.emit_script_body(data))

        def manifest(**extra: object) -> dict:
            return {
                "groups": [
                    {
                        "pad": 1,
                        "effects": [{"name": "X", "value": 223001, **extra}],
                    }
                ]
            }

        for good in (
            {"enmity_scale": 1.5},
            {"enmity_scale": 2, "enmity_scale_tier2": 1.65},
            {"enmity_scale": 1.2, "enmity_damage_only": True},
            {"enmity_magnitude_sign": -1},
        ):
            build_status_effect_tables.validate(manifest(**good))
        for bad in (
            {"enmity_scale": 0},
            {"enmity_scale": True},
            {"enmity_scale": "1.5"},
            {"enmity_scale": 11},
            {"enmity_scale_tier2": 1.65},
            {"enmity_damage_only": True},
            {"enmity_scale": 1.5, "enmity_damage_only": 1},
            {"enmity_magnitude_sign": 0},
            {"enmity_magnitude_sign": True},
            {"enmity_scale": 1.5, "enmity_magnitude_sign": 1},
            {"enmity_magnitude_sign": 1, "enmity_damage_only": True},
        ):
            with self.assertRaises(AssertionError, msg=repr(bad)):
                build_status_effect_tables.validate(manifest(**bad))

    def test_speed_rule_table_lists_the_scaled_statuses_and_validates_fields(
        self,
    ) -> None:
        data = build_status_effect_tables.load_manifest(REPO_ROOT)
        body = build_status_effect_tables.emit_speed_rule_body(data)
        self.assertIn("std::array<StatusSpeedRule, 6> kSpeedRules", body)
        self.assertEqual(
            re.findall(r"^    \{ (\d+U, [^}]*) \},$", body, re.M),
            [
                "223001U, 1.25, 1.25",
                "223078U, 0.8, 1.2",
                "223188U, 1.15, 1.15",
                "223211U, 1.1, 1.1",
                "223224U, 1.25, 1.25",
                "228021U, 0.8, 0.8",
            ],
        )
        self.assertIn(body, build_status_effect_tables.emit_script_body(data))

        def manifest(**extra: object) -> dict:
            return {
                "groups": [
                    {
                        "pad": 1,
                        "effects": [{"name": "X", "value": 223001, **extra}],
                    }
                ]
            }

        build_status_effect_tables.validate(
            manifest(speed_scale=0.8, speed_scale_tier2=1.2)
        )
        for bad in (
            {"speed_scale": 0},
            {"speed_scale": True},
            {"speed_scale": "1.1"},
            {"speed_scale": 11},
            {"speed_scale_tier2": 1.2},
        ):
            with self.assertRaises(AssertionError, msg=repr(bad)):
                build_status_effect_tables.validate(manifest(**bad))

    def test_null_damage_taken_is_rejected_by_manifest_validation(self) -> None:
        def manifest(**extra: object) -> dict:
            return {
                "groups": [
                    {
                        "pad": 1,
                        "effects": [{"name": "X", "value": 223001, **extra}],
                    }
                ]
            }

        build_status_effect_tables.validate(manifest())
        build_status_effect_tables.validate(
            manifest(damage_taken={"phase": "before", "order": 1})
        )
        with self.assertRaises(AssertionError):
            build_status_effect_tables.validate(manifest(damage_taken=None))


if __name__ == "__main__":
    unittest.main()
