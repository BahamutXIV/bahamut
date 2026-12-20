"""Subpacket and BasePacket framing for the headless client.

Field layout mirrors src/common/protocol/sub_packet.h and base_packet.h; the
client reimplements the framing rather than linking the server code so a
one-sided layout change fails the offline tests.
"""

from __future__ import annotations

import socket
import struct
from dataclasses import dataclass, field
from typing import Callable, Sequence

BASE_PACKET_HEADER_SIZE = 0x10
SUB_PACKET_HEADER_SIZE = 0x10
GAME_MESSAGE_HEADER_SIZE = 0x10

GAME_MESSAGE_MAGIC = 0x14
GAME_MESSAGE_SUB_PACKET_TYPE = 0x0003

CONNECTION_TYPE_UNKNOWN = 0
CONNECTION_TYPE_ZONE = 1
CONNECTION_TYPE_CHAT = 2


class PacketError(Exception):
    """Malformed framing that more bytes cannot fix."""


class IncompletePacket(PacketError):
    """The buffer holds a prefix of a well-formed packet; read more bytes."""


@dataclass
class GameMessageHeader:
    opcode: int = 0
    magic: int = GAME_MESSAGE_MAGIC
    unknown5: int = 0
    timestamp: int = 0
    unknown6: int = 0


@dataclass
class SubPacket:
    type: int = 0
    source_id: int = 0
    target_id: int = 0
    unknown1: int = 0
    game_message: GameMessageHeader | None = None
    payload: bytes = b""

    @property
    def size(self) -> int:
        size = SUB_PACKET_HEADER_SIZE + len(self.payload)
        if self.game_message is not None:
            size += GAME_MESSAGE_HEADER_SIZE
        return size

    @property
    def opcode(self) -> int | None:
        if self.type != GAME_MESSAGE_SUB_PACKET_TYPE or self.game_message is None:
            return None
        return self.game_message.opcode

    def to_bytes(self) -> bytes:
        if self.size > 0xFFFF:
            raise PacketError("subpacket exceeds the 16-bit size field")

        parts = [
            struct.pack(
                "<HHIII",
                self.size,
                self.type,
                self.source_id,
                self.target_id,
                self.unknown1,
            )
        ]

        if self.game_message is not None:
            game = self.game_message
            parts.append(
                struct.pack(
                    "<HHIII",
                    game.magic,
                    game.opcode,
                    game.unknown5,
                    game.timestamp,
                    game.unknown6,
                )
            )

        parts.append(self.payload)
        return b"".join(parts)


@dataclass
class BasePacket:
    connection_type: int = CONNECTION_TYPE_UNKNOWN
    is_authenticated: bool = False
    is_compressed: bool = False
    timestamp: int = 0
    sub_packets: list[SubPacket] = field(default_factory=list)
    payload: bytes = b""

    @property
    def packet_size(self) -> int:
        return BASE_PACKET_HEADER_SIZE + len(self.payload)

    def to_bytes(self) -> bytes:
        if self.packet_size > 0xFFFF:
            raise PacketError("base packet exceeds the 16-bit size field")

        header = struct.pack(
            "<BBHHHQ",
            1 if self.is_authenticated else 0,
            1 if self.is_compressed else 0,
            self.connection_type,
            self.packet_size,
            len(self.sub_packets),
            self.timestamp,
        )
        return header + self.payload


def make_direct_sub_packet(
    sub_packet_type: int,
    source_id: int,
    target_id: int = 0,
    payload: bytes = b"",
) -> SubPacket:
    return SubPacket(
        type=sub_packet_type,
        source_id=source_id,
        target_id=target_id,
        payload=payload,
    )


def make_game_message_sub_packet(
    opcode: int,
    source_id: int,
    target_id: int = 0,
    payload: bytes = b"",
    timestamp: int = 0,
) -> SubPacket:
    return SubPacket(
        type=GAME_MESSAGE_SUB_PACKET_TYPE,
        source_id=source_id,
        target_id=target_id,
        game_message=GameMessageHeader(opcode=opcode, timestamp=timestamp),
        payload=payload,
    )


