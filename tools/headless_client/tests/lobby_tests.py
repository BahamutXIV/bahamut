from __future__ import annotations

import socket
import struct
import sys
import threading
import unittest

from tools.headless_client import crypto, lobby, packets

sys.dont_write_bytecode = True

# Expected byte strings below are hand-derived from the C++ layouts in
# src/lobby/packets/ (they are not machine-generated vectors), except GOLDEN_*,
# which comes from the C++ crypto implementation itself and is the
# same vector tools/headless_client/tests/crypto_tests.py pins.
GOLDEN_TICKET_PHRASE = "Test Ticket Phrase"
GOLDEN_CLIENT_NUMBER = 0x12345678
GOLDEN_PLAINTEXT = bytes.fromhex("0102030405060708f1f2f3f4f5f6f7f8")
GOLDEN_CIPHERTEXT = bytes.fromhex("dbcac600d8a88bcd5a7df09ffbb4d456")

TICKET_PHRASE = "Test Ticket Phrase"
CLIENT_NUMBER = 1

# Field sizes the response fixtures below are laid out with, spelled as
# literals from the C++ header rather than read from lobby.py: a fixture built
# from the module under test would follow it wherever it drifted.
FIXTURE_ACCOUNT_NAME_SIZE = 0x40
FIXTURE_CHARACTER_NAME_SIZE = 0x20
FIXTURE_CHARACTER_WORLD_NAME_SIZE = 0x0E
FIXTURE_CHARACTER_ENTRY_SIZE = 0x1D0
FIXTURE_SESSION_TOKEN_CONFIRM_SIZE = 0x42
FIXTURE_WORLD_ADDRESS_SIZE = 0x38
FIXTURE_TICKET_PHRASE_SIZE = 0x40


def test_key() -> bytes:
    return crypto.derive_key(TICKET_PHRASE, CLIENT_NUMBER)


def lobby_response_sub_packet(opcode: int, payload: bytes) -> packets.SubPacket:
    """Server-side response shape: lobby actor id in both id fields."""
    return packets.make_game_message_sub_packet(
        opcode, lobby.LOBBY_ACTOR_ID, target_id=lobby.LOBBY_ACTOR_ID, payload=payload
    )


def list_header(sequence: int, list_tracker: int, count: int) -> bytes:
    return struct.pack("<QBIBH", sequence, list_tracker, count, 0, 0)


def account_list_payload(sequence: int, accounts: list[tuple[int, str]]) -> bytes:
    payload = bytearray(
        struct.pack("<QBBBBI", sequence, 1, len(accounts), 0x02, 0x99, 0)
    )
    for account_id, name in accounts:
        payload += struct.pack("<II", account_id, 0)
        payload += name.encode("ascii").ljust(FIXTURE_ACCOUNT_NAME_SIZE, b"\x00")

    return bytes(payload).ljust(0x280, b"\x00")


def character_entry(
    slot: int,
    character_id: int,
    zone_id: int,
    name: str,
    world_name: str,
    appearance: bytes,
    options: int = 0,
) -> bytes:
    entry = bytearray(
        struct.pack("<IIBBHI", 0, character_id, slot, options, 0, zone_id)
    )
    if character_id != 0:
        entry += name.encode("ascii").ljust(FIXTURE_CHARACTER_NAME_SIZE, b"\x00")
        entry += world_name.encode("ascii").ljust(
            FIXTURE_CHARACTER_WORLD_NAME_SIZE, b"\x00"
        )
        entry += bytes([len(appearance)]) + appearance

    return bytes(entry).ljust(FIXTURE_CHARACTER_ENTRY_SIZE, b"\x00")


def character_list_pages(sequence: int, entries: list[bytes]) -> list[bytes]:
    """Chunks entries two per subpacket, as the lobby does, and sets bit 0 of
    the list tracker on the final page."""
    pages: list[bytes] = []
    for index in range(0, len(entries), 2):
        chunk = entries[index : index + 2]
        page_number = index // 2
        tracker = 2 * 2 * page_number
        if index + 2 >= len(entries):
            tracker += 1

        payload = bytearray(list_header(sequence, tracker, len(chunk)))
        for entry in chunk:
            payload += entry

        pages.append(bytes(payload).ljust(0x3B0, b"\x00"))

    return pages


