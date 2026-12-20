from __future__ import annotations

import struct
import sys
import unittest

from tools.headless_client import packets, world

sys.dont_write_bytecode = True

# Retail 1.23b capture bytes (derived/payload_samples.json), taken
# from the byte after the subpacket header: game message header then payload.
RETAIL_ZONE_IN_COMPLETE = bytes.fromhex(
    "1400070000000000a1f4e05000000000a1f4e050ffffffff"
)
RETAIL_SET_MAP_TO_BLACKSHROUD = bytes.fromhex(
    "140005000000000081eae0500000000067000000960000002800000000000000"
)
RETAIL_SET_MAP_RETURN_TO_INN = bytes.fromhex(
    "1400050000000000e1ede05000000000d1000000f40000002800000000000000"
)


def wrap_sub_packet_body(body: bytes, source_id: int = 0) -> bytes:
    """Prepend the subpacket header the capture samples start after."""
    header = struct.pack(
        "<HHIII",
        packets.SUB_PACKET_HEADER_SIZE + len(body),
        packets.GAME_MESSAGE_SUB_PACKET_TYPE,
        source_id,
        source_id,
        0,
    )
    return header + body


class FakeSocket:
    """Socket stand-in whose recv chunking the test controls."""

    def __init__(self, chunks: list[bytes]) -> None:
        self.chunks = list(chunks)
        self.sent = bytearray()
        self.timeout: float | None = None

    def settimeout(self, timeout: float | None) -> None:
        self.timeout = timeout

    def sendall(self, data: bytes) -> None:
        self.sent.extend(data)

    def recv(self, count: int) -> bytes:
        if not self.chunks:
            return b""

        chunk = self.chunks[0]
        if len(chunk) <= count:
            return self.chunks.pop(0)

        self.chunks[0] = chunk[count:]
        return chunk[:count]


def server_base_packet(sub_packets: list[packets.SubPacket]) -> bytes:
    return packets.make_base_packet(
        packets.CONNECTION_TYPE_ZONE, sub_packets
    ).to_bytes()


def direct_reply(sub_packet_type: int) -> bytes:
    return server_base_packet(
        [packets.make_direct_sub_packet(sub_packet_type, 0, payload=b"\x00" * 8)]
    )


class SessionIdFrameTests(unittest.TestCase):
    def test_session_id_is_twelve_zero_padded_ascii_digits(self) -> None:
        packet = world.build_session_id_packet(1234)

        self.assertIsNone(packet.game_message)
        self.assertEqual(packet.type, world.SESSION_ID_SUB_PACKET_TYPE)
        self.assertEqual(len(packet.payload), world.SESSION_ID_PAYLOAD_SIZE)
        self.assertEqual(packet.payload[0:4], b"\x00\x00\x00\x00")
        self.assertEqual(packet.payload[4:16], b"000000001234")
        self.assertEqual(packet.payload[16:], b"\x00" * 16)

    def test_twelve_digit_session_id_is_unpadded(self) -> None:
        packet = world.build_session_id_packet(123456789012)
        self.assertEqual(packet.payload[4:16], b"123456789012")

    def test_thirteen_digit_session_id_is_rejected(self) -> None:
        with self.assertRaisesRegex(ValueError, "does not fit in 12 decimal digits"):
            world.build_session_id_packet(1234567890123)

    def test_negative_session_id_is_rejected(self) -> None:
        with self.assertRaisesRegex(ValueError, "is negative"):
            world.build_session_id_packet(-1)


class LoginTests(unittest.TestCase):
    def test_login_layout_matches_the_wire_reference(self) -> None:
        packet = world.build_login_packet(0x0000002A, language_code=3)

        self.assertEqual(packet.opcode, world.MAP_CLIENT_OPCODE_LOGIN)
        self.assertEqual(packet.source_id, 0x2A)
        self.assertEqual(packet.target_id, 0x2A)
        self.assertEqual(len(packet.payload), world.LOGIN_PAYLOAD_SIZE)
        self.assertEqual(struct.unpack_from("<II", packet.payload, 0), (0, 3))


