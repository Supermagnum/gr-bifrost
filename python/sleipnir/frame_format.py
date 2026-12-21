# SPDX-License-Identifier: GPL-3.0-or-later
"""Sleipnir voice/sync frame constants and assembly helpers (mirror of C++ SleipnirFrameFormat.hpp)."""

from __future__ import annotations

from typing import List

SYNC_PATTERN: int = 0xDEADBEEFCAFEBABE
VOICE_FRAME_SIZE: int = 48  # matches LDPC k=384
SYNC_FRAME_SIZE: int = 48
OPUS_BYTES_PER_FRAME: int = 40
OPUS_STORED_BYTES: int = 39
MAC_BYTES: int = 6
CRC16_BYTES: int = 2
CRC16_OFFSET: int = 46
FRAME_VERSION_OFFSET: int = 45
FRAME_FORMAT_VERSION: int = 2  # version 1 was the 49-byte layout without CRC
FRAMES_PER_SUPERFRAME: int = 25
VOICE_FRAMES_PER_SF: int = 24
FRAME_TYPE_VOICE: int = 0x00
FRAME_TYPE_SYNC: int = 0xFF
FRAME_TYPE_TEXT: int = 0x02
TEXT_FRAME_BYTES: int = 64
TEXT_PAYLOAD_BYTES: int = 31
TEXT_TRAILER_MAGIC: bytes = b"TEXT"
TEXT_TRAILER_TAIL: int = 6  # MAGIC(4) + le16 length


def has_text_trailer(pdu: bytes) -> bool:
    if len(pdu) < TEXT_TRAILER_TAIL:
        return False
    return pdu[-6:-2] == TEXT_TRAILER_MAGIC


def split_voice_and_text_trailer(pdu: bytes) -> tuple[bytes, bytes]:
    """Return ``(voice_flat, text_concat)``. Invalid trailer parsing yields ``(pdu, b'')``."""
    n = len(pdu)
    if not has_text_trailer(pdu):
        return pdu, b""
    tl = pdu[-2] | (pdu[-1] << 8)
    if tl % TEXT_FRAME_BYTES != 0 or TEXT_TRAILER_TAIL + tl > n:
        return pdu, b""
    voice_len = n - TEXT_TRAILER_TAIL - tl
    return pdu[:voice_len], pdu[voice_len : voice_len + tl]


def append_text_trailer(voice_flat: bytes, text_concat: bytes) -> bytes:
    if not text_concat:
        return voice_flat
    out = bytearray(voice_flat)
    out.extend(text_concat)
    out.extend(TEXT_TRAILER_MAGIC)
    tl = len(text_concat)
    out.append(tl & 0xFF)
    out.append((tl >> 8) & 0xFF)
    return bytes(out)


def iter_text_frames(text_concat: bytes) -> List[bytes]:
    if not text_concat or len(text_concat) % TEXT_FRAME_BYTES != 0:
        return []
    return [text_concat[i : i + TEXT_FRAME_BYTES] for i in range(0, len(text_concat), TEXT_FRAME_BYTES)]


_M17_ALPHABET = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-/"


def encode_callsign_bytes(callsign: str) -> bytes:
    """M17 base-40 callsign field (10 bytes). ``ALL`` / broadcast -> 10 x 0xFF."""
    if not callsign or callsign.upper() in ("ALL", "BROADCAST"):
        return bytes([0xFF]) * 10
    norm = list(callsign.upper()[:9].ljust(9))
    vals = [_M17_ALPHABET.index(ch) for ch in norm]
    acc = 0
    for i in range(9):
        acc = acc * 40 + vals[8 - i]
    out = bytearray(10)
    for i in range(6):
        out[i] = (acc >> (8 * (5 - i))) & 0xFF
    return bytes(out)


def decode_callsign_bytes(field: bytes) -> str:
    if len(field) < 10:
        return ""
    if field[:10] == bytes([0xFF]) * 10:
        return "ALL"
    acc = 0
    for i in range(6):
        acc = (acc << 8) | field[i]
    vals: List[int] = []
    tmp = acc
    for _ in range(9):
        vals.append(int(tmp % 40))
        tmp //= 40
    s = "".join(_M17_ALPHABET[v] for v in vals)
    return s.rstrip()


