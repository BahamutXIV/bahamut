"""Lobby leg of the headless client: handshake, secure envelope, character select.

Layouts mirror src/lobby/packets/ and the envelope mirrors
TransformSecurePayload in src/lobby/lobby_packet_processor.cpp. The client
reimplements them rather than linking the server code, so a one-sided change
fails the offline tests instead of passing unnoticed.
"""

from __future__ import annotations

import socket
import struct
from dataclasses import dataclass, field

from . import crypto, packets

SECURITY_HANDSHAKE_PACKET_SIZE = 0x288
SECURITY_HANDSHAKE_PAYLOAD_SIZE = (
    SECURITY_HANDSHAKE_PACKET_SIZE - packets.BASE_PACKET_HEADER_SIZE
)
SECURITY_HANDSHAKE_TICKET_OFFSET = 0x34
SECURITY_HANDSHAKE_TICKET_SIZE = 0x40
SECURITY_HANDSHAKE_CLIENT_NUMBER_OFFSET = (
    SECURITY_HANDSHAKE_TICKET_OFFSET + SECURITY_HANDSHAKE_TICKET_SIZE
)
SECURITY_HANDSHAKE_TICKET_MARKER = ord("T")

SECURE_ACKNOWLEDGEMENT_PACKET_SIZE = 0x2A0
# Fixed callback-object string inside the retail acknowledgement template
# (src/lobby/session/secure_acknowledgement.cpp): it only reappears when the
# decrypt key is the one the lobby used.
SECURE_ACKNOWLEDGEMENT_MARKER = b"createCallbackObject"

LOBBY_ACTOR_ID = 0xE0006868

OPCODE_ERROR = 0x0002
OPCODE_GET_CHARACTERS = 0x0003
OPCODE_SELECT_CHARACTER = 0x0004
OPCODE_SESSION = 0x0005
OPCODE_ACCOUNT_LIST = 0x000C
OPCODE_CHARACTER_LIST = 0x000D
OPCODE_SELECT_CHARACTER_CONFIRM = 0x000F
OPCODE_WORLD_LIST = 0x0015
OPCODE_IMPORT_LIST = 0x0016
OPCODE_RETAINER_LIST = 0x0017

GET_CHARACTERS_RESPONSE_ORDER = (
    OPCODE_WORLD_LIST,
    OPCODE_IMPORT_LIST,
    OPCODE_RETAINER_LIST,
    OPCODE_CHARACTER_LIST,
)

SESSION_PAYLOAD_SIZE = 0x70
SESSION_TOKEN_SIZE = 0x40
SESSION_VERSION_SIZE = 0x20

SELECT_CHARACTER_PAYLOAD_SIZE = 0x18
SELECT_CHARACTER_CONFIRM_PAYLOAD_SIZE = 0x98

ACCOUNT_NAME_SIZE = 0x40
CHARACTER_NAME_SIZE = 0x20
CHARACTER_WORLD_NAME_SIZE = 0x0E
CHARACTER_LIST_ENTRY_SIZE = 0x1D0
SESSION_TOKEN_CONFIRM_SIZE = 0x42
WORLD_ADDRESS_SIZE = 0x38

DEFAULT_TICKET_PHRASE = "Test Ticket Phrase"
DEFAULT_CLIENT_NUMBER = 1
CLIENT_VERSION = "1.23b"


class LobbyError(Exception):
    """The lobby conversation cannot continue."""


@dataclass(frozen=True)
class AccountListEntry:
    id: int
    name: str


@dataclass
class CharacterListEntry:
    id: int
    current_zone_id: int
    name: str
    world_name: str
    is_legacy: bool = False
    rename_required: bool = False
    appearance_data: bytes = b""


@dataclass
class ListPage:
    sequence: int = 0
    list_tracker: int = 0
    accounts: list[AccountListEntry] = field(default_factory=list)
    characters: list[CharacterListEntry] = field(default_factory=list)