class ZoneInCompleteTests(unittest.TestCase):
    def test_matches_retail_capture_bytes(self) -> None:
        # Compares against bytes this codebase did not produce: a drifted field
        # order, size or default fails here even if it round-trips internally.
        packet = world.build_zone_in_complete_packet(0x2A, 0x50E0F4A1)
        body = packet.to_bytes()[packets.SUB_PACKET_HEADER_SIZE :]
        self.assertEqual(body, RETAIL_ZONE_IN_COMPLETE)

    def test_header_timestamp_defaults_to_the_payload_timestamp(self) -> None:
        packet = world.build_zone_in_complete_packet(1, 0x11223344)
        self.assertEqual(packet.game_message.timestamp, 0x11223344)
        self.assertEqual(packet.payload[0:4], (0x11223344).to_bytes(4, "little"))

    def test_unknown_field_defaults_to_all_ones(self) -> None:
        packet = world.build_zone_in_complete_packet(1, 0)
        self.assertEqual(packet.payload[4:8], b"\xff\xff\xff\xff")


class SetMapTests(unittest.TestCase):
    def ParseSample(self, sample: bytes) -> world.SetMapEvidence:
        return world.parse_set_map_evidence(
            packets.parse_sub_packet(wrap_sub_packet_body(sample))
        )

    def test_parses_retail_blackshroud_sample(self) -> None:
        evidence = self.ParseSample(RETAIL_SET_MAP_TO_BLACKSHROUD)
        self.assertEqual(evidence.region_id, 0x67)
        self.assertEqual(evidence.zone_id, 0x96)

    def test_parses_retail_return_to_inn_sample(self) -> None:
        # A second sample with distinct values: a swapped region/zone pair
        # cannot satisfy both.
        evidence = self.ParseSample(RETAIL_SET_MAP_RETURN_TO_INN)
        self.assertEqual(evidence.region_id, 0xD1)
        self.assertEqual(evidence.zone_id, 0xF4)

    def test_wrong_fixed_value_is_rejected(self) -> None:
        broken = bytearray(RETAIL_SET_MAP_TO_BLACKSHROUD)
        struct.pack_into("<I", broken, 0x10 + 8, 0x29)
        with self.assertRaisesRegex(ValueError, "SetMap fixed value is 0x29"):
            self.ParseSample(bytes(broken))

    def test_wrong_opcode_is_rejected(self) -> None:
        broken = bytearray(RETAIL_SET_MAP_TO_BLACKSHROUD)
        struct.pack_into("<H", broken, 2, 0x0006)
        with self.assertRaisesRegex(ValueError, "expected SetMap opcode"):
            self.ParseSample(bytes(broken))

    def test_short_payload_is_rejected(self) -> None:
        with self.assertRaisesRegex(ValueError, "SetMap payload is 12 bytes"):
            self.ParseSample(RETAIL_SET_MAP_TO_BLACKSHROUD[:-4])


