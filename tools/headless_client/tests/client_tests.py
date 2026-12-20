from __future__ import annotations

import socket
import sys
import threading
import unittest

from tools.headless_client import auth, client, crypto, lobby, packets, settings, world
from tools.headless_client.tests import lobby_tests, world_tests

sys.dont_write_bytecode = True

LOBBY_TARGET = settings.DialTarget("lobby.test", 1)
AUTH_TARGET = settings.DialTarget("auth.test", 2)

# The character and world endpoint the lobby fixture confirms, spelled here
# rather than read back from the fixture so a fixture change has to be noticed.
CONFIRMED_CHARACTER_ID = 0x100
CONFIRMED_ADMISSION_CREDENTIAL = 0x5EED
CONFIRMED_WORLD_HOST = "127.0.0.1"
CONFIRMED_WORLD_PORT = 54992

PASSWORD = "pa55w0rd-not-a-real-secret"
MINTED_SESSION_ID = "minted-session-token"
SUPPLIED_SESSION_ID = "supplied-session-token"


class FakeDialer:
    """Hands out pre-connected sockets in dial order and records the targets."""

    def __init__(self) -> None:
        self.calls: list[tuple[str, int]] = []
        self.sockets: list[socket.socket] = []

    def __call__(self, host: str, port: int, timeout: float) -> socket.socket:
        self.calls.append((host, port))
        if not self.sockets:
            raise ConnectionRefusedError("no fake peer is listening")

        return self.sockets.pop(0)


class FakeAuth:
    """Auth endpoint stand-in. echo_password models a hostile service that
    reflects the submitted credential back inside its error text."""

    def __init__(self, fail: bool = False, echo_password: bool = False) -> None:
        self.fail = fail or echo_password
        self.echo_password = echo_password
        self.calls: list[tuple[settings.DialTarget, str]] = []

    def __call__(
        self,
        target: settings.DialTarget,
        username: str,
        password: str,
        timeout: float,
    ) -> auth.AuthSession:
        self.calls.append((target, username))
        if self.echo_password:
            raise auth.AuthError(f"rejected credential {password}")
        if self.fail:
            raise auth.AuthError("auth session request returned status 401")

        return auth.AuthSession(MINTED_SESSION_ID, username, "2026-01-01T00:00:00Z")


class RefusingAuth:
    """Fails the test rather than the phase if the client mints at all."""

    def __call__(self, *args: object, **keywords: object) -> auth.AuthSession:
        raise AssertionError("the client minted a session it was handed")


class FakeServer:
    """Scripted server half of one connection, run on its own thread."""

    def __init__(self, connection: socket.socket) -> None:
        self.connection = connection
        self.requests: list[packets.BasePacket] = []
        self.failure: BaseException | None = None

    def run(self) -> None:
        try:
            self.script()
        except BaseException as error:  # surfaced by the test after the join
            self.failure = error
        finally:
            # Closing here lets the client's drain see EOF instead of waiting
            # out its quiet period on every connection.
            self.connection.close()

    def script(self) -> None:
        raise NotImplementedError