@dataclass(frozen=True)
class SelectCharacterConfirm:
    sequence: int
    # The world session-ID frame carries the credential; admission resolves it to the
    # character id, which every game message after the session-ID frame carries.
    admission_credential: int
    character_id: int
    session_token: str
    world_address: str
    world_port: int
    select_character_ticket: int


@dataclass(frozen=True)
class LobbyErrorPacket:
    sequence: int
    error_code: int
    status_code: int
    text_id: int
    message: str


class _Reader:
    def __init__(self, data: bytes) -> None:
        self._data = data
        self._offset = 0

    @property
    def position(self) -> int:
        return self._offset

    @property
    def remaining(self) -> int:
        return len(self._data) - self._offset

    def read(self, count: int) -> bytes:
        if count > self.remaining:
            raise LobbyError("payload truncated")

        chunk = self._data[self._offset : self._offset + count]
        self._offset += count
        return chunk

    def read_uint8(self) -> int:
        return self.read(1)[0]

    def read_uint16(self) -> int:
        return struct.unpack("<H", self.read(2))[0]

    def read_uint32(self) -> int:
        return struct.unpack("<I", self.read(4))[0]

    def read_uint64(self) -> int:
        return struct.unpack("<Q", self.read(8))[0]

    def read_seven_bit_encoded_uint32(self) -> int:
        value = 0
        shift = 0
        while True:
            byte = self.read_uint8()
            value |= (byte & 0x7F) << shift
            if (byte & 0x80) == 0:
                return value

            shift += 7
            if shift >= 32:
                raise LobbyError("seven-bit length prefix overflowed 32 bits")


def _decode_null_trimmed_ascii(data: bytes) -> str:
    trimmed = data.strip(b"\x00")
    if any(byte > 0x7F for byte in trimmed):
        raise LobbyError("field is not ASCII")

    return trimmed.decode("ascii")


def _padded_ascii(value: str, size: int) -> bytes:
    encoded = value.encode("ascii", errors="strict")
    if len(encoded) > size:
        raise LobbyError(f"value exceeds its {size}-byte field")

    return encoded.ljust(size, b"\x00")


def build_security_handshake_packet(ticket_phrase: str, client_number: int) -> bytes:
    """The lobby rejects a phrase whose first byte is not the marker, so a
    packet built from one could never be accepted: fail here rather than emit
    bytes guaranteed to be refused on the wire."""
    encoded = ticket_phrase.encode("ascii", errors="strict")
    if not encoded or encoded[0] != SECURITY_HANDSHAKE_TICKET_MARKER:
        raise LobbyError("ticket phrase must start with the 'T' marker")

    header = struct.pack(
        "<BBHHHQ",
        0,
        0,
        packets.CONNECTION_TYPE_UNKNOWN,
        SECURITY_HANDSHAKE_PACKET_SIZE,
        0,
        0,
    )

    payload = bytearray(SECURITY_HANDSHAKE_PAYLOAD_SIZE)
    ticket = encoded[:SECURITY_HANDSHAKE_TICKET_SIZE]
    payload[
        SECURITY_HANDSHAKE_TICKET_OFFSET : SECURITY_HANDSHAKE_TICKET_OFFSET
        + len(ticket)
    ] = ticket
    struct.pack_into(
        "<I",
        payload,
        SECURITY_HANDSHAKE_CLIENT_NUMBER_OFFSET,
        client_number & 0xFFFFFFFF,
    )

    return header + bytes(payload)


