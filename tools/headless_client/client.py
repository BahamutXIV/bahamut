"""Phase orchestration for the headless client.

Composes the legs in auth.py, lobby.py and world.py into the three phases the
boot smoke drives: handshake only (a), lobby through SelectCharacterConfirm
(b), and the full login through zone-in evidence (c). Nothing here reaches the
wire itself; the legs own that.
"""

from __future__ import annotations

import socket
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable

from . import auth, lobby, packets, settings, world

# Secret-bearing inputs arrive through the environment, never on argv: a
# command line is readable by every process on the host for the run's duration,
# while a process environment block is not.
PASSWORD_ENV_NAME = "BAHAMUT_HEADLESS_PASSWORD"
SESSION_ID_ENV_NAME = "BAHAMUT_HEADLESS_SESSION_ID"

DEFAULT_LOBBY_TIMEOUT_SECONDS = 2.0
DEFAULT_AUTH_TIMEOUT_SECONDS = 10.0
DEFAULT_WORLD_TIMEOUT_SECONDS = 10.0

# Closing a socket with bytes still buffered resets it, and the service on the
# far end logs that reset as an independent error, so both legs drain first.
LOBBY_DRAIN_QUIET_PERIOD_SECONDS = 0.25
WORLD_DRAIN_QUIET_PERIOD_SECONDS = 1.0
MAX_DRAIN_READS = 256
DRAIN_READ_SIZE = 65536

REDACTION = "<redacted>"

ConnectFunction = Callable[[str, int, float], socket.socket]
SessionMinter = Callable[[settings.DialTarget, str, str, float], auth.AuthSession]

# Everything a leg raises when the peer, the wire bytes or the inputs are bad.
# Anything outside this set is a defect in the client and is left to propagate.
LEG_ERRORS = (
    auth.AuthError,
    lobby.LobbyError,
    world.WorldError,
    packets.PacketError,
    OSError,
    ValueError,
)


@dataclass(frozen=True)
class PhaseResult:
    """Outcome of one phase plus the values the next phase needs."""

    ok: bool
    detail: str
    # Minted or supplied token: repr is suppressed so printing or raising a
    # PhaseResult cannot spill the credential the detail string is scrubbed of.
    session_id: str | None = field(default=None, repr=False)
    admission_credential: int | None = field(default=None, repr=False)
    character_id: int | None = None
    world_host: str | None = None
    world_port: int | None = None
    region_id: int | None = None
    zone_id: int | None = None


def connect_socket(host: str, port: int, timeout: float) -> socket.socket:
    return socket.create_connection((host, port), timeout=timeout)


def drain_and_close(connection: socket.socket, quiet_period: float) -> None:
    try:
        connection.settimeout(quiet_period)
        for _ in range(MAX_DRAIN_READS):
            if not connection.recv(DRAIN_READ_SIZE):
                break
    except OSError:
        pass
    finally:
        try:
            connection.close()
        except OSError:
            pass


