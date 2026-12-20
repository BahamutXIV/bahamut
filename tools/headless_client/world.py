"""World and map leg of the headless client: session-ID frame, Login, zone-in evidence.

Wire layout mirrors src/world/client_session_admission.cpp and
src/common/protocol/game/{c2s,s2c} login and zone-in packet files; the client
reimplements it rather than linking the server so a one-sided change fails the
offline tests. The world channel is plaintext - the lobby crypto layer does not
apply here.
"""

from __future__ import annotations

import socket
import time
from dataclasses import dataclass
from typing import Iterable, Sequence

from tools.headless_client import packets

SESSION_ID_SUB_PACKET_TYPE = 0x0001
WORLD_HANDSHAKE_SUB_PACKET_TYPE = 0x0002
WORLD_SESSION_READY_SUB_PACKET_TYPE = 0x0007

MAP_CLIENT_OPCODE_LOGIN = 0x0006
MAP_CLIENT_OPCODE_ZONE_IN_COMPLETE = 0x0007
MAP_SERVER_OPCODE_SET_MAP = 0x0005

SESSION_ID_PAYLOAD_SIZE = 0x20
SESSION_ID_OFFSET = 0x04
SESSION_ID_LENGTH = 12

LOGIN_PAYLOAD_SIZE = 0x08
ZONE_IN_COMPLETE_PAYLOAD_SIZE = 0x08
SET_MAP_PAYLOAD_SIZE = 0x10

SET_MAP_FIXED_VALUE = 0x28

# 0xffffffff in 8/8 retail c2s samples, and the payload timestamp repeats the
# game message header timestamp; both defaults below follow those captures.
ZONE_IN_COMPLETE_UNKNOWN = -1

DEFAULT_LANGUAGE_CODE = 1
DEFAULT_WORLD_TIMEOUT_SECONDS = 10.0
MAX_ZONE_IN_BASE_PACKETS = 512


class WorldError(Exception):
    """The world leg could not be completed against the peer."""


@dataclass(frozen=True)
class SetMapEvidence:
    region_id: int
    zone_id: int


def build_session_id_packet(session_id: int) -> packets.SubPacket:
    """Direct subpacket whose payload carries the session id as 12 ASCII digits.

    The digits are the admission credential from the lobby's confirm. World
    looks it up in the rows the lobby issued and admits the character they
    name; that character id, not the credential, is what the game messages
    after the session-ID frame carry.
    """
    if session_id < 0:
        raise ValueError(f"session id {session_id} is negative")

    digits = str(session_id)
    if len(digits) > SESSION_ID_LENGTH:
        raise ValueError(
            f"session id {session_id} does not fit in {SESSION_ID_LENGTH} decimal digits"
        )

    payload = bytearray(SESSION_ID_PAYLOAD_SIZE)
    encoded = digits.rjust(SESSION_ID_LENGTH, "0").encode("ascii")
    payload[SESSION_ID_OFFSET : SESSION_ID_OFFSET + SESSION_ID_LENGTH] = encoded
    return packets.make_direct_sub_packet(
        SESSION_ID_SUB_PACKET_TYPE, source_id=0, payload=bytes(payload)
    )


def build_login_packet(
    session_id: int,
    language_code: int = DEFAULT_LANGUAGE_CODE,
    timestamp: int = 0,
) -> packets.SubPacket:
    payload = (0).to_bytes(4, "little") + language_code.to_bytes(4, "little")
    return packets.make_game_message_sub_packet(
        MAP_CLIENT_OPCODE_LOGIN,
        source_id=session_id,
        target_id=session_id,
        payload=payload,
        timestamp=timestamp,
    )


def build_zone_in_complete_packet(
    session_id: int,
    payload_timestamp: int,
    payload_unknown: int = ZONE_IN_COMPLETE_UNKNOWN,
    timestamp: int | None = None,
) -> packets.SubPacket:
    """Header timestamp defaults to the payload timestamp, as retail sends it."""
    payload = payload_timestamp.to_bytes(4, "little") + payload_unknown.to_bytes(
        4, "little", signed=payload_unknown < 0
    )
    return packets.make_game_message_sub_packet(
        MAP_CLIENT_OPCODE_ZONE_IN_COMPLETE,
        source_id=session_id,
        target_id=session_id,
        payload=payload,
        timestamp=payload_timestamp if timestamp is None else timestamp,
    )


