from __future__ import annotations

import struct
import sys
import unittest

from tools.headless_client import packets

sys.dont_write_bytecode = True


class SubPacketTests(unittest.TestCase):
    def test_game_message_layout_matches_wire_fields(self) -> None:
        packet = packets.make_game_message_sub_packet(
            opcode=0x0002,
            source_id=0x11223344,
            target_id=0x55667788,
            payload=b"abcd",
            timestamp=0x0A0B0C0D,
        )
        raw = packet.to_bytes()

        self.assertEqual(len(raw), 0x24)
        size, sub_type, source_id, target_id, unknown1 = struct.unpack_from(
            "<HHIII", raw, 0
        )
        self.assertEqual(size, 0x24)
        self.assertEqual(sub_type, packets.GAME_MESSAGE_SUB_PACKET_TYPE)
        self.assertEqual(source_id, 0x11223344)
        self.assertEqual(target_id, 0x55667788)
        self.assertEqual(unknown1, 0)

        magic, opcode, unknown5, timestamp, unknown6 = struct.unpack_from(
            "<HHIII", raw, 0x10
        )
        self.assertEqual(magic, 0x14)
        self.assertEqual(opcode, 0x0002)
        self.assertEqual(unknown5, 0)
        self.assertEqual(timestamp, 0x0A0B0C0D)
        self.assertEqual(unknown6, 0)
        self.assertEqual(raw[0x20:], b"abcd")

    def test_game_message_round_trips(self) -> None:
        packet = packets.make_game_message_sub_packet(
            opcode=0x1234,
            source_id=1,
            target_id=2,
            payload=b"payload!",
            timestamp=99,
        )
        parsed = packets.parse_sub_packet(packet.to_bytes())

        self.assertEqual(parsed.opcode, 0x1234)
        self.assertEqual(parsed.source_id, 1)
        self.assertEqual(parsed.target_id, 2)
        self.assertEqual(parsed.payload, b"payload!")
        self.assertIsNotNone(parsed.game_message)
        self.assertEqual(parsed.game_message.timestamp, 99)

    def test_direct_sub_packet_has_no_game_message_header(self) -> None:
        packet = packets.make_direct_sub_packet(
            0x0007, source_id=5, payload=b"12345678"
        )
        parsed = packets.parse_sub_packet(packet.to_bytes())

        self.assertEqual(parsed.size, packets.SUB_PACKET_HEADER_SIZE + 8)
        self.assertIsNone(parsed.game_message)
        self.assertIsNone(parsed.opcode)
        self.assertEqual(parsed.payload, b"12345678")

    def test_truncated_sub_packet_is_incomplete(self) -> None:
        raw = packets.make_game_message_sub_packet(1, 0, payload=b"abcd").to_bytes()
        with self.assertRaises(packets.IncompletePacket):
            packets.parse_sub_packet(raw[:-1])

    def test_undersized_size_field_is_an_error(self) -> None:
        raw = bytearray(packets.make_direct_sub_packet(1, 0).to_bytes())
        struct.pack_into("<H", raw, 0, 4)
        with self.assertRaises(packets.PacketError):
            packets.parse_sub_packet(bytes(raw))

    def test_stream_parses_consecutive_sub_packets(self) -> None:
        first = packets.make_direct_sub_packet(0x0001, 1, payload=b"aaaa")
        second = packets.make_game_message_sub_packet(0x0009, 2, payload=b"bb")
        parsed = packets.parse_sub_packet_stream(first.to_bytes() + second.to_bytes())

        self.assertEqual(len(parsed), 2)
        self.assertEqual(parsed[0].payload, b"aaaa")
        self.assertEqual(parsed[1].opcode, 0x0009)


