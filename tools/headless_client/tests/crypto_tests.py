from __future__ import annotations

import sys
import unittest

from tools.headless_client import crypto
from tools.headless_client.blowfish import Blowfish

sys.dont_write_bytecode = True

# Produced by the C++ implementation (DeriveLobbySecureBlowfishKey /
# EncryptLobbySecureBlocks), not by this module: comparing Python against
# Python would only prove Python agrees with itself and could not catch the
# client drifting away from the server.
GOLDEN_TICKET_PHRASE = "Test Ticket Phrase"
GOLDEN_CLIENT_NUMBER = 0x12345678
GOLDEN_KEY = bytes.fromhex("a327bd4fd352f2b649cffb6e06ca7131")
GOLDEN_PLAINTEXT = bytes.fromhex("0102030405060708f1f2f3f4f5f6f7f8")
GOLDEN_CIPHERTEXT = bytes.fromhex("dbcac600d8a88bcd5a7df09ffbb4d456")


class BlowfishTests(unittest.TestCase):
    def test_matches_published_all_zero_vector(self) -> None:
        cipher = Blowfish(bytes(8))
        self.assertEqual(cipher.encrypt_block(0, 0), (0x4EF99745, 0x6198DD78))

    def test_matches_published_all_ones_vector(self) -> None:
        cipher = Blowfish(bytes([0xFF] * 8))
        self.assertEqual(
            cipher.encrypt_block(0xFFFFFFFF, 0xFFFFFFFF),
            (0x51866FD5, 0xB85ECB8A),
        )

    def test_decrypt_block_inverts_encrypt_block(self) -> None:
        cipher = Blowfish(b"headless")
        self.assertEqual(
            cipher.decrypt_block(*cipher.encrypt_block(0x01234567, 0x89ABCDEF)),
            (0x01234567, 0x89ABCDEF),
        )


class DeriveKeyTests(unittest.TestCase):
    def test_matches_cpp_golden_key(self) -> None:
        self.assertEqual(
            crypto.derive_key(GOLDEN_TICKET_PHRASE, GOLDEN_CLIENT_NUMBER),
            GOLDEN_KEY,
        )

    def test_client_number_changes_the_key(self) -> None:
        # Compare the two derivations, not one of them against GOLDEN_KEY: a
        # derive_key that ignored the client number would still differ there.
        self.assertNotEqual(
            crypto.derive_key(GOLDEN_TICKET_PHRASE, GOLDEN_CLIENT_NUMBER + 1),
            crypto.derive_key(GOLDEN_TICKET_PHRASE, GOLDEN_CLIENT_NUMBER),
        )

    def test_ticket_phrase_is_truncated_to_max_bytes(self) -> None:
        base = "A" * crypto.TICKET_PHRASE_MAX_BYTES
        self.assertEqual(
            crypto.derive_key(base, 1),
            crypto.derive_key(base + "BBBB", 1),
        )

    def test_rejects_non_ascii_ticket_phrase(self) -> None:
        # Match the guard's own message: encode("ascii") would raise a
        # UnicodeEncodeError, itself a ValueError, and mask a dropped guard.
        with self.assertRaisesRegex(ValueError, "must be ASCII"):
            crypto.derive_key("phrase\u00e9", 1)


class NormalizeKeyTests(unittest.TestCase):
    def test_high_bit_byte_sign_extends(self) -> None:
        key = bytes([0x00, 0x00, 0x00, 0x80])
        self.assertNotEqual(crypto.normalize_key(key), key)
        self.assertEqual(crypto.normalize_key(key), bytes([0xFF, 0xFF, 0xFF, 0x80]))

    def test_low_bytes_are_unchanged(self) -> None:
        key = bytes([0x01, 0x02, 0x03, 0x7F, 0x10, 0x20, 0x30, 0x40])
        self.assertEqual(crypto.normalize_key(key), key)

    def test_golden_key_is_normalized(self) -> None:
        self.assertNotEqual(crypto.normalize_key(GOLDEN_KEY), GOLDEN_KEY)

    def test_rejects_key_length_not_multiple_of_four(self) -> None:
        with self.assertRaises(ValueError):
            crypto.normalize_key(bytes(5))


class TransformBlocksTests(unittest.TestCase):
    def test_encrypt_matches_cpp_golden_ciphertext(self) -> None:
        self.assertEqual(
            crypto.encrypt_blocks(GOLDEN_KEY, GOLDEN_PLAINTEXT),
            GOLDEN_CIPHERTEXT,
        )

    def test_decrypt_matches_cpp_golden_plaintext(self) -> None:
        self.assertEqual(
            crypto.decrypt_blocks(GOLDEN_KEY, GOLDEN_CIPHERTEXT),
            GOLDEN_PLAINTEXT,
        )

    def test_round_trip_over_multiple_blocks(self) -> None:
        key = crypto.derive_key("round trip", 7)
        data = bytes(range(0x20))
        self.assertEqual(
            crypto.decrypt_blocks(key, crypto.encrypt_blocks(key, data)), data
        )

    def test_rejects_wrong_key_size(self) -> None:
        with self.assertRaises(ValueError):
            crypto.encrypt_blocks(GOLDEN_KEY[:8], GOLDEN_PLAINTEXT)

    def test_rejects_partial_block(self) -> None:
        with self.assertRaises(ValueError):
            crypto.encrypt_blocks(GOLDEN_KEY, GOLDEN_PLAINTEXT[:12])


if __name__ == "__main__":
    unittest.main()