def select_character_confirm_payload(
    sequence: int,
    character_id: int,
    session_token: str,
    world_address: str,
    world_port: int,
    ticket: int,
    admission_credential: int | None = None,
) -> bytes:
    if admission_credential is None:
        admission_credential = character_id
    return (
        struct.pack("<QIII", sequence, admission_credential, character_id, 0)
        + session_token.encode("ascii").ljust(
            FIXTURE_SESSION_TOKEN_CONFIRM_SIZE, b"\x00"
        )
        + struct.pack("<H", world_port)
        + world_address.encode("ascii").ljust(FIXTURE_WORLD_ADDRESS_SIZE, b"\x00")
        + struct.pack("<Q", ticket)
    )


def error_payload(
    sequence: int, error_code: int, status_code: int, text_id: int, message: str
) -> bytes:
    body = struct.pack("<QIII", sequence, error_code, status_code, text_id)
    return (body + message.encode("ascii")).ljust(0x210, b"\x00")


def encrypted_response(key: bytes, sub_packets: list[packets.SubPacket]) -> bytes:
    packet = packets.make_base_packet(
        packets.CONNECTION_TYPE_ZONE, sub_packets, is_authenticated=True
    )
    packet.payload = lobby.encrypt_secure_envelope(key, packet.payload)
    return packet.to_bytes()


def acknowledgement_bytes(key: bytes) -> bytes:
    body = lobby.SECURE_ACKNOWLEDGEMENT_MARKER.ljust(0x280, b"\x00")
    sub_packet = packets.make_direct_sub_packet(
        0x0001, lobby.LOBBY_ACTOR_ID, payload=body
    )
    packet = packets.make_base_packet(packets.CONNECTION_TYPE_ZONE, [sub_packet])
    packet.payload = lobby.encrypt_secure_envelope(key, packet.payload)
    return packet.to_bytes()


class SecurityHandshakeTests(unittest.TestCase):
    def test_layout_matches_expected_bytes(self) -> None:
        raw = lobby.build_security_handshake_packet("Ticket", 0x11223344)

        self.assertEqual(len(raw), 0x288)
        self.assertEqual(
            raw[:0x10],
            bytes.fromhex("00000000")
            + bytes.fromhex("8802")
            + bytes.fromhex("0000")
            + bytes(8),
        )
        self.assertEqual(raw[0x10 + 0x34 : 0x10 + 0x34 + 6], b"Ticket")
        self.assertEqual(raw[0x10 + 0x74 : 0x10 + 0x78], bytes.fromhex("44332211"))
        # Everything outside the ticket phrase and client number stays zero.
        blanked = bytearray(raw)
        blanked[0x10 + 0x34 : 0x10 + 0x34 + 6] = bytes(6)
        blanked[0x10 + 0x74 : 0x10 + 0x78] = bytes(4)
        self.assertEqual(bytes(blanked[0x10:]), bytes(0x278))

    def test_phrase_without_the_marker_is_refused(self) -> None:
        with self.assertRaisesRegex(lobby.LobbyError, "marker"):
            lobby.build_security_handshake_packet("no marker here", 1)

    def test_empty_phrase_is_refused(self) -> None:
        with self.assertRaisesRegex(lobby.LobbyError, "marker"):
            lobby.build_security_handshake_packet("", 1)

    def test_long_phrase_is_truncated_to_the_field(self) -> None:
        raw = lobby.build_security_handshake_packet("T" * 100, 1)
        ticket = raw[0x10 + 0x34 : 0x10 + 0x34 + FIXTURE_TICKET_PHRASE_SIZE]
        self.assertEqual(ticket, b"T" * FIXTURE_TICKET_PHRASE_SIZE)
        self.assertEqual(raw[0x10 + 0x74 : 0x10 + 0x78], bytes.fromhex("01000000"))
        # The overflow must not run past the client number into the tail.
        self.assertEqual(raw[0x10 + 0x78 : 0x10 + 0x98], bytes(0x20))


