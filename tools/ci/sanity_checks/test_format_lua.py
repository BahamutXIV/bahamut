"""Focused tests for the pinned Lua formatter wrapper."""

from __future__ import annotations

import contextlib
import io
import subprocess
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tools import format_lua


class LuaFormatterTests(unittest.TestCase):
    def run_fixture(
        self, action: str, diagnostic: str, original: bytes = b"local value =\n"
    ) -> tuple[int, bytes]:
        with tempfile.TemporaryDirectory(prefix="lua-formatter-test-") as name:
            root = Path(name)
            source = root / "scripts" / "fixture.lua"
            source.parent.mkdir(parents=True)
            source.write_bytes(original)
            result = subprocess.CompletedProcess(
                args=["CodeFormat"], returncode=0, stdout="", stderr=diagnostic
            )
            with (
                mock.patch.object(format_lua, "ROOT", root),
                mock.patch.object(
                    format_lua, "_binary_path", return_value=Path("CodeFormat")
                ),
                mock.patch.object(format_lua, "_run_codeformat", return_value=result),
                contextlib.redirect_stdout(io.StringIO()),
                contextlib.redirect_stderr(io.StringIO()),
            ):
                code = format_lua.run(action, ["scripts/fixture.lua"])
            return code, source.read_bytes()

    def test_unterminated_string_fails_before_formatter_without_writing(self) -> None:
        for original in (b'local value = "unterminated\n', b"\xff"):
            for action in ("check", "format"):
                with self.subTest(action=action, original=original):
                    with tempfile.TemporaryDirectory(
                        prefix="lua-formatter-lexical-"
                    ) as name:
                        root = Path(name)
                        source = root / "scripts" / "fixture.lua"
                        source.parent.mkdir(parents=True)
                        source.write_bytes(original)
                        with (
                            mock.patch.object(format_lua, "ROOT", root),
                            mock.patch.object(format_lua, "_binary_path") as binary,
                            mock.patch.object(
                                format_lua, "_run_codeformat"
                            ) as run_codeformat,
                            contextlib.redirect_stdout(io.StringIO()),
                            contextlib.redirect_stderr(io.StringIO()),
                        ):
                            code = format_lua.run(action, ["scripts/fixture.lua"])
                        self.assertEqual(code, 1)
                        binary.assert_not_called()
                        run_codeformat.assert_not_called()
                        self.assertEqual(source.read_bytes(), original)

    def test_workspace_syntax_error_fails_without_writing(self) -> None:
        diagnostic = "Exist Syntax Errors\nReformat scripts\\fixture.lua fail.\n"
        for action in ("check", "format"):
            with self.subTest(action=action):
                code, content = self.run_fixture(action, diagnostic)
                self.assertEqual(code, 1)
                self.assertEqual(content, b"local value =\n")

    def test_success_diagnostic_does_not_fail_check(self) -> None:
        code, content = self.run_fixture(
            "check", "Reformat scripts\\fixture.lua succeed.\n", b"local value = 1\n"
        )
        self.assertEqual(code, 0)
        self.assertEqual(content, b"local value = 1\n")


if __name__ == "__main__":
    unittest.main()