def build_text_frame(
    src: str,
    dst: str,
    msg_id: int,
    frag_idx: int,
    frag_total: int,
    payload: bytes,
    mac_tag: bytes = b"",
) -> bytes:
    """Build one 64-byte TEXT frame (type 0x02)."""
    buf = bytearray(TEXT_FRAME_BYTES)
    buf[0] = FRAME_TYPE_TEXT
    src_b = encode_callsign_bytes(src)
    dst_b = encode_callsign_bytes(dst if dst.upper() != "ALL" else "ALL")
    buf[1:11] = src_b
    buf[11:21] = dst_b
    buf[21] = (msg_id >> 8) & 0xFF
    buf[22] = msg_id & 0xFF
    buf[23] = frag_idx & 0xFF
    buf[24] = frag_total & 0xFF
    pl = payload[:TEXT_PAYLOAD_BYTES]
    buf[25 : 25 + len(pl)] = pl
    mac = (mac_tag or b"")[:8]
    buf[56 : 56 + len(mac)] = mac
    return bytes(buf)


def parse_text_frame(frame: bytes) -> dict | None:
    """Parse a 64-byte TEXT frame; returns dict or None if not type 0x02."""
    if len(frame) < TEXT_FRAME_BYTES or frame[0] != FRAME_TYPE_TEXT:
        return None
    payload = frame[25:56]
    while payload and payload[-1] == 0:
        payload = payload[:-1]
    return {
        "src": decode_callsign_bytes(frame[1:11]),
        "dst": decode_callsign_bytes(frame[11:21]),
        "msg_id": (frame[21] << 8) | frame[22],
        "fragment_index": frame[23],
        "fragment_total": frame[24],
        "payload": bytes(payload),
        "mac_tag": bytes(frame[56:64]),
    }


def crc16_ccitt_false(data: bytes) -> int:
    """CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, no reflection, xorout 0."""
    crc = 0xFFFF
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def append_frame_crc(frame: bytearray) -> None:
    crc = crc16_ccitt_false(bytes(frame[:CRC16_OFFSET]))
    frame[CRC16_OFFSET] = (crc >> 8) & 0xFF
    frame[CRC16_OFFSET + 1] = crc & 0xFF


def check_frame_crc(frame: bytes) -> bool:
    if len(frame) < VOICE_FRAME_SIZE:
        return False
    got = (frame[CRC16_OFFSET] << 8) | frame[CRC16_OFFSET + 1]
    return got == crc16_ccitt_false(frame[:CRC16_OFFSET])


def build_voice_frame(opus_in: bytes, frame_num: int) -> bytes:
    """Return 48-byte voice frame; opus_in should be exactly 40 bytes (padded externally)."""
    buf = bytearray(VOICE_FRAME_SIZE)
    buf[0] = FRAME_TYPE_VOICE
    n = min(len(opus_in), OPUS_STORED_BYTES)
    buf[1 : 1 + n] = opus_in[:n]
    buf[FRAME_VERSION_OFFSET] = FRAME_FORMAT_VERSION
    append_frame_crc(buf)
    _ = frame_num
    return bytes(buf)


def build_sync_frame(superframe_counter: int) -> bytes:
    """48-byte sync frame; pattern big-endian then counter BE at bytes 8-11."""
    buf = bytearray(SYNC_FRAME_SIZE)
    pat = SYNC_PATTERN
    for i in range(8):
        buf[i] = (pat >> (56 - i * 8)) & 0xFF
    c = superframe_counter & 0xFFFFFFFF
    buf[8] = (c >> 24) & 0xFF
    buf[9] = (c >> 16) & 0xFF
    buf[10] = (c >> 8) & 0xFF
    buf[11] = c & 0xFF
    buf[FRAME_VERSION_OFFSET] = FRAME_FORMAT_VERSION
    append_frame_crc(buf)
    return bytes(buf)


def is_sync_frame(data: bytes) -> bool:
    if len(data) < 8:
        return False
    pat = SYNC_PATTERN
    for i in range(8):
        if data[i] != ((pat >> (56 - i * 8)) & 0xFF):
            return False
    return True


def embed_callsign_marker(frame: bytearray, callsign: str) -> None:
    offset = 40
    n = min(len(callsign), 5)
    for i in range(5):
        frame[offset + i] = ord(callsign[i]) if i < n else ord(" ")
    append_frame_crc(frame)


def assemble_frames(
    opus_data_960: bytes,
    callsign: str,
    prepend_sync: bool,
    superframe_counter: int,
) -> bytes:
    out = bytearray()
    if prepend_sync:
        out += build_sync_frame(superframe_counter)
    for f in range(VOICE_FRAMES_PER_SF):
        offset = f * OPUS_BYTES_PER_FRAME
        chunk = opus_data_960[offset : offset + OPUS_BYTES_PER_FRAME]
        padded = chunk.ljust(OPUS_BYTES_PER_FRAME, b"\x00")[:OPUS_BYTES_PER_FRAME]
        vf = bytearray(build_voice_frame(bytes(padded), f + 1))
        embed_callsign_marker(vf, callsign)
        out += vf
    return bytes(out)