class FakeLobbyServer(FakeServer):
    """Handshake, then optionally the full lobby conversation.

    mode "handshake" answers the handshake and stops (phase a), "bad_ack"
    answers it with an acknowledgement encrypted under a different key, and
    "session_error" answers the Session request with an error packet.
    """

    def __init__(
        self,
        connection: socket.socket,
        mode: str = "full",
        error_message: str = "session expired",
    ) -> None:
        super().__init__(connection)
        self.mode = mode
        self.error_message = error_message
        self.key = lobby_tests.test_key()
        self.handshake = b""

    def _read_request(self) -> packets.BasePacket:
        header = lobby.receive_exact(self.connection, packets.BASE_PACKET_HEADER_SIZE)
        body = lobby.receive_exact(self.connection, packets.remaining_body_size(header))
        packet = packets.parse_base_packet(
            header + lobby.decrypt_secure_envelope(self.key, body)
        )
        self.requests.append(packet)
        return packet

    def script(self) -> None:
        # Kept raw: the handshake payload is a fixed-size zero-filled block, not
        # a subpacket stream, so it is checked by its marker rather than parsed.
        self.handshake = lobby.receive_exact(
            self.connection, lobby.SECURITY_HANDSHAKE_PACKET_SIZE
        )

        if self.mode == "bad_ack":
            wrong_key = crypto.derive_key("Tother phrase", 9)
            self.connection.sendall(lobby_tests.acknowledgement_bytes(wrong_key))
            return

        self.connection.sendall(lobby_tests.acknowledgement_bytes(self.key))
        if self.mode == "handshake":
            return

        self._read_request()
        if self.mode == "session_error":
            self._send(
                lobby.OPCODE_ERROR,
                lobby_tests.error_payload(1, 0x2000, 0x30, 0, self.error_message),
            )
            return

        self._send(
            lobby.OPCODE_ACCOUNT_LIST,
            lobby_tests.account_list_payload(1, [(11, "Tester")]),
        )

        self._read_request()
        for opcode in (
            lobby.OPCODE_WORLD_LIST,
            lobby.OPCODE_IMPORT_LIST,
            lobby.OPCODE_RETAINER_LIST,
        ):
            self._send(opcode, bytes(0x210))

        entries = [
            lobby_tests.character_entry(
                0, CONFIRMED_CHARACTER_ID, 0x0E, "Alpha One", "Bahamut", b"\x01"
            )
        ]
        self.connection.sendall(
            lobby_tests.encrypted_response(
                self.key,
                [
                    lobby_tests.lobby_response_sub_packet(
                        lobby.OPCODE_CHARACTER_LIST, payload
                    )
                    for payload in lobby_tests.character_list_pages(1, entries)
                ],
            )
        )

        self._read_request()
        self._send(
            lobby.OPCODE_SELECT_CHARACTER_CONFIRM,
            lobby_tests.select_character_confirm_payload(
                1,
                CONFIRMED_CHARACTER_ID,
                "world-token",
                CONFIRMED_WORLD_HOST,
                CONFIRMED_WORLD_PORT,
                1,
                CONFIRMED_ADMISSION_CREDENTIAL,
            ),
        )

    def _send(self, opcode: int, payload: bytes) -> None:
        self.connection.sendall(
            lobby_tests.encrypted_response(
                self.key, [lobby_tests.lobby_response_sub_packet(opcode, payload)]
            )
        )

    def session_token_on_the_wire(self) -> str:
        """The Session request's token field, read straight off the bytes the
        fake received rather than from anything the client reported."""
        payload = self.requests[0].sub_packets[0].payload
        return payload[0x10 : 0x10 + lobby.SESSION_TOKEN_SIZE].rstrip(b"\x00").decode()


class FakeWorldServer(FakeServer):
    """Answers the session-ID frame with SessionReady and WorldHandshake, then a
    zone-in burst whose second base packet carries the retail SetMap sample."""

    def _read_request(self) -> packets.BasePacket:
        packet = world.receive_base_packet(self.connection)
        self.requests.append(packet)
        return packet

    def script(self) -> None:
        self._read_request()
        for sub_packet_type in (
            world.WORLD_SESSION_READY_SUB_PACKET_TYPE,
            world.WORLD_HANDSHAKE_SUB_PACKET_TYPE,
        ):
            self.connection.sendall(world_tests.direct_reply(sub_packet_type))

        self._read_request()
        self.connection.sendall(
            world_tests.server_base_packet(
                [packets.make_game_message_sub_packet(0x00E2, 1, payload=b"\x00" * 8)]
            )
        )
        self.connection.sendall(
            world_tests.server_base_packet(
                [
                    packets.parse_sub_packet(
                        world_tests.wrap_sub_packet_body(
                            world_tests.RETAIL_SET_MAP_TO_BLACKSHROUD
                        )
                    )
                ]
            )
        )
        self._read_request()

    def opcodes(self) -> list[int | None]:
        return [request.sub_packets[0].opcode for request in self.requests]

    def session_id_credential(self) -> int:
        session_frame = self.requests[0].sub_packets[0]
        return int(
            session_frame.payload[
                world.SESSION_ID_OFFSET : world.SESSION_ID_OFFSET
                + world.SESSION_ID_LENGTH
            ]
        )

    def game_message_source_ids(self) -> list[int]:
        return [request.sub_packets[0].source_id for request in self.requests[1:]]