class SecureEnvelopeTests(unittest.TestCase):
    def test_headers_stay_plaintext_and_bodies_change(self) -> None:
        first = packets.make_direct_sub_packet(0x0001, 0x11223344, payload=b"01234567")
        second = packets.make_game_message_sub_packet(
            0x0002, 0x55667788, payload=b"abcdefgh"
        )
        payload = first.to_bytes() + second.to_bytes()
        encrypted = lobby.encrypt_secure_envelope(test_key(), payload)

        self.assertEqual(len(encrypted), len(payload))
        # Subpacket headers survive verbatim. Only the bodies after each
        # 0x10-byte header are transformed.
        self.assertEqual(encrypted[0:0x10], payload[0:0x10])
        self.assertEqual(encrypted[0x18:0x28], payload[0x18:0x28])
        self.assertNotEqual(encrypted[0x10:0x18], payload[0x10:0x18])
        self.assertNotEqual(encrypted[0x28:], payload[0x28:])

    def test_game_message_header_is_encrypted_as_body(self) -> None:
        # The game message header sits inside the subpacket body, so unlike the
        # subpacket header it does get transformed.
        sub_packet = packets.make_game_message_sub_packet(
            0x0005, 0, payload=b"12345678"
        )
        payload = sub_packet.to_bytes()
        encrypted = lobby.encrypt_secure_envelope(test_key(), payload)
        self.assertNotEqual(encrypted[0x10:0x20], payload[0x10:0x20])

    def test_body_matches_the_cpp_golden_ciphertext(self) -> None:
        key = crypto.derive_key(GOLDEN_TICKET_PHRASE, GOLDEN_CLIENT_NUMBER)
        sub_packet = packets.make_direct_sub_packet(0x0001, 0, payload=GOLDEN_PLAINTEXT)
        encrypted = lobby.encrypt_secure_envelope(key, sub_packet.to_bytes())
        self.assertEqual(encrypted[0x10:], GOLDEN_CIPHERTEXT)

    def test_round_trips_a_multi_subpacket_payload(self) -> None:
        payload = (
            packets.make_direct_sub_packet(0x0001, 1, payload=b"aaaaaaaa").to_bytes()
            + packets.make_game_message_sub_packet(
                0x0003, 2, payload=b"bbbbbbbb"
            ).to_bytes()
        )
        key = test_key()
        self.assertEqual(
            lobby.decrypt_secure_envelope(
                key, lobby.encrypt_secure_envelope(key, payload)
            ),
            payload,
        )

    def test_subpacket_size_beyond_the_payload_is_refused(self) -> None:
        payload = bytearray(
            packets.make_direct_sub_packet(0x0001, 1, payload=b"aaaaaaaa").to_bytes()
        )
        struct.pack_into("<H", payload, 0, 0x40)
        with self.assertRaisesRegex(lobby.LobbyError, "size out of range"):
            lobby.encrypt_secure_envelope(test_key(), bytes(payload))

    def test_trailing_bytes_shorter_than_a_header_are_refused(self) -> None:
        payload = packets.make_direct_sub_packet(
            0x0001, 1, payload=b"aaaaaaaa"
        ).to_bytes()
        with self.assertRaisesRegex(lobby.LobbyError, "not a subpacket"):
            lobby.encrypt_secure_envelope(test_key(), payload + b"\x00\x00")