def transform_secure_payload(key: bytes, payload: bytes, encrypt: bool) -> bytes:
    """Walks the subpacket stream, transforming BODIES ONLY.

    Subpacket headers stay plaintext: the reader on either side needs the size
    field to find the next subpacket before it can decrypt anything.
    """
    result = bytearray(payload)
    offset = 0
    while offset < len(result):
        if offset + packets.SUB_PACKET_HEADER_SIZE > len(result):
            raise LobbyError("secure envelope: trailing bytes are not a subpacket")

        size = struct.unpack_from("<H", result, offset)[0]
        if size < packets.SUB_PACKET_HEADER_SIZE or offset + size > len(result):
            raise LobbyError("secure envelope: subpacket size out of range")

        body_start = offset + packets.SUB_PACKET_HEADER_SIZE
        body_end = offset + size
        body = bytes(result[body_start:body_end])
        result[body_start:body_end] = (
            crypto.encrypt_blocks(key, body)
            if encrypt
            else crypto.decrypt_blocks(key, body)
        )
        offset += size

    return bytes(result)


def encrypt_secure_envelope(key: bytes, payload: bytes) -> bytes:
    return transform_secure_payload(key, payload, True)


def decrypt_secure_envelope(key: bytes, payload: bytes) -> bytes:
    return transform_secure_payload(key, payload, False)


def build_encrypted_request_bytes(
    key: bytes,
    sub_packets: list[packets.SubPacket],
    timestamp: int = 0,
) -> bytes:
    packet = packets.make_base_packet(
        packets.CONNECTION_TYPE_ZONE,
        sub_packets,
        is_authenticated=True,
        timestamp=timestamp,
    )
    packet.payload = encrypt_secure_envelope(key, packet.payload)
    return packet.to_bytes()


def build_session_packet(
    sequence: int,
    session: str,
    version: str,
    timestamp: int = 0,
) -> packets.SubPacket:
    payload = (
        struct.pack("<QII", sequence, 0, 0)
        + _padded_ascii(session, SESSION_TOKEN_SIZE)
        + _padded_ascii(version, SESSION_VERSION_SIZE)
    )
    return packets.make_game_message_sub_packet(
        OPCODE_SESSION, 0, payload=payload, timestamp=timestamp
    )


def build_get_characters_packet(timestamp: int = 0) -> packets.SubPacket:
    # The lobby's handler reads no request payload fields, so this carries none.
    return packets.make_game_message_sub_packet(
        OPCODE_GET_CHARACTERS, 0, timestamp=timestamp
    )


def build_select_character_packet(
    sequence: int,
    character_id: int,
    unknown_id: int = 0,
    ticket: int = 1,
    timestamp: int = 0,
) -> packets.SubPacket:
    payload = struct.pack("<QIIQ", sequence, character_id, unknown_id, ticket)
    return packets.make_game_message_sub_packet(
        OPCODE_SELECT_CHARACTER, 0, payload=payload, timestamp=timestamp
    )


def _require_opcode(sub_packet: packets.SubPacket, opcode: int) -> None:
    if sub_packet.opcode != opcode:
        raise LobbyError(f"expected opcode 0x{opcode:04X}, saw {sub_packet.opcode!r}")


def _parse_list_header(reader: _Reader) -> tuple[int, int, int]:
    sequence = reader.read_uint64()
    list_tracker = reader.read_uint8()
    count = reader.read_uint32()
    reader.read_uint8()
    reader.read_uint16()
    return sequence, list_tracker, count


def parse_account_list_page(sub_packet: packets.SubPacket) -> ListPage:
    _require_opcode(sub_packet, OPCODE_ACCOUNT_LIST)

    reader = _Reader(sub_packet.payload)
    # The count is one byte here, followed by the region byte, an unknown byte
    # and a zero dword.
    sequence = reader.read_uint64()
    list_tracker = reader.read_uint8()
    count = reader.read_uint8()
    reader.read_uint8()
    reader.read_uint8()
    reader.read_uint32()
    page = ListPage(sequence=sequence, list_tracker=list_tracker)
    for _ in range(count):
        account_id = reader.read_uint32()
        reader.read_uint32()
        name = _decode_null_trimmed_ascii(reader.read(ACCOUNT_NAME_SIZE))
        page.accounts.append(AccountListEntry(account_id, name))

    return page