class ClientTestCase(unittest.TestCase):
    def setUp(self) -> None:
        self.dialer = FakeDialer()
        self.log_lines: list[str] = []

    def start(self, server_type: type, **keywords: object) -> FakeServer:
        client_socket, server_socket = socket.socketpair()
        self.addCleanup(client_socket.close)
        self.addCleanup(server_socket.close)
        client_socket.settimeout(10.0)
        server_socket.settimeout(10.0)

        server = server_type(server_socket, **keywords)
        thread = threading.Thread(target=server.run, daemon=True)
        thread.start()
        self.addCleanup(thread.join, 10.0)
        self.dialer.sockets.append(client_socket)
        return server

    def make_client(
        self,
        session_minter: object,
        password: str | None = PASSWORD,
        session_id: str | None = None,
    ) -> client.HeadlessClient:
        return client.HeadlessClient(
            username="tester",
            password=password,
            session_id=session_id,
            lobby_target=LOBBY_TARGET,
            auth_target=AUTH_TARGET,
            timeout=10.0,
            world_timeout=10.0,
            log=self.log_lines.append,
            connect=self.dialer,
            session_minter=session_minter,
        )


class PhaseATests(ClientTestCase):
    def test_phase_a_reports_a_validated_handshake(self) -> None:
        server = self.start(FakeLobbyServer, mode="handshake")
        result = self.make_client(RefusingAuth()).run_lobby_handshake()

        self.assertIsNone(server.failure)
        self.assertTrue(result.ok, result.detail)
        self.assertEqual(self.dialer.calls, [(LOBBY_TARGET.host, LOBBY_TARGET.port)])
        self.assertEqual(len(server.handshake), lobby.SECURITY_HANDSHAKE_PACKET_SIZE)
        self.assertEqual(
            server.handshake[
                packets.BASE_PACKET_HEADER_SIZE + lobby.SECURITY_HANDSHAKE_TICKET_OFFSET
            ],
            lobby.SECURITY_HANDSHAKE_TICKET_MARKER,
        )

    def test_phase_a_reports_a_wrong_key_acknowledgement_as_a_failure(self) -> None:
        self.start(FakeLobbyServer, mode="bad_ack")
        result = self.make_client(RefusingAuth()).run_lobby_handshake()

        self.assertFalse(result.ok)
        self.assertIn("marker", result.detail)


class PhaseBTests(ClientTestCase):
    def test_phase_b_mints_a_session_when_none_is_supplied(self) -> None:
        server = self.start(FakeLobbyServer)
        fake_auth = FakeAuth()
        result = self.make_client(fake_auth).run_lobby_leg()

        self.assertIsNone(server.failure)
        self.assertTrue(result.ok, result.detail)
        self.assertEqual(fake_auth.calls, [(AUTH_TARGET, "tester")])
        self.assertEqual(server.session_token_on_the_wire(), MINTED_SESSION_ID)
        self.assertEqual(result.character_id, CONFIRMED_CHARACTER_ID)
        self.assertEqual(result.world_host, CONFIRMED_WORLD_HOST)
        self.assertEqual(result.world_port, CONFIRMED_WORLD_PORT)

    def test_phase_b_uses_a_supplied_session_id_without_minting(self) -> None:
        server = self.start(FakeLobbyServer)
        fake_auth = FakeAuth()
        result = self.make_client(
            fake_auth, password=None, session_id=SUPPLIED_SESSION_ID
        ).run_lobby_leg()

        self.assertIsNone(server.failure)
        self.assertTrue(result.ok, result.detail)
        self.assertEqual(fake_auth.calls, [])
        self.assertEqual(server.session_token_on_the_wire(), SUPPLIED_SESSION_ID)

    def test_phase_b_requests_run_in_the_lobby_leg_order(self) -> None:
        server = self.start(FakeLobbyServer)
        self.make_client(FakeAuth()).run_lobby_leg()

        self.assertIsNone(server.failure)
        self.assertEqual(
            [request.sub_packets[0].opcode for request in server.requests],
            [
                lobby.OPCODE_SESSION,
                lobby.OPCODE_GET_CHARACTERS,
                lobby.OPCODE_SELECT_CHARACTER,
            ],
        )