class WorldLegTests(unittest.TestCase):
    def SetMapPacket(self) -> packets.SubPacket:
        return packets.parse_sub_packet(
            wrap_sub_packet_body(RETAIL_SET_MAP_TO_BLACKSHROUD)
        )

    def ZoneInStream(self) -> list[bytes]:
        noise = server_base_packet(
            [
                packets.make_game_message_sub_packet(0x00E2, 1, payload=b"\x00" * 8),
                packets.make_direct_sub_packet(0x0008, 1, payload=b"\x00" * 8),
            ]
        )
        set_map_burst = server_base_packet(
            [
                packets.make_game_message_sub_packet(0x0001, 1, payload=b"\x00" * 8),
                self.SetMapPacket(),
            ]
        )
        return [
            direct_reply(world.WORLD_SESSION_READY_SUB_PACKET_TYPE),
            direct_reply(world.WORLD_HANDSHAKE_SUB_PACKET_TYPE),
            noise,
            set_map_burst,
        ]

    def test_reads_set_map_after_unrelated_sub_packets(self) -> None:
        sock = FakeSocket(self.ZoneInStream())
        evidence = world.run_world_leg(sock, 4242, 42, timeout=1.0)

        self.assertEqual(evidence.region_id, 0x67)
        self.assertEqual(evidence.zone_id, 0x96)
        self.assertEqual(sock.timeout, 1.0)

    def test_sends_session_id_then_login_then_zone_in_complete(self) -> None:
        sock = FakeSocket(self.ZoneInStream())
        world.run_world_leg(sock, 4242, 42, language_code=3, timeout=1.0)

        sent = bytes(sock.sent)
        opcodes: list[int | None] = []
        source_ids: list[int] = []
        session_id_digits: list[bytes] = []
        offset = 0
        while offset < len(sent):
            packet = packets.parse_base_packet(sent[offset:])
            self.assertTrue(packet.is_authenticated)
            self.assertEqual(packet.connection_type, packets.CONNECTION_TYPE_ZONE)
            first = packet.sub_packets[0]
            opcodes.append(first.opcode)
            source_ids.append(first.source_id)
            if first.type == world.SESSION_ID_SUB_PACKET_TYPE:
                session_id_digits.append(
                    first.payload[
                        world.SESSION_ID_OFFSET : world.SESSION_ID_OFFSET
                        + world.SESSION_ID_LENGTH
                    ]
                )
            offset += packet.packet_size

        self.assertEqual(
            opcodes,
            [
                None,
                world.MAP_CLIENT_OPCODE_LOGIN,
                world.MAP_CLIENT_OPCODE_ZONE_IN_COMPLETE,
            ],
        )
        # The session-ID frame carries the admission credential; the game messages
        # carry the character id that admission resolved it to.
        self.assertEqual(session_id_digits, [b"000000004242"])
        self.assertEqual(source_ids[1:], [42, 42])

    def test_body_split_across_two_socket_reads(self) -> None:
        stream = b"".join(self.ZoneInStream())
        # Cut mid-body of the first BasePacket so the reader must loop on recv.
        split = packets.BASE_PACKET_HEADER_SIZE + 4
        sock = FakeSocket([stream[:split], stream[split:]])

        evidence = world.run_world_leg(sock, 4242, 42, timeout=1.0)
        self.assertEqual(evidence.zone_id, 0x96)

    def test_missing_session_ready_is_an_error(self) -> None:
        sock = FakeSocket([direct_reply(world.WORLD_HANDSHAKE_SUB_PACKET_TYPE)])
        with self.assertRaisesRegex(world.WorldError, "SessionReady"):
            world.run_world_leg(sock, 4242, 42, timeout=1.0)

    def test_missing_world_handshake_is_an_error(self) -> None:
        sock = FakeSocket(
            [
                direct_reply(world.WORLD_SESSION_READY_SUB_PACKET_TYPE),
                direct_reply(world.WORLD_SESSION_READY_SUB_PACKET_TYPE),
            ]
        )
        with self.assertRaisesRegex(world.WorldError, "WorldHandshake"):
            world.run_world_leg(sock, 4242, 42, timeout=1.0)

    def test_closed_stream_before_set_map_is_an_error(self) -> None:
        sock = FakeSocket(
            [
                direct_reply(world.WORLD_SESSION_READY_SUB_PACKET_TYPE),
                direct_reply(world.WORLD_HANDSHAKE_SUB_PACKET_TYPE),
            ]
        )
        with self.assertRaisesRegex(world.WorldError, "still expected"):
            world.run_world_leg(sock, 4242, 42, timeout=1.0)

    def test_zone_in_packet_budget_is_enforced(self) -> None:
        stream = self.ZoneInStream()
        noise = stream[2]
        sock = FakeSocket(stream[:2] + [noise] * 4)
        with self.assertRaisesRegex(world.WorldError, "within 3 response packet"):
            world.run_world_leg(sock, 4242, 42, timeout=1.0, max_zone_in_base_packets=3)


if __name__ == "__main__":
    unittest.main()