def parse_character_list_page(sub_packet: packets.SubPacket) -> ListPage:
    """Skips empty new-character filler slots (id == 0) so callers see only
    real characters, matching the server-side parser."""
    _require_opcode(sub_packet, OPCODE_CHARACTER_LIST)

    reader = _Reader(sub_packet.payload)
    sequence, list_tracker, count = _parse_list_header(reader)
    page = ListPage(sequence=sequence, list_tracker=list_tracker)

    for _ in range(count):
        entry_start = reader.position
        reader.read_uint32()
        character_id = reader.read_uint32()
        reader.read_uint8()
        options = reader.read_uint8()
        reader.read_uint16()
        zone_id = reader.read_uint32()

        if character_id != 0:
            name = _decode_null_trimmed_ascii(reader.read(CHARACTER_NAME_SIZE))
            world_name = _decode_null_trimmed_ascii(
                reader.read(CHARACTER_WORLD_NAME_SIZE)
            )
            appearance = reader.read(reader.read_seven_bit_encoded_uint32())
            page.characters.append(
                CharacterListEntry(
                    id=character_id,
                    current_zone_id=zone_id,
                    name=name,
                    world_name=world_name,
                    is_legacy=(options & 0x08) != 0,
                    rename_required=(options & 0x02) != 0,
                    appearance_data=appearance,
                )
            )

        consumed = reader.position - entry_start
        if consumed > CHARACTER_LIST_ENTRY_SIZE:
            raise LobbyError("character list entry overran its slot")

        reader.read(CHARACTER_LIST_ENTRY_SIZE - consumed)

    return page


def parse_select_character_confirm(
    sub_packet: packets.SubPacket,
) -> SelectCharacterConfirm:
    _require_opcode(sub_packet, OPCODE_SELECT_CHARACTER_CONFIRM)
    if len(sub_packet.payload) < SELECT_CHARACTER_CONFIRM_PAYLOAD_SIZE:
        raise LobbyError("select character confirm payload truncated")

    reader = _Reader(sub_packet.payload)
    sequence = reader.read_uint64()
    admission_credential = reader.read_uint32()
    character_id = reader.read_uint32()
    reader.read_uint32()
    session_token = _decode_null_trimmed_ascii(reader.read(SESSION_TOKEN_CONFIRM_SIZE))
    world_port = reader.read_uint16()
    world_address = _decode_null_trimmed_ascii(reader.read(WORLD_ADDRESS_SIZE))
    ticket = reader.read_uint64()

    return SelectCharacterConfirm(
        sequence=sequence,
        admission_credential=admission_credential,
        character_id=character_id,
        session_token=session_token,
        world_address=world_address,
        world_port=world_port,
        select_character_ticket=ticket,
    )


def parse_error_packet(sub_packet: packets.SubPacket) -> LobbyErrorPacket:
    """The lobby returns this in place of the normal response for an expired
    session or an unavailable character/world selection."""
    _require_opcode(sub_packet, OPCODE_ERROR)

    reader = _Reader(sub_packet.payload)
    sequence = reader.read_uint64()
    error_code = reader.read_uint32()
    status_code = reader.read_uint32()
    text_id = reader.read_uint32()
    message = _decode_null_trimmed_ascii(reader.read(reader.remaining))

    return LobbyErrorPacket(sequence, error_code, status_code, text_id, message)


def receive_exact(connection: socket.socket, count: int) -> bytes:
    return packets.receive_exact(
        connection,
        count,
        lambda received: LobbyError(
            f"connection closed after {received} of {count} bytes"
        ),
    )


def receive_encrypted_base_packet(
    connection: socket.socket, key: bytes
) -> packets.BasePacket:
    header = receive_exact(connection, packets.BASE_PACKET_HEADER_SIZE)
    body = receive_exact(connection, packets.remaining_body_size(header))
    return packets.parse_base_packet(header + decrypt_secure_envelope(key, body))


