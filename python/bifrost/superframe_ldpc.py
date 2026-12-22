# SPDX-License-Identifier: GPL-3.0-or-later
"""Superframe LDPC encode/decode using the existing alist matrices."""

from __future__ import annotations

from pathlib import Path
from typing import Dict, List, Tuple

import numpy as np

from . import frame_format
from .ldpc_utils import compute_generator_matrix, ldpc_decode_soft, ldpc_encode, load_alist_matrix

HERE = Path(__file__).resolve()
REPO = HERE.parents[2]
VOICE_MATRIX = REPO / "ldpc_matrices" / "ldpc_voice_576_384.alist"
AUTH64_MATRIX = REPO / "ldpc_matrices" / "ldpc_auth_1536_512.alist"
AUTH32_MATRIX = REPO / "ldpc_matrices" / "ldpc_auth_768_256.alist"
VOICE_INFO_BYTES = 48
AUTH_FRAME_SIZE = 64
DEFAULT_MAX_ITER = 20


def _load(path: Path):
    H, n, k = load_alist_matrix(str(path))
    G = compute_generator_matrix(H)
    return H, G, n, k


_VOICE = None
_AUTH64 = None


def voice_codec():
    global _VOICE
    if _VOICE is None:
        _VOICE = _load(VOICE_MATRIX)
    return _VOICE


def auth64_codec():
    global _AUTH64
    if _AUTH64 is None:
        _AUTH64 = _load(AUTH64_MATRIX)
    return _AUTH64


def _encode_bytes(info: bytes, G: np.ndarray, k: int) -> bytes:
    bits = np.unpackbits(np.frombuffer(info.ljust((k + 7) // 8, b"\x00")[: (k + 7) // 8], dtype=np.uint8))[:k]
    coded = ldpc_encode(bits, G)
    packed = np.packbits(coded)
    return packed.tobytes()


def _decode_llrs(llrs: np.ndarray, H: np.ndarray, G: np.ndarray, k: int, max_iter: int) -> Tuple[bytes, bool]:
    info = ldpc_decode_soft(llrs.astype(np.float32), H, max_iter=max_iter, algorithm="sum_product")
    info = np.asarray(info[:k], dtype=np.uint8)
    coded = ldpc_encode(info, G)
    syndrome_ok = bool(np.all((H @ coded) % 2 == 0))
    packed = np.packbits(info)
    nbytes = (k + 7) // 8
    return packed.tobytes()[:nbytes], syndrome_ok


def looks_like_signed_uncoded(pdu: bytes) -> bool:
    return len(pdu) >= AUTH_FRAME_SIZE + frame_format.VOICE_FRAMES_PER_SF * frame_format.VOICE_FRAME_SIZE and (
        len(pdu) % frame_format.VOICE_FRAME_SIZE
    ) != 0


def encode_superframe(assembled: bytes) -> bytes:
    Hv, Gv, nv, kv = voice_codec()
    out = bytearray()
    cursor = 0
    if looks_like_signed_uncoded(assembled):
        Ha, Ga, na, ka = auth64_codec()
        out += _encode_bytes(assembled[:AUTH_FRAME_SIZE], Ga, ka)
        cursor = AUTH_FRAME_SIZE
    fsz = frame_format.VOICE_FRAME_SIZE
    while cursor + fsz <= len(assembled):
        frame = assembled[cursor : cursor + fsz]
        info = frame[:VOICE_INFO_BYTES]
        out += _encode_bytes(info, Gv, kv)
        cursor += fsz
    return bytes(out)


def qpsk_symbols_to_llrs(symbols: np.ndarray, nbits: int, noise_var: float = 0.1) -> np.ndarray:
    nv = max(float(noise_var), 1e-6)
    scale = 2.0 * np.sqrt(2.0) / nv
    llr = np.empty(symbols.size * 2, dtype=np.float32)
    llr[0::2] = (scale * np.real(symbols)).astype(np.float32)
    llr[1::2] = (scale * np.imag(symbols)).astype(np.float32)
    return llr[:nbits]


def decode_superframe_llrs(llrs: np.ndarray, signed_hint: bool, max_iter: int = DEFAULT_MAX_ITER) -> Tuple[bytes, int]:
    Hv, Gv, nv, kv = voice_codec()
    frames = bytearray()
    failed = 0
    cursor = 0
    if signed_hint:
        Ha, Ga, na, ka = auth64_codec()
        info, ok = _decode_llrs(llrs[cursor : cursor + na], Ha, Ga, ka, max_iter)
        frames += info[:AUTH_FRAME_SIZE] if ok else bytes(AUTH_FRAME_SIZE)
        if not ok:
            failed += 1
        cursor += na
    fsz = frame_format.VOICE_FRAME_SIZE
    while cursor + nv <= len(llrs):
        info, ok = _decode_llrs(llrs[cursor : cursor + nv], Hv, Gv, kv, max_iter)
        frame = bytearray(fsz)
        if ok:
            frame[: min(VOICE_INFO_BYTES, fsz)] = info[: min(VOICE_INFO_BYTES, fsz)]
        else:
            frame[0] = 0x42
            failed += 1
        frames += frame
        cursor += nv
    return bytes(frames), failed


def coded_signed_llr_count() -> int:
    return 1536 + frame_format.VOICE_FRAMES_PER_SF * 576