class RequestBuilderTests(unittest.TestCase):
    def test_session_packet_matches_expected_bytes(self) -> None:
        expected = (
            bytes.fromhex(
                "9000"
                "0300"
                "00000000"
                "00000000"
                "00000000"
                "1400"
                "0500"
                "00000000"
                "0d0c0b0a"
                "00000000"
                "0100000000000000"
                "00000000"
                "00000000"
            )
            + b"token".ljust(0x40, b"\x00")
            + b"1.23b".ljust(0x20, b"\x00")
        )
        raw = lobby.build_session_packet(1, "token", "1.23b", 0x0A0B0C0D).to_bytes()
        self.assertEqual(raw, expected)

    def test_get_characters_packet_matches_expected_bytes(self) -> None:
        expected = bytes.fromhex(
            "2000030000000000000000000000000014000300000000000000000000000000"
        )
        self.assertEqual(lobby.build_get_characters_packet().to_bytes(), expected)

    def test_select_character_packet_matches_expected_bytes(self) -> None:
        expected = bytes.fromhex(
            "3800"
            "0300"
            "00000000"
            "00000000"
            "00000000"
            "1400"
            "0400"
            "00000000"
            "00000000"
            "00000000"
            "0200000000000000"
            "cdab3412"
            "00000000"
            "0100000000000000"
        )
        raw = lobby.build_select_character_packet(2, 0x1234ABCD).to_bytes()
        self.assertEqual(raw, expected)

    def test_session_token_longer_than_the_field_is_refused(self) -> None:
        with self.assertRaisesRegex(lobby.LobbyError, "exceeds its 64-byte field"):
            lobby.build_session_packet(1, "x" * 65, "1.23b")

    def test_encrypted_request_keeps_a_plaintext_base_header(self) -> None:
        key = test_key()
        sub_packet = lobby.build_session_packet(1, "token", "1.23b")
        raw = lobby.build_encrypted_request_bytes(key, [sub_packet])

        self.assertEqual(len(raw), packets.BASE_PACKET_HEADER_SIZE + 0x90)
        header = struct.unpack_from("<BBHHHQ", raw, 0)
        self.assertEqual(header[0], 1)
        self.assertEqual(header[2], packets.CONNECTION_TYPE_ZONE)
        self.assertEqual(header[3], len(raw))
        self.assertEqual(header[4], 1)
        # The subpacket header is readable in the clear. The body is not.
        self.assertEqual(raw[0x10:0x20], sub_packet.to_bytes()[0:0x10])
        self.assertNotEqual(raw[0x20:], sub_packet.to_bytes()[0x10:])


class ResponseParseTests(unittest.TestCase):
    def test_account_list_parses_entries(self) -> None:
        # Two entries: a wrong name-field width shows up as a misaligned second
        # entry, which a single-entry fixture would hide.
        sub_packet = lobby_response_sub_packet(
            lobby.OPCODE_ACCOUNT_LIST,
            account_list_payload(7, [(11, "FirstAccount"), (12, "SecondAccount")]),
        )
        page = lobby.parse_account_list_page(sub_packet)

        self.assertEqual(page.sequence, 7)
        self.assertEqual(page.list_tracker, 1)
        self.assertEqual(
            page.accounts,
            [
                lobby.AccountListEntry(11, "FirstAccount"),
                lobby.AccountListEntry(12, "SecondAccount"),
            ],
        )

    def test_wrong_opcode_is_refused(self) -> None:
        sub_packet = lobby_response_sub_packet(lobby.OPCODE_WORLD_LIST, bytes(0x210))
        with self.assertRaisesRegex(lobby.LobbyError, "expected opcode 0x000C"):
            lobby.parse_account_list_page(sub_packet)

    def test_character_list_pages_accumulate_and_skip_filler_slots(self) -> None:
        entries = [
            character_entry(0, 0x100, 0x0E, "Alpha One", "Bahamut", b"\x01\x02\x03"),
            character_entry(1, 0x200, 0x0F, "Beta Two", "Bahamut", b"\x04"),
            character_entry(
                2, 0x300, 0x10, "Gamma Three", "Bahamut", b"", options=0x0A
            ),
            # New-character filler slot: id 0 and no name/appearance fields.
            character_entry(3, 0, 0, "", "", b""),
        ]
        pages = character_list_pages(9, entries)
        self.assertEqual(len(pages), 2)

        characters: list[lobby.CharacterListEntry] = []
        for payload in pages:
            page = lobby.parse_character_list_page(
                lobby_response_sub_packet(lobby.OPCODE_CHARACTER_LIST, payload)
            )
            characters.extend(page.characters)

        self.assertEqual([entry.id for entry in characters], [0x100, 0x200, 0x300])
        self.assertEqual(characters[0].name, "Alpha One")
        self.assertEqual(characters[0].world_name, "Bahamut")
        self.assertEqual(characters[0].current_zone_id, 0x0E)
        self.assertEqual(characters[0].appearance_data, b"\x01\x02\x03")
        self.assertTrue(characters[2].is_legacy)
        self.assertTrue(characters[2].rename_required)

    def test_select_character_confirm_parses_fields(self) -> None:
        payload = select_character_confirm_payload(
            3, 0x2A, "session-token", "127.0.0.1", 54992, 0x99, 0xBADC0DE
        )
        self.assertEqual(len(payload), lobby.SELECT_CHARACTER_CONFIRM_PAYLOAD_SIZE)
        confirm = lobby.parse_select_character_confirm(
            lobby_response_sub_packet(lobby.OPCODE_SELECT_CHARACTER_CONFIRM, payload)
        )

        self.assertEqual(confirm.sequence, 3)
        # The credential and the character id are adjacent u32 fields; a parser
        # that reads the wrong one would still see a plausible id.
        self.assertEqual(confirm.admission_credential, 0xBADC0DE)
        self.assertEqual(confirm.character_id, 0x2A)
        self.assertEqual(confirm.session_token, "session-token")
        self.assertEqual(confirm.world_address, "127.0.0.1")
        self.assertEqual(confirm.world_port, 54992)
        self.assertEqual(confirm.select_character_ticket, 0x99)

    def test_truncated_confirm_is_refused(self) -> None:
        payload = select_character_confirm_payload(
            3, 0x2A, "session-token", "127.0.0.1", 54992, 0x99
        )
        sub_packet = lobby_response_sub_packet(
            lobby.OPCODE_SELECT_CHARACTER_CONFIRM, payload[:-8]
        )
        with self.assertRaisesRegex(lobby.LobbyError, "confirm payload truncated"):
            lobby.parse_select_character_confirm(sub_packet)

    def test_error_packet_parses_message(self) -> None:
        sub_packet = lobby_response_sub_packet(
            lobby.OPCODE_ERROR, error_payload(1, 0x2000, 0x30, 0, "session expired")
        )
        parsed = lobby.parse_error_packet(sub_packet)

        self.assertEqual(parsed.error_code, 0x2000)
        self.assertEqual(parsed.status_code, 0x30)
        self.assertEqual(parsed.message, "session expired")