def validate_secure_acknowledgement(acknowledgement: bytes, key: bytes) -> None:
    if len(acknowledgement) != SECURE_ACKNOWLEDGEMENT_PACKET_SIZE:
        raise LobbyError("acknowledgement has unexpected size")

    decrypted = decrypt_secure_envelope(
        key, acknowledgement[packets.BASE_PACKET_HEADER_SIZE :]
    )
    if SECURE_ACKNOWLEDGEMENT_MARKER not in decrypted:
        raise LobbyError("decrypted acknowledgement missing expected marker")


def perform_secure_handshake(
    connection: socket.socket,
    ticket_phrase: str = DEFAULT_TICKET_PHRASE,
    client_number: int = DEFAULT_CLIENT_NUMBER,
) -> bytes:
    """Sends the handshake, validates the acknowledgement, returns the key."""
    connection.sendall(build_security_handshake_packet(ticket_phrase, client_number))
    acknowledgement = receive_exact(connection, SECURE_ACKNOWLEDGEMENT_PACKET_SIZE)
    key = crypto.derive_key(ticket_phrase, client_number)
    validate_secure_acknowledgement(acknowledgement, key)
    return key


def _first_sub_packet(packet: packets.BasePacket, context: str) -> packets.SubPacket:
    if not packet.sub_packets:
        raise LobbyError(f"{context}: response contained no subpackets")

    sub_packet = packet.sub_packets[0]
    if sub_packet.opcode == OPCODE_ERROR:
        raise LobbyError(
            f"{context} rejected: {parse_error_packet(sub_packet).message}"
        )

    return sub_packet


def run_lobby_leg(
    connection: socket.socket,
    session_id: str,
    ticket_phrase: str = DEFAULT_TICKET_PHRASE,
    client_number: int = DEFAULT_CLIENT_NUMBER,
    version: str = CLIENT_VERSION,
    character_id: int | None = None,
    timeout: float | None = None,
) -> SelectCharacterConfirm:
    """Runs handshake, Session, GetCharacters and SelectCharacter over an
    already-connected socket and returns the parsed confirmation."""
    if timeout is not None:
        connection.settimeout(timeout)

    key = perform_secure_handshake(connection, ticket_phrase, client_number)

    connection.sendall(
        build_encrypted_request_bytes(
            key, [build_session_packet(1, session_id, version)]
        )
    )
    session_response = receive_encrypted_base_packet(connection, key)
    session_sub_packet = _first_sub_packet(session_response, "session")
    if session_sub_packet.opcode != OPCODE_ACCOUNT_LIST:
        raise LobbyError("session: unexpected response opcode")

    # The lobby answers GetCharacters with exactly four base packets in this
    # order, one per list type.
    connection.sendall(
        build_encrypted_request_bytes(key, [build_get_characters_packet()])
    )
    characters: list[CharacterListEntry] = []
    for expected_opcode in GET_CHARACTERS_RESPONSE_ORDER:
        response = receive_encrypted_base_packet(connection, key)
        sub_packet = _first_sub_packet(response, "get characters")
        if sub_packet.opcode != expected_opcode:
            raise LobbyError("get characters response had unexpected opcode ordering")

        if expected_opcode == OPCODE_CHARACTER_LIST:
            for page_packet in response.sub_packets:
                characters.extend(parse_character_list_page(page_packet).characters)

    if character_id is None:
        if not characters:
            raise LobbyError("no characters available for this account")

        character_id = characters[0].id

    # The ticket field is unused server-side (only echoed back in the confirm),
    # so any nonzero value is viable.
    connection.sendall(
        build_encrypted_request_bytes(
            key, [build_select_character_packet(1, character_id)]
        )
    )
    select_response = receive_encrypted_base_packet(connection, key)
    select_sub_packet = _first_sub_packet(select_response, "select character")
    if select_sub_packet.opcode != OPCODE_SELECT_CHARACTER_CONFIRM:
        raise LobbyError("select character response had an unexpected opcode")

    return parse_select_character_confirm(select_sub_packet)