class BasePacketTests(unittest.TestCase):
    def MakePacket(self) -> packets.BasePacket:
        return packets.make_base_packet(
            packets.CONNECTION_TYPE_ZONE,
            [
                packets.make_game_message_sub_packet(0x0002, 0x0A, payload=b"12345678"),
                packets.make_direct_sub_packet(0x0007, 0x0B, payload=b"abcd"),
            ],
            is_authenticated=True,
            timestamp=0x1122334455667788,
        )

    def test_header_layout_matches_wire_fields(self) -> None:
        raw = self.MakePacket().to_bytes()

        self.assertEqual(len(raw), 0x10 + 0x28 + 0x14)
        (
            is_authenticated,
            is_compressed,
            connection_type,
            packet_size,
            num_subpackets,
            timestamp,
        ) = struct.unpack_from("<BBHHHQ", raw, 0)
        self.assertEqual(is_authenticated, 1)
        self.assertEqual(is_compressed, 0)
        self.assertEqual(connection_type, packets.CONNECTION_TYPE_ZONE)
        self.assertEqual(packet_size, len(raw))
        self.assertEqual(num_subpackets, 2)
        self.assertEqual(timestamp, 0x1122334455667788)

    def test_packet_size_lives_at_header_bytes_four_and_five(self) -> None:
        raw = self.MakePacket().to_bytes()
        self.assertEqual(struct.unpack_from("<H", raw, 4)[0], len(raw))

    def test_round_trips(self) -> None:
        parsed = packets.parse_base_packet(self.MakePacket().to_bytes())

        self.assertTrue(parsed.is_authenticated)
        self.assertEqual(parsed.connection_type, packets.CONNECTION_TYPE_ZONE)
        self.assertEqual(len(parsed.sub_packets), 2)
        self.assertEqual(parsed.sub_packets[0].opcode, 0x0002)
        self.assertEqual(parsed.sub_packets[1].payload, b"abcd")

    def test_sub_packet_count_mismatch_is_an_error(self) -> None:
        raw = bytearray(self.MakePacket().to_bytes())
        struct.pack_into("<H", raw, 6, 3)
        with self.assertRaises(packets.PacketError):
            packets.parse_base_packet(bytes(raw))

    def test_truncated_after_a_whole_sub_packet_is_incomplete(self) -> None:
        # Cutting on a subpacket boundary leaves a buffer the subpacket layer
        # parses happily, so only the declared packetSize catches the shortfall.
        raw = self.MakePacket().to_bytes()
        with self.assertRaises(packets.IncompletePacket):
            packets.parse_base_packet(raw[: packets.BASE_PACKET_HEADER_SIZE + 0x28])

    def test_compressed_packet_is_rejected(self) -> None:
        raw = bytearray(self.MakePacket().to_bytes())
        raw[1] = 1
        with self.assertRaises(packets.PacketError):
            packets.parse_base_packet(bytes(raw))


class SplitReadTests(unittest.TestCase):
    """A body split across two reads is the normal socket case, not an edge case."""

    def test_remaining_body_size_drives_a_two_read_assembly(self) -> None:
        raw = packets.make_base_packet(
            packets.CONNECTION_TYPE_ZONE,
            [
                packets.make_game_message_sub_packet(
                    0x0003, 1, payload=b"0123456789abcdef"
                )
            ],
        ).to_bytes()

        header = raw[: packets.BASE_PACKET_HEADER_SIZE]
        remaining = packets.remaining_body_size(header)
        self.assertEqual(remaining, len(raw) - packets.BASE_PACKET_HEADER_SIZE)

        # First read stops mid-body; the second completes exactly the declared size.
        first_chunk = raw[: packets.BASE_PACKET_HEADER_SIZE + 4]
        with self.assertRaises(packets.IncompletePacket):
            packets.parse_base_packet(first_chunk)

        assembled = (
            first_chunk
            + raw[len(first_chunk) : packets.BASE_PACKET_HEADER_SIZE + remaining]
        )
        self.assertEqual(assembled, raw)
        parsed = packets.parse_base_packet(assembled)
        self.assertEqual(parsed.sub_packets[0].payload, b"0123456789abcdef")

    def test_remaining_body_size_needs_a_full_header(self) -> None:
        raw = packets.make_base_packet(packets.CONNECTION_TYPE_ZONE, []).to_bytes()
        with self.assertRaises(packets.IncompletePacket):
            packets.remaining_body_size(raw[:8])

    def test_remaining_body_size_rejects_undersized_packet_size(self) -> None:
        raw = bytearray(
            packets.make_base_packet(packets.CONNECTION_TYPE_ZONE, []).to_bytes()
        )
        struct.pack_into("<H", raw, 4, 8)
        with self.assertRaises(packets.PacketError):
            packets.remaining_body_size(bytes(raw))


if __name__ == "__main__":
    unittest.main()
