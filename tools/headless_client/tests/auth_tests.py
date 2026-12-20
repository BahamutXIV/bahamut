from __future__ import annotations

import json
import sys
import threading
import unittest
from http.server import BaseHTTPRequestHandler, HTTPServer

from tools.headless_client import auth
from tools.headless_client.settings import DialTarget

sys.dont_write_bytecode = True

# Response shapes copied from src/auth/endpoints/sessions_post.cpp (success)
# and WriteErrorEnvelope in src/auth/api_error.cpp (failure).
SUCCESS_BODY = (
    '{"session_id":"a1b2c3","username":"tester","expires_at":"2026-07-20T00:00:00Z"}'
)
ERROR_ENVELOPE_BODY = (
    '{"error":{"code":"invalid_credentials","message":"invalid credentials"}}'
)


class ParseSessionResponseTests(unittest.TestCase):
    def test_parses_the_success_body(self) -> None:
        session = auth.parse_session_response(SUCCESS_BODY)
        self.assertEqual(session.session_id, "a1b2c3")
        self.assertEqual(session.username, "tester")
        self.assertEqual(session.expires_at, "2026-07-20T00:00:00Z")

    def test_error_envelope_message_is_reported(self) -> None:
        with self.assertRaisesRegex(auth.AuthError, "invalid credentials"):
            auth.parse_session_response(ERROR_ENVELOPE_BODY)

    def test_nested_session_id_is_not_read_as_the_top_level_field(self) -> None:
        body = (
            '{"error":{"session_id":"nested","username":"nested",'
            '"expires_at":"nested","message":"nope"}}'
        )
        with self.assertRaisesRegex(auth.AuthError, "nope"):
            auth.parse_session_response(body)

    def test_truncated_body_is_rejected(self) -> None:
        with self.assertRaisesRegex(auth.AuthError, "not valid JSON"):
            auth.parse_session_response('{"session_id":"a1b2c3"')

    def test_missing_field_without_a_message_reports_the_missing_fields(self) -> None:
        with self.assertRaisesRegex(auth.AuthError, "missing session_id"):
            auth.parse_session_response('{"session_id":"a1b2c3"}')


class _Handler(BaseHTTPRequestHandler):
    status = 200
    body = SUCCESS_BODY
    seen: dict[str, str] = {}

    def do_POST(self) -> None:  # noqa: N802 - BaseHTTPRequestHandler's naming
        length = int(self.headers.get("Content-Length", "0"))
        _Handler.seen = {
            "path": self.path,
            "content_type": self.headers.get("Content-Type", ""),
            "body": self.rfile.read(length).decode("utf-8"),
        }
        payload = _Handler.body.encode("utf-8")
        self.send_response(_Handler.status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)

    def log_message(self, *args: object) -> None:
        return


class MintSessionTests(unittest.TestCase):
    def setUp(self) -> None:
        self.server = HTTPServer(("127.0.0.1", 0), _Handler)
        thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        thread.start()
        # Cleanups run last-registered first: stop serving, join, then close.
        self.addCleanup(self.server.server_close)
        self.addCleanup(thread.join)
        self.addCleanup(self.server.shutdown)
        self.target = DialTarget("127.0.0.1", self.server.server_address[1])
        _Handler.status = 200
        _Handler.body = SUCCESS_BODY

    def test_posts_the_documented_request_and_returns_the_session(self) -> None:
        session = auth.mint_session(self.target, "tester", "secret", timeout=5.0)

        self.assertEqual(session.session_id, "a1b2c3")
        self.assertEqual(_Handler.seen["path"], "/api/v1/sessions")
        self.assertEqual(_Handler.seen["content_type"], "application/json")
        self.assertEqual(
            json.loads(_Handler.seen["body"]),
            {"username": "tester", "password": "secret"},
        )

    def test_error_status_reports_the_envelope_message(self) -> None:
        _Handler.status = 401
        _Handler.body = ERROR_ENVELOPE_BODY

        with self.assertRaisesRegex(auth.AuthError, "status 401: invalid credentials"):
            auth.mint_session(self.target, "tester", "wrong", timeout=5.0)

    def test_unreachable_service_is_reported(self) -> None:
        self.server.shutdown()
        with self.assertRaisesRegex(auth.AuthError, "did not complete"):
            auth.mint_session(
                DialTarget("127.0.0.1", self.target.port),
                "tester",
                "secret",
                timeout=1.0,
            )


if __name__ == "__main__":
    unittest.main()
