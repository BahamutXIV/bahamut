"""Mint and validate auth sessions for the headless client.

Mirrors src/headless_client/auth_session.cpp against the endpoint in
src/auth/endpoints/sessions_post.cpp. The client posts to the auth sessions
endpoint and requires the session id, username, and expiry fields from the
JSON response.
"""

from __future__ import annotations

import http.client
import json
from dataclasses import dataclass
from typing import Any

from .settings import DialTarget

SESSIONS_PATH = "/api/v1/sessions"
DEFAULT_TIMEOUT_SECONDS = 10.0

_REQUIRED_FIELDS = ("session_id", "username", "expires_at")


class AuthError(Exception):
    """The auth service did not hand back a usable session."""


@dataclass(frozen=True)
class AuthSession:
    session_id: str
    username: str
    expires_at: str


def _error_message_from_document(document: Any) -> str | None:
    # The service reports failures either as a top-level message or as an
    # error envelope carrying one (WriteErrorEnvelope), so both shapes are
    # read explicitly rather than matching "message" wherever it appears.
    if not isinstance(document, dict):
        return None

    message = document.get("message")
    if isinstance(message, str):
        return message

    error = document.get("error")
    if isinstance(error, dict) and isinstance(error.get("message"), str):
        return error["message"]

    return None


def extract_error_message(body: str) -> str | None:
    try:
        document = json.loads(body)
    except json.JSONDecodeError:
        return None

    return _error_message_from_document(document)


def parse_session_response(body: str) -> AuthSession:
    try:
        document = json.loads(body)
    except json.JSONDecodeError as error:
        raise AuthError(f"auth session response was not valid JSON: {error}") from error

    if not isinstance(document, dict):
        raise AuthError("auth session response was not a JSON object")

    values = [document.get(field) for field in _REQUIRED_FIELDS]
    if not all(isinstance(value, str) for value in values):
        message = _error_message_from_document(document)
        if message is not None:
            raise AuthError(f"auth session response reported an error: {message}")

        raise AuthError(
            "auth session response missing session_id, username, or expires_at"
        )

    session_id, username, expires_at = values
    return AuthSession(str(session_id), str(username), str(expires_at))


def mint_session(
    target: DialTarget,
    username: str,
    password: str,
    timeout: float = DEFAULT_TIMEOUT_SECONDS,
) -> AuthSession:
    body = json.dumps({"username": username, "password": password})
    connection = http.client.HTTPConnection(target.host, target.port, timeout=timeout)
    try:
        connection.request(
            "POST",
            SESSIONS_PATH,
            body=body,
            headers={"Content-Type": "application/json"},
        )
        response = connection.getresponse()
        status = response.status
        payload = response.read().decode("utf-8", errors="replace")
    except (OSError, http.client.HTTPException) as error:
        raise AuthError(f"auth session request did not complete: {error}") from error
    finally:
        connection.close()

    if status != 200:
        message = extract_error_message(payload)
        detail = f": {message}" if message is not None else ""
        raise AuthError(f"auth session request returned status {status}{detail}")

    return parse_session_response(payload)