class HeadlessClient:
    """Drives one account through the lobby and world protocol legs.

    A phase never raises for a peer-side failure: it returns a PhaseResult
    carrying ok=False and a detail string, because the boot smoke wants the
    failure written to its log rather than a traceback.
    """

    def __init__(
        self,
        username: str = "",
        password: str | None = None,
        session_id: str | None = None,
        character_id: int | None = None,
        *,
        lobby_target: settings.DialTarget | None = None,
        auth_target: settings.DialTarget | None = None,
        world_target: settings.DialTarget | None = None,
        ticket_phrase: str = lobby.DEFAULT_TICKET_PHRASE,
        client_number: int = lobby.DEFAULT_CLIENT_NUMBER,
        version: str = lobby.CLIENT_VERSION,
        language_code: int = world.DEFAULT_LANGUAGE_CODE,
        timeout: float = DEFAULT_LOBBY_TIMEOUT_SECONDS,
        auth_timeout: float = DEFAULT_AUTH_TIMEOUT_SECONDS,
        world_timeout: float = DEFAULT_WORLD_TIMEOUT_SECONDS,
        root: str | Path = ".",
        log: Callable[[str], None] = print,
        connect: ConnectFunction = connect_socket,
        session_minter: SessionMinter = auth.mint_session,
    ) -> None:
        self.username = username
        self.character_id = character_id
        self.ticket_phrase = ticket_phrase
        self.client_number = client_number
        self.version = version
        self.language_code = language_code
        self.timeout = timeout
        self.auth_timeout = auth_timeout
        self.world_timeout = world_timeout

        self.lobby_target = lobby_target or settings.resolve_lobby_dial_target(root)
        self.auth_target = auth_target or settings.resolve_auth_dial_target(root)
        self.world_target = world_target

        self._password = password or None
        self._session_id = session_id or None
        self._log = log
        self._connect = connect
        self._mint_session = session_minter

    def redact(self, text: str) -> str:
        """Every string leaving this class passes through here, so a peer that
        echoes a credential back cannot get it written to a log or a detail."""
        for secret in (self._password, self._session_id):
            if secret:
                text = text.replace(secret, REDACTION)

        return text

    def _emit(self, message: str) -> None:
        self._log(self.redact(message))

    def _failed(self, detail: str) -> PhaseResult:
        return PhaseResult(False, self.redact(detail))

    def _dial(self, label: str, target: settings.DialTarget) -> socket.socket:
        self._emit(f"{label}: connecting {target.host}:{target.port}")
        connection = self._connect(target.host, target.port, self.timeout)
        connection.settimeout(self.timeout)
        return connection

    def resolve_session_id(self) -> PhaseResult:
        """Returns a result whose session_id is usable, minting one over HTTP
        when the caller supplied no pre-minted token."""
        if self._session_id is not None:
            self._emit("lobby: using the supplied session id")
            return PhaseResult(True, "session id supplied", session_id=self._session_id)

        if not self.username or self._password is None:
            return self._failed(
                f"needs a session id, or a username and {PASSWORD_ENV_NAME}"
            )

        self._emit(
            f"auth: minting a session for {self.username} at "
            f"{self.auth_target.host}:{self.auth_target.port}"
        )
        try:
            minted = self._mint_session(
                self.auth_target, self.username, self._password, self.auth_timeout
            )
        except LEG_ERRORS as error:
            return self._failed(f"auth session mint: {error}")

        # Held on the instance so later lines are scrubbed of it too.
        self._session_id = minted.session_id
        self._emit("auth: session minted")
        return PhaseResult(True, "session minted", session_id=minted.session_id)

    def run_lobby_handshake(self) -> PhaseResult:
        """Connect the lobby, complete the security handshake, close."""
        try:
            connection = self._dial("lobby", self.lobby_target)
        except LEG_ERRORS as error:
            return self._failed(f"lobby connect: {error}")

        try:
            lobby.perform_secure_handshake(
                connection, self.ticket_phrase, self.client_number
            )
        except LEG_ERRORS as error:
            return self._failed(f"handshake: {error}")
        finally:
            drain_and_close(connection, LOBBY_DRAIN_QUIET_PERIOD_SECONDS)

        self._emit("lobby: handshake acknowledged")
        return PhaseResult(True, "acknowledgement decrypted and validated")

    def run_lobby_leg(self) -> PhaseResult:
        """Phase a's handshake plus the lobby leg to SelectCharacterConfirm."""
        session = self.resolve_session_id()
        if not session.ok:
            return session

        try:
            connection = self._dial("lobby", self.lobby_target)
        except LEG_ERRORS as error:
            return self._failed(f"lobby connect: {error}")

        try:
            confirm = lobby.run_lobby_leg(
                connection,
                str(session.session_id),
                ticket_phrase=self.ticket_phrase,
                client_number=self.client_number,
                version=self.version,
                character_id=self.character_id,
                timeout=self.timeout,
            )
        except LEG_ERRORS as error:
            return self._failed(f"lobby leg: {error}")
        finally:
            drain_and_close(connection, LOBBY_DRAIN_QUIET_PERIOD_SECONDS)

        target = self.world_target or settings.DialTarget(
            settings.map_dialable_host(confirm.world_address), confirm.world_port
        )
        detail = f"characterId={confirm.character_id} world={target.host}:{target.port}"
        self._emit(f"lobby: {detail}")
        return PhaseResult(
            True,
            detail,
            session_id=session.session_id,
            admission_credential=confirm.admission_credential,
            character_id=confirm.character_id,
            world_host=target.host,
            world_port=target.port,
        )

    def run_world_leg(self) -> PhaseResult:
        """Phase b, then the world leg to SetMap evidence and ZoneInComplete."""
        confirmed = self.run_lobby_leg()
        if not confirmed.ok:
            return PhaseResult(False, f"phase b: {confirmed.detail}")

        # The confirm carries two ids: the admission credential the world looks
        # up in the rows the lobby issued, and the character id that admission
        # resolves to. The session-ID frame carries the credential; every game
        # message after it carries the character id.
        credential = int(confirmed.admission_credential or 0)
        character_id = int(confirmed.character_id or 0)
        target = settings.DialTarget(
            str(confirmed.world_host), int(confirmed.world_port or 0)
        )

        try:
            connection = self._dial("world", target)
        except LEG_ERRORS as error:
            return self._failed(f"world connect: {error}")

        try:
            evidence = world.run_world_leg(
                connection,
                credential,
                character_id,
                language_code=self.language_code,
                timeout=self.world_timeout,
            )
        except LEG_ERRORS as error:
            return self._failed(f"world leg: {error}")
        finally:
            drain_and_close(connection, WORLD_DRAIN_QUIET_PERIOD_SECONDS)

        detail = (
            f"characterId={character_id} world={target.host}:{target.port} "
            f"regionId={evidence.region_id} zoneId={evidence.zone_id}"
        )
        self._emit(f"world: {detail}")
        return PhaseResult(
            True,
            detail,
            session_id=confirmed.session_id,
            admission_credential=credential,
            character_id=character_id,
            world_host=target.host,
            world_port=target.port,
            region_id=evidence.region_id,
            zone_id=evidence.zone_id,
        )