def make_base_packet(
    connection_type: int,
    sub_packets: Sequence[SubPacket],
    is_authenticated: bool = False,
    timestamp: int = 0,
) -> BasePacket:
    payload = b"".join(sub_packet.to_bytes() for sub_packet in sub_packets)
    return BasePacket(
        connection_type=connection_type,
        is_authenticated=is_authenticated,
        timestamp=timestamp,
        sub_packets=list(sub_packets),
        payload=payload,
    )


def parse_sub_packet(data: bytes) -> SubPacket:
    if len(data) < SUB_PACKET_HEADER_SIZE:
        raise IncompletePacket("subpacket header truncated")

    size, type_, source_id, target_id, unknown1 = struct.unpack_from("<HHIII", data, 0)
    if size < SUB_PACKET_HEADER_SIZE:
        raise PacketError(f"subpacket size {size} is below the header size")

    if len(data) < size:
        raise IncompletePacket("subpacket body truncated")

    body = data[SUB_PACKET_HEADER_SIZE:size]
    packet = SubPacket(
        type=type_,
        source_id=source_id,
        target_id=target_id,
        unknown1=unknown1,
    )

    if type_ == GAME_MESSAGE_SUB_PACKET_TYPE:
        if len(body) < GAME_MESSAGE_HEADER_SIZE:
            raise PacketError("game message header truncated")

        magic, opcode, unknown5, message_timestamp, unknown6 = struct.unpack_from(
            "<HHIII", body, 0
        )
        packet.game_message = GameMessageHeader(
            opcode=opcode,
            magic=magic,
            unknown5=unknown5,
            timestamp=message_timestamp,
            unknown6=unknown6,
        )
        packet.payload = body[GAME_MESSAGE_HEADER_SIZE:]
    else:
        packet.payload = body

    return packet


def parse_sub_packet_stream(data: bytes) -> list[SubPacket]:
    packets: list[SubPacket] = []
    offset = 0
    while offset < len(data):
        packet = parse_sub_packet(data[offset:])
        packets.append(packet)
        offset += packet.size

    return packets


def receive_exact(
    sock: socket.socket, count: int, on_short: Callable[[int], Exception]
) -> bytes:
    """Reads count bytes; a closed stream raises on_short(bytes received)."""
    chunks: list[bytes] = []
    received = 0
    while received < count:
        chunk = sock.recv(count - received)
        if not chunk:
            raise on_short(received)

        chunks.append(chunk)
        received += len(chunk)

    return b"".join(chunks)


def remaining_body_size(header: bytes) -> int:
    """Bytes still to read after a BasePacket header, from its packetSize field."""
    if len(header) < BASE_PACKET_HEADER_SIZE:
        raise IncompletePacket("base packet header truncated")

    (packet_size,) = struct.unpack_from("<H", header, 4)
    if packet_size < BASE_PACKET_HEADER_SIZE:
        raise PacketError(f"packet size {packet_size} is below the header size")

    return packet_size - BASE_PACKET_HEADER_SIZE


def parse_base_packet(data: bytes) -> BasePacket:
    if len(data) < BASE_PACKET_HEADER_SIZE:
        raise IncompletePacket("base packet header truncated")

    (
        is_authenticated,
        is_compressed,
        connection_type,
        packet_size,
        num_subpackets,
        timestamp,
    ) = struct.unpack_from("<BBHHHQ", data, 0)

    if packet_size < BASE_PACKET_HEADER_SIZE:
        raise PacketError(f"packet size {packet_size} is below the header size")

    if len(data) < packet_size:
        raise IncompletePacket("base packet body truncated")

    packet = BasePacket(
        connection_type=connection_type,
        is_authenticated=is_authenticated != 0,
        is_compressed=is_compressed != 0,
        timestamp=timestamp,
        payload=data[BASE_PACKET_HEADER_SIZE:packet_size],
    )

    # Compressed bodies are an opaque blob: report it rather than handing back
    # an empty subpacket list a caller would iterate and silently no-op on.
    if packet.is_compressed:
        raise PacketError("compressed base packets are unsupported")

    packet.sub_packets = parse_sub_packet_stream(packet.payload)
    if len(packet.sub_packets) != num_subpackets:
        raise PacketError(
            f"subpacket count mismatch: header {num_subpackets}, parsed {len(packet.sub_packets)}"
        )

    return packet