class PhaseCTests(ClientTestCase):
    def test_phase_c_reaches_zone_in_evidence_after_the_lobby_leg(self) -> None:
        lobby_server = self.start(FakeLobbyServer)
        world_server = self.start(FakeWorldServer)
        result = self.make_client(FakeAuth()).run_world_leg()

        self.assertIsNone(lobby_server.failure)
        self.assertIsNone(world_server.failure)
        self.assertTrue(result.ok, result.detail)
        self.assertEqual(
            self.dialer.calls,
            [
                (LOBBY_TARGET.host, LOBBY_TARGET.port),
                (CONFIRMED_WORLD_HOST, CONFIRMED_WORLD_PORT),
            ],
        )
        self.assertEqual(
            world_server.opcodes(),
            [
                None,
                world.MAP_CLIENT_OPCODE_LOGIN,
                world.MAP_CLIENT_OPCODE_ZONE_IN_COMPLETE,
            ],
        )
        # The session-ID frame carries the lobby's admission credential; Login and
        # zone-in carry the character id world admitted, which is what world's
        # source validator checks them against.
        self.assertEqual(
            world_server.session_id_credential(), CONFIRMED_ADMISSION_CREDENTIAL
        )
        self.assertEqual(
            world_server.game_message_source_ids(),
            [CONFIRMED_CHARACTER_ID, CONFIRMED_CHARACTER_ID],
        )
        self.assertEqual(result.region_id, 0x67)
        self.assertEqual(result.zone_id, 0x96)
        self.assertEqual(result.character_id, CONFIRMED_CHARACTER_ID)

    def test_phase_c_dials_nothing_when_the_session_mint_fails(self) -> None:
        result = self.make_client(FakeAuth(fail=True)).run_world_leg()

        self.assertFalse(result.ok)
        self.assertTrue(result.detail.startswith("phase b:"), result.detail)
        self.assertEqual(self.dialer.calls, [])

    def test_phase_c_does_not_dial_the_world_when_the_lobby_rejects(self) -> None:
        # Only a lobby peer is registered: a world dial would be refused, but
        # the dial record is what proves the short-circuit rather than the error.
        self.start(FakeLobbyServer, mode="session_error")
        result = self.make_client(FakeAuth()).run_world_leg()

        self.assertFalse(result.ok)
        self.assertTrue(result.detail.startswith("phase b:"), result.detail)
        self.assertEqual(self.dialer.calls, [(LOBBY_TARGET.host, LOBBY_TARGET.port)])


class CredentialRedactionTests(ClientTestCase):
    def emitted(self, result: client.PhaseResult) -> str:
        return "\n".join([*self.log_lines, result.detail])

    def test_password_never_reaches_a_log_line_or_a_detail(self) -> None:
        result = self.make_client(FakeAuth(echo_password=True)).run_lobby_leg()

        self.assertFalse(result.ok)
        self.assertNotIn(PASSWORD, self.emitted(result))
        self.assertIn(client.REDACTION, result.detail)

    def test_session_id_never_reaches_a_log_line_or_a_detail(self) -> None:
        self.start(
            FakeLobbyServer,
            mode="session_error",
            error_message=f"token {SUPPLIED_SESSION_ID} expired",
        )
        result = self.make_client(
            FakeAuth(), password=None, session_id=SUPPLIED_SESSION_ID
        ).run_lobby_leg()

        self.assertFalse(result.ok)
        self.assertNotIn(SUPPLIED_SESSION_ID, self.emitted(result))
        self.assertIn(client.REDACTION, result.detail)


if __name__ == "__main__":
    unittest.main()