class AcknowledgementTests(unittest.TestCase):
    def test_marker_is_recovered_with_the_matching_key(self) -> None:
        key = test_key()
        # Self-built fixture: the encrypted template bytes are not externally
        # sourced, so this covers the envelope handling, not the retail blob.
        lobby.validate_secure_acknowledgement(acknowledgement_bytes(key), key)

    def test_wrong_key_is_reported(self) -> None:
        acknowledgement = acknowledgement_bytes(test_key())
        other_key = crypto.derive_key(TICKET_PHRASE, CLIENT_NUMBER + 1)
        with self.assertRaisesRegex(lobby.LobbyError, "missing expected marker"):
            lobby.validate_secure_acknowledgement(acknowledgement, other_key)

    def test_wrong_size_is_reported(self) -> None:
        acknowledgement = acknowledgement_bytes(test_key())
        with self.assertRaisesRegex(lobby.LobbyError, "unexpected size"):
            lobby.validate_secure_acknowledgement(acknowledgement[:-8], test_key())


class FakeLobby:
    """Scripts the server half of the conversation over a socketpair."""

    def __init__(
        self, connection: socket.socket, error_on_session: bool = False
    ) -> None:
        self.connection = connection
        self.error_on_session = error_on_session
        self.requests: list[packets.BasePacket] = []
        self.failure: BaseException | None = None
        self.key = test_key()

    def _read_request(self) -> packets.BasePacket:
        header = lobby.receive_exact(self.connection, packets.BASE_PACKET_HEADER_SIZE)
        body = lobby.receive_exact(self.connection, packets.remaining_body_size(header))
        packet = packets.parse_base_packet(
            header + lobby.decrypt_secure_envelope(self.key, body)
        )
        self.requests.append(packet)
        return packet

    def run(self) -> None:
        try:
            self._run()
        except BaseException as error:  # surfaced by the test thread join
            self.failure = error

    def _run(self) -> None:
        handshake = lobby.receive_exact(
            self.connection, lobby.SECURITY_HANDSHAKE_PACKET_SIZE
        )
        assert handshake[0x10 + 0x34] == lobby.SECURITY_HANDSHAKE_TICKET_MARKER
        self.connection.sendall(acknowledgement_bytes(self.key))

        self._read_request()
        if self.error_on_session:
            self.connection.sendall(
                encrypted_response(
                    self.key,
                    [
                        lobby_response_sub_packet(
                            lobby.OPCODE_ERROR,
                            error_payload(1, 0x2000, 0x30, 0, "session expired"),
                        )
                    ],
                )
            )
            return

        self.connection.sendall(
            encrypted_response(
                self.key,
                [
                    lobby_response_sub_packet(
                        lobby.OPCODE_ACCOUNT_LIST,
                        account_list_payload(1, [(11, "Tester")]),
                    )
                ],
            )
        )

        self._read_request()
        for opcode in (
            lobby.OPCODE_WORLD_LIST,
            lobby.OPCODE_IMPORT_LIST,
            lobby.OPCODE_RETAINER_LIST,
        ):
            self.connection.sendall(
                encrypted_response(
                    self.key,
                    [lobby_response_sub_packet(opcode, bytes(0x210))],
                )
            )

        entries = [
            character_entry(0, 0x100, 0x0E, "Alpha One", "Bahamut", b"\x01"),
            character_entry(1, 0x200, 0x0F, "Beta Two", "Bahamut", b"\x02"),
            character_entry(2, 0, 0, "", "", b""),
        ]
        self.connection.sendall(
            encrypted_response(
                self.key,
                [
                    lobby_response_sub_packet(lobby.OPCODE_CHARACTER_LIST, payload)
                    for payload in character_list_pages(1, entries)
                ],
            )
        )

        self._read_request()
        self.connection.sendall(
            encrypted_response(
                self.key,
                [
                    lobby_response_sub_packet(
                        lobby.OPCODE_SELECT_CHARACTER_CONFIRM,
                        select_character_confirm_payload(
                            1, 0x100, "world-token", "127.0.0.1", 54992, 1
                        ),
                    )
                ],
            )
        )


