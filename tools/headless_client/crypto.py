"""Lobby secure-channel crypto for the headless client.

Reimplements the server side in src/common/crypto/lobby_secure_crypto.cpp
rather than binding to it, so a wrong-but-consistent change on either side
fails the offline vector test instead of passing unnoticed.
"""

from __future__ import annotations

import hashlib
import struct

from .blowfish import Blowfish

KEY_SIZE = 16
BLOCK_SIZE = 8
KEY_MATERIAL_SIZE = 0x2C
TICKET_PHRASE_MAX_BYTES = 0x20

_KEY_HEADER_MAGIC = 0x12345678
_KEY_GAME_VERSION = 1000


def derive_key(ticket_phrase: str, client_number: int) -> bytes:
    """MD5 over the little-endian key-material header plus the ticket phrase."""
    if not ticket_phrase.isascii():
        raise ValueError("ticket phrase must be ASCII")

    material = bytearray(KEY_MATERIAL_SIZE)
    struct.pack_into(
        "<III",
        material,
        0,
        _KEY_HEADER_MAGIC,
        client_number & 0xFFFFFFFF,
        _KEY_GAME_VERSION,
    )

    phrase_bytes = ticket_phrase.encode("ascii")[:TICKET_PHRASE_MAX_BYTES]
    material[12 : 12 + len(phrase_bytes)] = phrase_bytes

    return hashlib.md5(bytes(material)).digest()


def normalize_key(key: bytes) -> bytes:
    """Client-compatibility quirk: fold each 4-byte group as SIGNED bytes.

    A byte >= 0x80 sign-extends into the running 32-bit word and sets its
    high bits, so the normalized key differs from the raw digest. This is
    what the client does, not a mistake to tidy away.
    """
    if len(key) % 4 != 0:
        raise ValueError("key length must be a multiple of 4")

    normalized = bytearray(len(key))
    for offset in range(0, len(key), 4):
        word = 0
        for index in range(4):
            raw = key[offset + index]
            signed = raw - 0x100 if raw >= 0x80 else raw
            word = ((word << 8) | (signed & 0xFFFFFFFF)) & 0xFFFFFFFF

        struct.pack_into(">I", normalized, offset, word)

    return bytes(normalized)


def _transform_blocks(key: bytes, data: bytes, encrypt: bool) -> bytes:
    if len(key) != KEY_SIZE:
        raise ValueError(f"key must be {KEY_SIZE} bytes")

    if len(data) % BLOCK_SIZE != 0:
        raise ValueError(f"data length must be a multiple of {BLOCK_SIZE}")

    cipher = Blowfish(normalize_key(key))
    result = bytearray(len(data))

    for offset in range(0, len(data), BLOCK_SIZE):
        # The lobby packs both block words little-endian; a stock Blowfish
        # reads them big-endian and yields plausible but wrong bytes.
        left, right = struct.unpack_from("<II", data, offset)
        if encrypt:
            left, right = cipher.encrypt_block(left, right)
        else:
            left, right = cipher.decrypt_block(left, right)

        struct.pack_into("<II", result, offset, left, right)

    return bytes(result)


def encrypt_blocks(key: bytes, data: bytes) -> bytes:
    return _transform_blocks(key, data, True)


def decrypt_blocks(key: bytes, data: bytes) -> bytes:
    return _transform_blocks(key, data, False)