def parse_set_map_evidence(sub_packet: packets.SubPacket) -> SetMapEvidence:
    if sub_packet.opcode != MAP_SERVER_OPCODE_SET_MAP:
        raise ValueError(f"expected SetMap opcode, got {sub_packet.opcode}")

    if len(sub_packet.payload) < SET_MAP_PAYLOAD_SIZE:
        raise ValueError(
            f"SetMap payload is {len(sub_packet.payload)} bytes, need {SET_MAP_PAYLOAD_SIZE}"
        )

    region_id = int.from_bytes(sub_packet.payload[0:4], "little")
    zone_id = int.from_bytes(sub_packet.payload[4:8], "little")
    fixed_value = int.from_bytes(sub_packet.payload[8:12], "little")
    if fixed_value != SET_MAP_FIXED_VALUE:
        raise ValueError(
            f"SetMap fixed value is {fixed_value:#x}, expected {SET_MAP_FIXED_VALUE:#x}"
        )

    return SetMapEvidence(region_id=region_id, zone_id=zone_id)


def find_set_map_evidence(
    sub_packets: Iterable[packets.SubPacket],
) -> SetMapEvidence | None:
    """First SetMap in the burst, or None. A malformed SetMap raises instead."""
    for sub_packet in sub_packets:
        if sub_packet.opcode == MAP_SERVER_OPCODE_SET_MAP:
            return parse_set_map_evidence(sub_packet)

    return None


def build_world_request_bytes(
    sub_packets: Sequence[packets.SubPacket],
    timestamp: int = 0,
) -> bytes:
    packet = packets.make_base_packet(
        packets.CONNECTION_TYPE_ZONE,
        sub_packets,
        is_authenticated=True,
        timestamp=timestamp,
    )
    return packet.to_bytes()


def receive_exact(sock: socket.socket, count: int) -> bytes:
    return packets.receive_exact(
        sock,
        count,
        lambda received: WorldError(
            f"world stream closed with {count - received} byte(s) still expected"
        ),
    )


def receive_base_packet(sock: socket.socket) -> packets.BasePacket:
    """Read one BasePacket, sized from its own header rather than a read count."""
    header = receive_exact(sock, packets.BASE_PACKET_HEADER_SIZE)
    body = receive_exact(sock, packets.remaining_body_size(header))
    return packets.parse_base_packet(header + body)


def _expect_leading_sub_packet_type(
    packet: packets.BasePacket,
    expected_type: int,
    label: str,
) -> None:
    if not packet.sub_packets or packet.sub_packets[0].type != expected_type:
        seen = packet.sub_packets[0].type if packet.sub_packets else None
        raise WorldError(f"world response did not open with {label} (saw {seen})")


def run_world_leg(
    sock: socket.socket,
    admission_credential: int,
    character_id: int,
    language_code: int = DEFAULT_LANGUAGE_CODE,
    timeout: float | None = DEFAULT_WORLD_TIMEOUT_SECONDS,
    max_zone_in_base_packets: int = MAX_ZONE_IN_BASE_PACKETS,
    send_zone_in_complete: bool = True,
) -> SetMapEvidence:
    """Drive the session-ID frame, Login and zone-in over a connected plaintext socket.

    Deadlines come from the socket timeout rather than a hand-rolled loop, so a
    stalled peer raises socket.timeout out of the recv that is actually waiting.
    """
    if timeout is not None:
        sock.settimeout(timeout)

    sock.sendall(
        build_world_request_bytes([build_session_id_packet(admission_credential)])
    )

    _expect_leading_sub_packet_type(
        receive_base_packet(sock),
        WORLD_SESSION_READY_SUB_PACKET_TYPE,
        "SessionReady",
    )
    _expect_leading_sub_packet_type(
        receive_base_packet(sock),
        WORLD_HANDSHAKE_SUB_PACKET_TYPE,
        "WorldHandshake",
    )

    sock.sendall(
        build_world_request_bytes([build_login_packet(character_id, language_code)])
    )

    # The zone-in reply is a burst of concatenated BasePackets; SetMap is emitted
    # exactly once, before any content-dependent packet, so it is the marker.
    for _ in range(max_zone_in_base_packets):
        evidence = find_set_map_evidence(receive_base_packet(sock).sub_packets)
        if evidence is not None:
            if send_zone_in_complete:
                # Best effort: map's ack only re-fires an internal hook and is
                # not guaranteed to answer with client-visible packets.
                sock.sendall(
                    build_world_request_bytes(
                        [
                            build_zone_in_complete_packet(
                                character_id, int(time.time()) & 0xFFFFFFFF
                            )
                        ]
                    )
                )

            return evidence

    raise WorldError(
        f"zone-in evidence not observed within {max_zone_in_base_packets} response packet(s)"
    )