class RunLobbyLegTests(unittest.TestCase):
    def start(self, error_on_session: bool = False) -> tuple[socket.socket, FakeLobby]:
        client, server = socket.socketpair()
        self.addCleanup(client.close)
        self.addCleanup(server.close)
        client.settimeout(10.0)
        server.settimeout(10.0)

        fake = FakeLobby(server, error_on_session)
        thread = threading.Thread(target=fake.run, daemon=True)
        thread.start()
        self.addCleanup(thread.join, 10.0)
        return client, fake

    def test_returns_the_parsed_confirmation(self) -> None:
        client, fake = self.start()
        confirm = lobby.run_lobby_leg(client, "session-id", timeout=10.0)

        self.assertIsNone(fake.failure)
        self.assertEqual(confirm.character_id, 0x100)
        self.assertEqual(confirm.world_address, "127.0.0.1")
        self.assertEqual(confirm.world_port, 54992)
        self.assertEqual(confirm.session_token, "world-token")

        self.assertEqual(
            [request.sub_packets[0].opcode for request in fake.requests],
            [
                lobby.OPCODE_SESSION,
                lobby.OPCODE_GET_CHARACTERS,
                lobby.OPCODE_SELECT_CHARACTER,
            ],
        )
        session_payload = fake.requests[0].sub_packets[0].payload
        self.assertEqual(session_payload[0x10:0x1A], b"session-id")
        self.assertEqual(
            struct.unpack_from("<I", fake.requests[2].sub_packets[0].payload, 8)[0],
            0x100,
        )

    def test_session_error_response_is_reported(self) -> None:
        client, _ = self.start(error_on_session=True)
        with self.assertRaisesRegex(
            lobby.LobbyError, "session rejected: session expired"
        ):
            lobby.run_lobby_leg(client, "session-id", timeout=10.0)


if __name__ == "__main__":
    unittest.main()
