#!/usr/bin/env python3
"""
ITU VHF Channel Model Test Suite for gr-bifrost
=================================================

Tests the SuperframeAssembler -> SuperframeParser chain through ITU-R M.1225
VHF/UHF channel models appropriate for handheld rubber-duck antenna operation.

Channel scenarios modelled:
  1. Handheld urban stationary   -- Rayleigh, fd=1 Hz,  delay=2.5 us
  2. Handheld walking city       -- Rayleigh, fd=2 Hz,  delay=2.0 us
  3. Handheld in vehicle 50km/h  -- Rayleigh, fd=7 Hz,  delay=1.0 us
  4. Handheld in vehicle 120km/h -- Rayleigh, fd=16 Hz, delay=0.5 us
  5. Handheld rural open         -- Rician,   fd=1 Hz,  delay=0.5 us, K=4 dB
  6. Handheld to repeater        -- Rician,   fd=2 Hz,  delay=0.3 us, K=6 dB

SNR sweep: -5 dB to +15 dB in 1 dB steps per scenario.
Frequency offsets: 0 Hz on the base sweep, plus +/-100, +/-500 and +/-1000 Hz.
Each scenario / SNR / offset row is run with 3 seeds. Reported values are the
mean and spread (sample standard deviation, plus min and max) across those seeds.

Quality metrics:
  - FER from CRC-16 failures, LDPC decode failures, and type-byte checks on
    recovered 48-byte frames.
  - BER over compared recovered frame bits.
  - When LDPC is enabled: BER before LDPC on coded channel bits, BER after
    LDPC on recovered information bits. RX uses QPSK LLRs, not hard bits.
  - PESQ (ITU-T P.862) and STOI on Opus-decoded PCM versus the speech reference.
  - audio_snr_vs_ref_db: decoded-audio SNR versus the reference WAV.
  - channel_es_n0_db: measured Es/N0 on the received QPSK symbols from the
    actual noiseless faded symbols versus the added noise.
  - Requested snr_db is nominal Es/N0. Each QPSK symbol carries 2 coded bits,
    so coded-bit Eb/N0 is Es/N0 - 10*log10(2). The channel clock is 7500
    symbols/s, derived from 25 LDPC-coded 72-byte frames over 0.96 s.

Default reference:
    tests/itu_speech_ref.wav -- LJ Speech LJ001-0001, resampled to 48 kHz mono.
    Source: https://keithito.com/LJ-Speech-Dataset/ (clip LJ001-0001.wav)
    License: public domain (LibriVox / LJ Speech Dataset). See tests/itu_speech_ref.SOURCE.txt.
    tests/clean_pulse_60s.wav is retained for other uses and is not the default.

Usage:
    python3 test_itu_vhf_channel.py [--ref tests/itu_speech_ref.wav] [--out results/]
    python3 test_itu_vhf_channel.py --scenario 1 --snr_min 0 --snr_max 10
"""

from __future__ import annotations

import argparse
import csv
import ctypes
import ctypes.util
import json
import math
import os
import statistics
import sys
import time
import wave
import zlib
from concurrent.futures import ProcessPoolExecutor, as_completed
from dataclasses import dataclass, asdict
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import numpy as np
from scipy import signal as scipy_signal

try:
    from pesq import pesq as pesq_score
    HAVE_PESQ = True
except ImportError:
    HAVE_PESQ = False
    print("[WARN] pesq not installed -- PESQ scores will be skipped. pip install pesq")

try:
    from pystoi import stoi as stoi_score
    HAVE_STOI = True
except ImportError:
    HAVE_STOI = False
    print("[WARN] pystoi not installed -- STOI scores will be skipped. pip install pystoi")

BIFROST_PYTHON = Path(__file__).resolve().parents[1] / "python"
if BIFROST_PYTHON.is_dir():
    sys.path.insert(0, str(BIFROST_PYTHON))

try:
    from bifrost.superframe_assembler import SuperframeAssembler
    from bifrost.superframe_parser import SuperframeParser
    HAVE_BIFROST = True
except ImportError:
    HAVE_BIFROST = False
    print("[WARN] gr-bifrost GNU Radio-free Python analogue not found -- using stub for structure test.")
    print(f"       Expected: {BIFROST_PYTHON}")

VOICE_FRAMES_PER_SF = 24
OPUS_FRAME_SAMPLES = 1920
OPUS_STORED_BYTES = 39
OPUS_BYTES_PER_FRAME = 40
VOICE_FRAME_SIZE = 48
LDPC_CODED_VOICE_BYTES = 72
QPSK_BITS_PER_SYMBOL = 2
VOICE_FRAME_DURATION_S = 0.040
FRAMES_PER_UNSIGNED_SUPERFRAME = 25
SUPERFRAME_AUDIO_S = VOICE_FRAMES_PER_SF * VOICE_FRAME_DURATION_S
# Unsigned coded superframe: 25 frames * 72 coded bytes * 8 bits / 2 bits per QPSK symbol
# over the 24 * 40 ms of audio those frames carry.
CHANNEL_SYMBOL_RATE_HZ = (
    FRAMES_PER_UNSIGNED_SUPERFRAME
    * LDPC_CODED_VOICE_BYTES
    * 8
    / QPSK_BITS_PER_SYMBOL
    / SUPERFRAME_AUDIO_S
)
VHF_CARRIER_HZ = 150.0e6
SPEED_OF_LIGHT_M_S = 299792458.0
DEFAULT_FREQ_OFFSETS_HZ = (0, 100, -100, 500, -500, 1000, -1000)
N_SEEDS = 3
SEED_STRIDE = 10007
HERE = Path(__file__).resolve().parent
DEFAULT_REF = HERE / "itu_speech_ref.wav"


# ---------------------------------------------------------------------------
# libopus (same library used by gr-opus)
# ---------------------------------------------------------------------------

class LibOpus:
    OPUS_APPLICATION_VOIP = 2048
    OPUS_SET_BITRATE_REQUEST = 4002
    OPUS_SET_VBR_REQUEST = 4006
    OPUS_SET_VBR_CONSTRAINT_REQUEST = 4020

    def __init__(self, sample_rate: int = 48000, bitrate: int = 7800) -> None:
        libname = ctypes.util.find_library("opus") or "libopus.so.0"
        self.lib = ctypes.cdll.LoadLibrary(libname)
        self.sample_rate = sample_rate
        self.bitrate = bitrate
        self._bind()
        err = ctypes.c_int()
        self.enc = self.lib.opus_encoder_create(sample_rate, 1, self.OPUS_APPLICATION_VOIP, ctypes.byref(err))
        if err.value != 0 or not self.enc:
            raise RuntimeError(f"opus_encoder_create failed: {err.value}")
        self.dec = self.lib.opus_decoder_create(sample_rate, 1, ctypes.byref(err))
        if err.value != 0 or not self.dec:
            raise RuntimeError(f"opus_decoder_create failed: {err.value}")
        self._configure_encoder()

    def _configure_encoder(self) -> None:
        self.lib.opus_encoder_ctl(self.enc, self.OPUS_SET_BITRATE_REQUEST, ctypes.c_int(self.bitrate))
        self.lib.opus_encoder_ctl(self.enc, self.OPUS_SET_VBR_REQUEST, ctypes.c_int(0))
        self.lib.opus_encoder_ctl(self.enc, self.OPUS_SET_VBR_CONSTRAINT_REQUEST, ctypes.c_int(1))

    def _bind(self) -> None:
        self.lib.opus_encoder_create.restype = ctypes.c_void_p
        self.lib.opus_decoder_create.restype = ctypes.c_void_p
        self.lib.opus_encoder_ctl.restype = ctypes.c_int
        self.lib.opus_encode.restype = ctypes.c_int
        self.lib.opus_decode_float.restype = ctypes.c_int
        self.lib.opus_encoder_destroy.argtypes = [ctypes.c_void_p]
        self.lib.opus_decoder_destroy.argtypes = [ctypes.c_void_p]

    def close(self) -> None:
        if getattr(self, "enc", None):
            self.lib.opus_encoder_destroy(self.enc)
            self.enc = None
        if getattr(self, "dec", None):
            self.lib.opus_decoder_destroy(self.dec)
            self.dec = None

    def encode(self, pcm: np.ndarray) -> bytes:
        frame = np.zeros(OPUS_FRAME_SAMPLES, dtype=np.int16)
        n = min(len(pcm), OPUS_FRAME_SAMPLES)
        clipped = np.clip(pcm[:n], -1.0, 1.0)
        frame[:n] = (clipped * 32767.0).astype(np.int16)
        out = (ctypes.c_ubyte * 4000)()
        length = self.lib.opus_encode(
            self.enc,
            frame.ctypes.data_as(ctypes.POINTER(ctypes.c_int16)),
            OPUS_FRAME_SAMPLES,
            out,
            4000,
        )
        if length <= 0:
            return bytes(OPUS_STORED_BYTES)
        packet = bytes(out[:length])[:OPUS_STORED_BYTES]
        return packet.ljust(OPUS_STORED_BYTES, b"\x00")

    def decode(self, packet: Optional[bytes]) -> np.ndarray:
        pcm = (ctypes.c_float * OPUS_FRAME_SAMPLES)()
        if not packet:
            n = self.lib.opus_decode_float(self.dec, None, 0, pcm, OPUS_FRAME_SAMPLES, 0)
        else:
            buf = (ctypes.c_ubyte * len(packet)).from_buffer_copy(packet)
            n = self.lib.opus_decode_float(self.dec, buf, len(packet), pcm, OPUS_FRAME_SAMPLES, 0)
        if n != OPUS_FRAME_SAMPLES:
            n = self.lib.opus_decode_float(self.dec, None, 0, pcm, OPUS_FRAME_SAMPLES, 0)
        out = np.frombuffer(pcm, dtype=np.float32, count=OPUS_FRAME_SAMPLES).copy()
        return np.clip(out, -1.0, 1.0)

    def reset_encoder(self) -> None:
        err = ctypes.c_int()
        if self.enc:
            self.lib.opus_encoder_destroy(self.enc)
        self.enc = self.lib.opus_encoder_create(
            self.sample_rate, 1, self.OPUS_APPLICATION_VOIP, ctypes.byref(err)
        )
        if err.value != 0 or not self.enc:
            raise RuntimeError(f"opus_encoder_create failed: {err.value}")
        self._configure_encoder()

    def reset_decoder(self) -> None:
        err = ctypes.c_int()
        if self.dec:
            self.lib.opus_decoder_destroy(self.dec)
        self.dec = self.lib.opus_decoder_create(self.sample_rate, 1, ctypes.byref(err))


# ---------------------------------------------------------------------------
# ITU-R M.1225 channel tap profiles
# ---------------------------------------------------------------------------

VEHICULAR_A_TAPS = {
    "delays_us": [0.0, 0.31, 0.71, 1.09, 1.73, 2.51],
    "powers_db": [0.0, -1.0, -9.0, -10.0, -15.0, -20.0],
}

PEDESTRIAN_A_TAPS = {
    "delays_us": [0.0, 0.11, 0.19, 0.41],
    "powers_db": [0.0, -9.7, -19.2, -22.8],
}

RURAL_LOS_TAPS = {
    "delays_us": [0.0, 0.30],
    "powers_db": [0.0, -15.0],
}


@dataclass
class ChannelScenario:
    name: str
    model: str
    doppler_hz: float
    delay_profile: dict
    k_factor_db: float
    description: str


def doppler_hz(speed_kmh: float, carrier_hz: float = VHF_CARRIER_HZ) -> float:
    """Maximum Doppler shift fd = v * fc / c. Speed is converted from km/h to m/s."""
    speed_m_s = speed_kmh / 3.6
    return speed_m_s * carrier_hz / SPEED_OF_LIGHT_M_S


SCENARIOS = [
    ChannelScenario("urban_stationary", "rayleigh", doppler_hz(1.0), VEHICULAR_A_TAPS, 0.0,
                    "Handheld urban stationary -- 1 km/h residual motion, NLOS dominant"),
    ChannelScenario("walking_city", "rayleigh", doppler_hz(5.0), PEDESTRIAN_A_TAPS, 0.0,
                    "Handheld walking city -- 5 km/h, random orientation"),
    ChannelScenario("vehicle_50kmh", "rayleigh", doppler_hz(50.0), VEHICULAR_A_TAPS, 0.0,
                    "Handheld in vehicle 50 km/h -- window glass ~3 dB attenuation"),
    ChannelScenario("vehicle_120kmh", "rayleigh", doppler_hz(120.0), VEHICULAR_A_TAPS, 0.0,
                    "Handheld in vehicle 120 km/h -- rapid multipath evolution"),
    ChannelScenario("rural_open", "rician", doppler_hz(3.0), RURAL_LOS_TAPS, 4.0,
                    "Handheld rural open -- 3 km/h, partial LOS, low antenna height"),
    ChannelScenario("to_repeater", "rician", doppler_hz(5.0), RURAL_LOS_TAPS, 6.0,
                    "Handheld to elevated repeater -- 5 km/h, partial LOS, repeater high"),
]


def _jakes_fading(n: int, fd: float, sr: float, n_sinusoids: int = 16,
                  rng: Optional[np.random.Generator] = None) -> np.ndarray:
    if rng is None:
        rng = np.random.default_rng()
    t = np.arange(n) / sr
    h = np.zeros(n, dtype=complex)
    for k in range(1, n_sinusoids + 1):
        alpha_k = 2 * np.pi * k / n_sinusoids
        phi_k = rng.uniform(0, 2 * np.pi)
        h += np.exp(1j * (2 * np.pi * fd * np.cos(alpha_k) * t + phi_k))
    return h / np.sqrt(n_sinusoids)


def _fractional_delay(x: np.ndarray, delay_samp: float) -> np.ndarray:
    if delay_samp <= 0.0:
        return x
    n = np.arange(len(x), dtype=np.float64)
    src = n - delay_samp
    re = np.interp(src, n, np.real(x), left=0.0, right=0.0)
    im = np.interp(src, n, np.imag(x), left=0.0, right=0.0)
    return re + 1j * im


def apply_itu_symbol_channel(
    symbols: np.ndarray,
    sr: float,
    scenario: ChannelScenario,
    snr_db: float,
    freq_offset_hz: float = 0.0,
    seed: int = 42,
) -> Tuple[np.ndarray, np.ndarray]:
    """Apply ITU fading, AWGN and carrier frequency offset to complex symbols.

    Returns ``(noisy_symbols, noiseless_symbols)``. The noiseless stream is
    used to measure channel Es/N0 on the received symbols.
    """
    rng = np.random.default_rng(seed)
    n = len(symbols)
    tap_delays_us = scenario.delay_profile["delays_us"]
    tap_powers_db = scenario.delay_profile["powers_db"]
    tap_powers_lin = [10 ** (p / 10.0) for p in tap_powers_db]
    power_sum = sum(tap_powers_lin) or 1.0
    tap_amps = [math.sqrt(p / power_sum) for p in tap_powers_lin]

    output = np.zeros(n, dtype=complex)
    k_lin = 10 ** (scenario.k_factor_db / 10) if scenario.k_factor_db > 0 else 0.0

    for delay_us, amp in zip(tap_delays_us, tap_amps):
        fade = _jakes_fading(n, scenario.doppler_hz, sr, n_sinusoids=16, rng=rng)
        if scenario.model == "rician" and k_lin > 0:
            los_amplitude = np.sqrt(k_lin / (k_lin + 1))
            scatter_scale = np.sqrt(1.0 / (k_lin + 1))
            fade = los_amplitude + scatter_scale * fade
        # ITU VHF tap delays are microseconds. At the symbol rate they are far
        # below one symbol, so a sub-sample interpolator would only invent ISI.
        # Combine those taps as flat fading; apply a real delay only if it is
        # at least half a symbol.
        delay_samp = delay_us * 1e-6 * sr
        delayed = symbols if delay_samp < 0.5 else _fractional_delay(symbols, delay_samp)
        output += amp * fade * delayed

    # Do not rescale each superframe back to unit power. That normalisation
    # hides deep fades by restoring the faded amplitude before noise is added.
    # Transmit symbols already have unit energy, and the tap powers sum to 1,
    # so the nominal Es is 1. Noise is set from the requested Es/N0 against
    # that nominal energy. Instantaneous fades change the received Es/N0.

    if freq_offset_hz:
        t = np.arange(n) / sr
        output *= np.exp(1j * 2.0 * np.pi * freq_offset_hz * t)

    snr_lin = 10 ** (snr_db / 10.0)
    noise_power = 1.0 / snr_lin
    noise = np.sqrt(noise_power / 2.0) * (
        rng.standard_normal(n) + 1j * rng.standard_normal(n)
    )
    noiseless = output.copy()
    return noiseless + noise, noiseless


def measure_channel_es_n0_db(noisy: np.ndarray, noiseless: np.ndarray) -> Tuple[float, float, float]:
    """Measured Es/N0 from received symbols: mean |noiseless|^2 / mean |noise|^2.

    The noiseless stream is the faded, CFO-rotated channel output before AWGN.
    The noise is the difference between the received symbols and that noiseless
    stream. Requested SNR is nominal Es/N0 against unit transmit symbol energy.
    Measured Es/N0 follows the fade and is not a copy of the requested SNR.
    """
    n = min(len(noisy), len(noiseless))
    if n <= 0:
        return 0.0, 0.0, 0.0
    signal = noiseless[:n]
    noise = noisy[:n] - signal
    sig_energy = float(np.sum(np.abs(signal) ** 2))
    noise_energy = float(np.sum(np.abs(noise) ** 2))
    return sig_energy, noise_energy, float(n)


def bytes_to_qpsk(data: bytes) -> np.ndarray:
    bits = np.unpackbits(np.frombuffer(data, dtype=np.uint8))
    if bits.size % 2:
        bits = np.append(bits, 0)
    i = 1.0 - 2.0 * bits[0::2].astype(np.float64)
    q = 1.0 - 2.0 * bits[1::2].astype(np.float64)
    return (i + 1j * q) / math.sqrt(2.0)


def qpsk_to_bytes(symbols: np.ndarray, nbytes: int) -> bytes:
    bits = np.empty(symbols.size * 2, dtype=np.uint8)
    bits[0::2] = (np.real(symbols) < 0).astype(np.uint8)
    bits[1::2] = (np.imag(symbols) < 0).astype(np.uint8)
    packed = np.packbits(bits)
    return packed[:nbytes].tobytes().ljust(nbytes, b"\x00")


def equalize_from_sync(
    rx: np.ndarray,
    tx_bytes: bytes,
    last_gain: complex,
    sample_rate: float,
    coded: bool = False,
) -> Tuple[np.ndarray, complex]:
    """Estimate carrier offset and complex gain from the known sync word."""
    from bifrost import frame_format as ff

    tx = bytes_to_qpsk(tx_bytes)
    n = min(len(rx), len(tx))
    rx = rx[:n].copy()
    tx = tx[:n]
    gain = last_gain
    coded_air = bool(coded)
    uncoded_sync = (not coded_air) and tx_bytes[:8] == ff.build_sync_frame(0)[:8]
    if (uncoded_sync or coded_air) and n >= 32:
        if coded_air:
            pilot_len = min(n, 288)
        else:
            pilot_len = (VOICE_FRAME_SIZE * 4) if n >= (VOICE_FRAME_SIZE * 4) else 32
        pilot_rx = rx[:pilot_len]
        pilot_tx = tx[:pilot_len]
        t_p = np.arange(pilot_len, dtype=np.float64)
        metric0 = float(np.abs(np.vdot(pilot_tx, pilot_rx)))
        best_cfo = 0.0
        best_metric = metric0
        for cand in range(-1200, 1201, 5):
            mixed = pilot_rx * np.exp(-1j * 2.0 * np.pi * cand * t_p / sample_rate)
            metric = float(np.abs(np.vdot(pilot_tx, mixed)))
            if metric > best_metric:
                best_metric = metric
                best_cfo = float(cand)
        if abs(best_cfo) >= 1.0 and best_metric > metric0 * 1.02:
            for cand in range(int(best_cfo) - 20, int(best_cfo) + 21):
                mixed = pilot_rx * np.exp(-1j * 2.0 * np.pi * cand * t_p / sample_rate)
                metric = float(np.abs(np.vdot(pilot_tx, mixed)))
                if metric > best_metric:
                    best_metric = metric
                    best_cfo = float(cand)
            t = np.arange(n, dtype=np.float64)
            rx *= np.exp(-1j * 2.0 * np.pi * best_cfo * t / sample_rate)
            pilot_rx = rx[:pilot_len]
        denom = np.vdot(pilot_tx, pilot_tx)
        if abs(denom) > 0:
            gain = np.vdot(pilot_tx, pilot_rx) / denom
        if abs(gain) < 1e-12:
            gain = 1.0 + 0.0j
        rx = _track_frame_pilots(rx, tx_bytes, coded=coded_air)
        return rx, gain
    if abs(gain) < 1e-12:
        gain = 1.0 + 0.0j
    return rx / gain, gain


def _track_frame_pilots(rx: np.ndarray, tx_bytes: bytes, block: int = 8, coded: bool = False) -> np.ndarray:
    """Track the flat-fading gain using protocol pilots and QPSK decisions.

    Uncoded frames are 48 bytes / 192 QPSK symbols. LDPC-coded voice frames are
    72 bytes / 288 QPSK symbols. Known TX symbols re-anchor absolute phase.
    """
    from bifrost import frame_format as ff

    frame_bytes = 72 if coded else VOICE_FRAME_SIZE
    nframes = len(tx_bytes) // frame_bytes
    out = np.empty_like(rx)
    gain = 1.0 + 0.0j
    scale = 1.0 / math.sqrt(2.0)
    symbols_per_frame = frame_bytes * 4
    voice_pilots = np.concatenate([bytes_to_qpsk(b"\x00"), bytes_to_qpsk(b"\x00")])

    for fi in range(nframes):
        start = fi * symbols_per_frame
        if start + symbols_per_frame > len(rx):
            break
        frame = tx_bytes[fi * frame_bytes : (fi + 1) * frame_bytes]
        if (not coded) and frame[:8] == ff.build_sync_frame(0)[:8]:
            ref = bytes_to_qpsk(frame[:8])
            slp = rx[start : start + 32]
        elif coded:
            ref = bytes_to_qpsk(frame[:2])
            slp = rx[start : start + 8]
        else:
            ref = voice_pilots
            slp = np.concatenate([rx[start : start + 4], rx[start + 47 * 4 : start + 48 * 4]])
        denom = np.vdot(ref, ref)
        if abs(denom) > 0:
            measured = np.vdot(ref, slp) / denom
            if abs(measured) > 0.12:
                gain = measured if fi == 0 else (0.25 * gain + 0.75 * measured)

        stop = start + symbols_per_frame
        for b0 in range(start, stop, block):
            b1 = min(stop, b0 + block)
            sl = rx[b0:b1]
            eq = sl / gain if abs(gain) > 1e-12 else sl
            out[b0:b1] = eq
            decided = ((np.where(np.real(eq) >= 0.0, 1.0, -1.0)
                        + 1j * np.where(np.imag(eq) >= 0.0, 1.0, -1.0)) * scale)
            dden = np.vdot(decided, decided)
            if abs(dden) > 0:
                measured = np.vdot(decided, sl) / dden
                if abs(measured) > 0.15:
                    gain = 0.25 * gain + 0.75 * measured

    tail = nframes * symbols_per_frame
    if tail < len(rx):
        gain_safe = gain if abs(gain) > 1e-12 else 1.0 + 0.0j
        out[tail:] = rx[tail:] / gain_safe
    return out


# ---------------------------------------------------------------------------
# WAV helpers
# ---------------------------------------------------------------------------

def load_wav(path: str) -> Tuple[np.ndarray, int]:
    with wave.open(path, "rb") as w:
        sr = w.getframerate()
        sw = w.getsampwidth()
        nch = w.getnchannels()
        raw = w.readframes(w.getnframes())
    if sw == 2:
        s = np.frombuffer(raw, dtype=np.int16).astype(np.float32) / 32768.0
    elif sw == 4:
        s = np.frombuffer(raw, dtype=np.int32).astype(np.float32) / 2147483648.0
    else:
        raise ValueError(f"Unsupported sample width: {sw}")
    if nch > 1:
        s = s.reshape(-1, nch)[:, 0]
    return s, sr


def resample_to_48k(samples: np.ndarray, sr: int) -> Tuple[np.ndarray, int]:
    if sr == 48000:
        return samples.astype(np.float32), 48000
    n_out = int(round(len(samples) * 48000 / sr))
    out = scipy_signal.resample(samples, n_out).astype(np.float32)
    return out, 48000


# ---------------------------------------------------------------------------
# Codec + PDU chain
# ---------------------------------------------------------------------------

class BifrostChainStub:
    def process(self, audio, sr, es_n0_db=0.0, rng=None, freq_offset_hz=0.0):
        decoded = audio.astype(np.float32) * np.float32(0.5)
        stats = {
            "frame_error_rate": 1.0,
            "frame_errors": 0,
            "total_frames": 0,
            "ber": 1.0,
            "bit_errors": 0,
            "total_bits": 0,
            "ber_before_ldpc": 1.0,
            "ber_after_ldpc": 1.0,
            "channel_es_n0_db": 0.0,
            "sync_detected": False,
        }
        return decoded, stats


class BifrostChain:
    """
    float audio -> Opus CBR -> SuperframeAssembler -> QPSK ITU channel
    -> SuperframeParser -> Opus decode / PLC
    """

    def __init__(self, callsign: str = "N0CALL", enable_ldpc: bool = True):
        self.assembler = SuperframeAssembler(callsign=callsign, sync_frame_interval=1)
        self.parser = SuperframeParser(local_callsign=callsign)
        self.codec = LibOpus()
        self.enable_ldpc = bool(enable_ldpc)

    def close(self) -> None:
        self.codec.close()

    def process(
        self,
        audio: np.ndarray,
        sr: int,
        es_n0_db: float,
        rng: np.random.Generator,
        scenario: Optional[ChannelScenario] = None,
        freq_offset_hz: float = 0.0,
        seed: int = 42,
    ) -> Tuple[np.ndarray, dict]:
        from bifrost import frame_format as ff

        self.assembler.reset()
        self.parser.reset()
        self.codec.reset_encoder()
        self.codec.reset_decoder()

        if sr != 48000:
            audio, sr = resample_to_48k(audio, sr)

        n_frames = len(audio) // OPUS_FRAME_SAMPLES
        packets: List[bytes] = []
        for i in range(n_frames):
            chunk = audio[i * OPUS_FRAME_SAMPLES : (i + 1) * OPUS_FRAME_SAMPLES]
            packets.append(self.codec.encode(chunk))

        # Superframes carry 24 voice packets. Pad a trailing partial group with
        # encoded silence so every Opus frame of the reference is transmitted.
        n_pad = (-len(packets)) % VOICE_FRAMES_PER_SF
        if n_pad:
            silence = np.zeros(OPUS_FRAME_SAMPLES, dtype=np.float32)
            for _ in range(n_pad):
                packets.append(self.codec.encode(silence))

        n_sf = len(packets) // VOICE_FRAMES_PER_SF
        decoded_chunks: List[np.ndarray] = []
        last_sync = False
        scenario = scenario or SCENARIOS[0]
        last_gain = 1.0 + 0.0j
        bit_errors = 0
        total_bits = 0
        bit_errors_before = 0
        total_bits_before = 0
        bit_errors_after = 0
        total_bits_after = 0
        chan_sig_energy = 0.0
        chan_noise_energy = 0.0
        from bifrost.superframe_ldpc import (
            coded_signed_llr_count,
            decode_superframe_llrs,
            encode_superframe,
            looks_like_signed_uncoded,
            qpsk_symbols_to_llrs,
        )

        for blk in range(n_sf):
            group = packets[blk * VOICE_FRAMES_PER_SF : (blk + 1) * VOICE_FRAMES_PER_SF]
            opus_pdu = b"".join(p.ljust(OPUS_BYTES_PER_FRAME, b"\x00") for p in group)
            assembled = self.assembler.assemble(opus_pdu)
            tx_air = encode_superframe(assembled) if self.enable_ldpc else assembled
            symbols = bytes_to_qpsk(tx_air)
            rx, noiseless = apply_itu_symbol_channel(
                symbols, CHANNEL_SYMBOL_RATE_HZ, scenario, float(es_n0_db),
                freq_offset_hz=freq_offset_hz, seed=seed + blk,
            )
            sig_e, noise_e, _n_sym = measure_channel_es_n0_db(rx, noiseless)
            chan_sig_energy += sig_e
            chan_noise_energy += noise_e
            rx_eq, last_gain = equalize_from_sync(
                rx, tx_air, last_gain, CHANNEL_SYMBOL_RATE_HZ, coded=self.enable_ldpc
            )
            hard_air = qpsk_to_bytes(rx_eq, len(tx_air))
            tx_bits = np.unpackbits(np.frombuffer(tx_air, dtype=np.uint8))
            rx_bits = np.unpackbits(np.frombuffer(hard_air, dtype=np.uint8))
            ncmp = min(tx_bits.size, rx_bits.size)
            bit_errors_before += int(np.sum(tx_bits[:ncmp] != rx_bits[:ncmp]))
            total_bits_before += int(ncmp)
            if self.enable_ldpc:
                noise_var = max(noise_e / max(_n_sym, 1.0), 1e-6)
                llrs = qpsk_symbols_to_llrs(rx_eq, rx_eq.size * 2, noise_var=noise_var)
                signed_hint = looks_like_signed_uncoded(assembled) or (
                    llrs.size >= coded_signed_llr_count()
                )
                recovered, _failed = decode_superframe_llrs(llrs, signed_hint=signed_hint)
            else:
                recovered = hard_air
            info_tx = np.unpackbits(np.frombuffer(assembled, dtype=np.uint8))
            info_rx = np.unpackbits(np.frombuffer(recovered.ljust(len(assembled), b"\x00")[: len(assembled)], dtype=np.uint8))
            ninfo = min(info_tx.size, info_rx.size)
            bit_errors_after += int(np.sum(info_tx[:ninfo] != info_rx[:ninfo]))
            total_bits_after += int(ninfo)
            _opus_bytes, pstats, _text = self.parser.parse(recovered)
            last_sync = bool(pstats.get("sync_detected", False))

            fsz = int(ff.VOICE_FRAME_SIZE)
            n_tx = len(assembled) // fsz
            voice_seen = 0
            for fi in range(n_tx):
                tx_fr = assembled[fi * fsz : (fi + 1) * fsz]
                rx_fr = recovered[fi * fsz : (fi + 1) * fsz]
                if len(rx_fr) < fsz:
                    rx_fr = rx_fr.ljust(fsz, b"\x00")
                xor = bytes(a ^ b for a, b in zip(tx_fr, rx_fr))
                bit_errors += sum(int(b).bit_count() for b in xor)
                total_bits += fsz * 8
                payload_lost = (not ff.check_frame_crc(rx_fr)) or int(rx_fr[0]) != int(ff.FRAME_TYPE_VOICE)
                if ff.is_sync_frame(tx_fr):
                    continue
                voice_seen += 1
                if payload_lost:
                    decoded_chunks.append(self.codec.decode(None))
                    continue
                pkt = bytes(rx_fr[1 : 1 + int(ff.OPUS_STORED_BYTES)])
                decoded_chunks.append(self.codec.decode(pkt))
            while voice_seen < VOICE_FRAMES_PER_SF:
                decoded_chunks.append(self.codec.decode(None))
                voice_seen += 1

        if len(decoded_chunks) > n_frames:
            decoded_chunks = decoded_chunks[:n_frames]
        decoded = (
            np.concatenate(decoded_chunks)
            if decoded_chunks
            else np.zeros(0, dtype=np.float32)
        )
        if decoded.size < len(audio):
            decoded = np.pad(decoded, (0, max(0, len(audio) - decoded.size))).astype(np.float32)
        else:
            decoded = decoded[: len(audio)].astype(np.float32)

        total_frames = int(self.parser.total_frames_received)
        frame_errors = int(self.parser.frame_error_count)
        fer = float(frame_errors) / float(total_frames) if total_frames > 0 else 1.0
        ber = float(bit_errors) / float(total_bits) if total_bits > 0 else 1.0
        ber_before = float(bit_errors_before) / float(total_bits_before) if total_bits_before > 0 else 1.0
        ber_after = float(bit_errors_after) / float(total_bits_after) if total_bits_after > 0 else 1.0
        if chan_sig_energy <= 1e-30:
            channel_es_n0_db = 0.0
        elif chan_noise_energy <= 1e-30:
            channel_es_n0_db = 99.0
        else:
            channel_es_n0_db = round(float(10.0 * np.log10(chan_sig_energy / chan_noise_energy)), 2)
        stats = {
            "frame_error_rate": round(fer, 4),
            "frame_errors": frame_errors,
            "total_frames": total_frames,
            "ber": round(ber, 6),
            "bit_errors": bit_errors,
            "total_bits": total_bits,
            "ber_before_ldpc": round(ber_before, 6),
            "ber_after_ldpc": round(ber_after, 6),
            "channel_es_n0_db": channel_es_n0_db,
            "sync_detected": last_sync,
        }
        _ = rng
        return decoded, stats


# ---------------------------------------------------------------------------
# Quality metrics
# ---------------------------------------------------------------------------

def _finite_pair(reference: np.ndarray, degraded: np.ndarray) -> Tuple[np.ndarray, np.ndarray]:
    n = min(len(reference), len(degraded))
    ref = np.nan_to_num(reference[:n].astype(np.float64), nan=0.0, posinf=0.0, neginf=0.0)
    deg = np.nan_to_num(degraded[:n].astype(np.float64), nan=0.0, posinf=0.0, neginf=0.0)
    return ref, deg


def align_decoded(reference: np.ndarray, degraded: np.ndarray, max_delay: int = 480) -> np.ndarray:
    ref, deg = _finite_pair(reference, degraded)
    if ref.size < max_delay + 16 or deg.size < max_delay + 16:
        return deg.astype(np.float32)
    window = min(len(ref), 16000)
    r = ref[:window] - np.mean(ref[:window])
    corr = scipy_signal.correlate(deg[: window + max_delay], r, mode="valid")
    best_delay = int(np.argmax(corr)) if corr.size else 0
    best_delay = min(max(best_delay, 0), max_delay)
    aligned = np.zeros_like(ref)
    src = deg[best_delay:]
    aligned[: src.size] = src[: aligned.size]
    return aligned.astype(np.float32)


def compute_pesq(reference: np.ndarray, degraded: np.ndarray, sr: int) -> Optional[float]:
    if not HAVE_PESQ:
        return None
    target_sr = 8000
    ref, deg = _finite_pair(reference, degraded)
    if sr != target_sr:
        ref = scipy_signal.resample_poly(ref, target_sr, sr)
        deg = scipy_signal.resample_poly(deg, target_sr, sr)
    n = min(len(ref), len(deg))
    if n < target_sr // 4:
        return None
    try:
        score = pesq_score(target_sr, ref[:n].astype(np.float32), deg[:n].astype(np.float32), "nb")
        if not np.isfinite(score):
            return None
        return round(float(score), 4)
    except Exception:
        return None


def compute_stoi(reference: np.ndarray, degraded: np.ndarray, sr: int) -> Optional[float]:
    if not HAVE_STOI:
        return None
    ref, deg = _finite_pair(reference, degraded)
    if ref.size < sr // 4:
        return None
    try:
        score = stoi_score(ref, deg, sr, extended=False)
        if not np.isfinite(score):
            return None
        return round(float(score), 4)
    except Exception:
        return None


def compute_snr_actual(reference: np.ndarray, degraded: np.ndarray) -> float:
    ref, deg = _finite_pair(reference, degraded)
    noise = ref - deg
    sig_p = float(np.mean(ref ** 2))
    noise_p = float(np.mean(noise ** 2))
    if sig_p <= 1e-30:
        return 0.0
    if noise_p <= 1e-30:
        return 99.0
    return round(float(10.0 * np.log10(sig_p / noise_p)), 2)


# ---------------------------------------------------------------------------
# Result dataclass
# ---------------------------------------------------------------------------

@dataclass
class TestResult:
    scenario: str
    snr_db: float
    freq_offset_hz: float
    seed_index: int
    seed: int
    fer: float
    frame_errors: int
    total_frames: int
    ber: float
    bit_errors: int
    total_bits: int
    ber_before_ldpc: float
    ber_after_ldpc: float
    sync_detected: bool
    pesq: Optional[float]
    stoi: Optional[float]
    audio_snr_vs_ref_db: float
    channel_es_n0_db: float
    elapsed_s: float


def _base_seed(scenario_name: str, snr_db: float, freq_offset_hz: float) -> int:
    return (
        42
        + int(snr_db)
        + int(freq_offset_hz)
        + (zlib.adler32(scenario_name.encode("utf-8")) & 0x7FFFFFFF)
    ) & 0xFFFFFFFF


def _row_seeds(scenario_name: str, snr_db: float, freq_offset_hz: float) -> List[int]:
    base = _base_seed(scenario_name, snr_db, freq_offset_hz)
    return [(base + i * SEED_STRIDE) & 0xFFFFFFFF for i in range(N_SEEDS)]


def _prepare_reference(ref_path: str, duration_s: float) -> Tuple[np.ndarray, int]:
    reference, sr = load_wav(ref_path)
    reference, sr = resample_to_48k(reference, sr)
    max_samples = int(sr * duration_s)
    reference = reference[:max_samples]
    n_keep = (len(reference) // OPUS_FRAME_SAMPLES) * OPUS_FRAME_SAMPLES
    return reference[:n_keep], sr


def _metric_spread(values: List[float]) -> Dict[str, Optional[float]]:
    finite = [float(v) for v in values if v is not None and np.isfinite(v)]
    if not finite:
        return {"mean": None, "std": None, "min": None, "max": None, "n": 0}
    mean = float(statistics.fmean(finite))
    std = float(statistics.stdev(finite)) if len(finite) > 1 else 0.0
    return {
        "mean": round(mean, 6),
        "std": round(std, 6),
        "min": round(min(finite), 6),
        "max": round(max(finite), 6),
        "n": len(finite),
    }


def _run_one_point(task: Tuple) -> TestResult:
    (
        ref_path,
        duration_s,
        callsign,
        scenario,
        tag,
        snr_db,
        freq_offset_hz,
        seed_index,
        seed,
        enable_ldpc,
    ) = task
    reference, sr = _prepare_reference(ref_path, duration_s)
    t0 = time.monotonic()
    if HAVE_BIFROST:
        chain = BifrostChain(callsign=callsign, enable_ldpc=enable_ldpc)
    else:
        chain = BifrostChainStub()
    try:
        rng = np.random.default_rng(seed)
        decoded, stats = chain.process(
            reference, sr, float(snr_db), rng,
            scenario=scenario,
            freq_offset_hz=float(freq_offset_hz),
            seed=seed,
        )
    finally:
        if hasattr(chain, "close"):
            chain.close()
    aligned = align_decoded(reference, decoded)
    pesq_val = compute_pesq(reference, aligned, sr)
    stoi_val = compute_stoi(reference, aligned, sr)
    audio_snr = compute_snr_actual(reference, aligned)
    elapsed = time.monotonic() - t0
    return TestResult(
        scenario=tag,
        snr_db=float(snr_db),
        freq_offset_hz=float(freq_offset_hz),
        seed_index=int(seed_index),
        seed=int(seed),
        fer=stats["frame_error_rate"],
        frame_errors=stats["frame_errors"],
        total_frames=stats["total_frames"],
        ber=stats["ber"],
        bit_errors=stats["bit_errors"],
        total_bits=stats["total_bits"],
        ber_before_ldpc=stats["ber_before_ldpc"],
        ber_after_ldpc=stats["ber_after_ldpc"],
        sync_detected=stats["sync_detected"],
        pesq=pesq_val,
        stoi=stoi_val,
        audio_snr_vs_ref_db=audio_snr,
        channel_es_n0_db=stats["channel_es_n0_db"],
        elapsed_s=round(elapsed, 3),
    )


# ---------------------------------------------------------------------------
# Main sweep
# ---------------------------------------------------------------------------

def run_sweep(
    ref_path: str,
    scenarios: List[ChannelScenario],
    snr_range: range,
    out_dir: str,
    freq_offsets: List[int],
    duration_s: float = 10.0,
    callsign: str = "N0CALL",
    verbose: bool = True,
    enable_ldpc: bool = True,
    jobs: int = 1,
) -> List[TestResult]:

    os.makedirs(out_dir, exist_ok=True)
    reference, sr = _prepare_reference(ref_path, duration_s)

    if HAVE_BIFROST:
        chain_name = (
            "bifrost Opus + PDU + LDPC + QPSK ITU channel + LLR LDPC decode + parser"
            if enable_ldpc
            else "bifrost Opus + PDU + uncoded QPSK ITU channel + parser"
        )
    else:
        chain_name = "stub (gr-bifrost GR4 not found)"

    print("\ngr-bifrost ITU VHF Channel Test")
    print(f"Chain:     {chain_name}")
    print(f"Reference: {ref_path}  ({len(reference)/sr:.1f}s @ {sr} Hz)")
    print(f"SNR range: {snr_range.start} to {snr_range.stop-1} dB ({len(snr_range)} steps)")
    print(f"Offsets:   {freq_offsets} Hz")
    print(f"Scenarios: {len(scenarios)}")
    print(f"Seeds:     {N_SEEDS} per row")
    print(f"Jobs:      {jobs}")
    print(f"Output:    {out_dir}")
    print("=" * 70)

    tasks: List[Tuple] = []
    for scenario in scenarios:
        for freq_offset_hz in freq_offsets:
            tag = scenario.name if freq_offset_hz == 0 else f"{scenario.name}_cfo_{freq_offset_hz:+d}Hz"
            for snr_db in snr_range:
                for seed_index, seed in enumerate(_row_seeds(scenario.name, float(snr_db), float(freq_offset_hz))):
                    tasks.append((
                        ref_path,
                        duration_s,
                        callsign,
                        scenario,
                        tag,
                        float(snr_db),
                        float(freq_offset_hz),
                        seed_index,
                        seed,
                        bool(enable_ldpc),
                    ))

    partial_path = os.path.join(out_dir, "results_partial.jsonl")
    completed = _load_partial_results(partial_path)
    pending: List[Tuple] = []
    results: List[TestResult] = []
    for task in tasks:
        key = (task[4], float(task[5]), float(task[6]), int(task[7]), int(task[8]))
        prior = completed.get(key)
        if prior is not None:
            results.append(prior)
        else:
            pending.append(task)

    done = len(results)
    total = len(tasks)
    if results:
        print(f"Resume:    {done} seed runs already in {partial_path}")

    def _record(result: TestResult) -> None:
        nonlocal done
        results.append(result)
        _append_partial_result(partial_path, result)
        done += 1
        if verbose:
            _print_seed_result(result, done, total)

    if pending:
        if jobs <= 1:
            for task in pending:
                _record(_run_one_point(task))
        else:
            with ProcessPoolExecutor(max_workers=jobs) as pool:
                futures = {pool.submit(_run_one_point, task): task for task in pending}
                for fut in as_completed(futures):
                    _record(fut.result())

    results.sort(key=lambda r: (r.scenario, r.freq_offset_hz, r.snr_db, r.seed_index))
    return results


def _result_key(result: TestResult) -> Tuple[str, float, float, int, int]:
    return (result.scenario, float(result.snr_db), float(result.freq_offset_hz), int(result.seed_index), int(result.seed))


def _load_partial_results(path: str) -> Dict[Tuple[str, float, float, int, int], TestResult]:
    loaded: Dict[Tuple[str, float, float, int, int], TestResult] = {}
    if not os.path.exists(path):
        return loaded
    with open(path) as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            row = json.loads(line)
            result = TestResult(**row)
            loaded[_result_key(result)] = result
    return loaded


def _append_partial_result(path: str, result: TestResult) -> None:
    with open(path, "a") as f:
        f.write(json.dumps(asdict(result)) + "\n")
        f.flush()
        os.fsync(f.fileno())


def _print_seed_result(result: TestResult, done: int, total: int) -> None:
    pesq_str = f"{result.pesq:6.3f}" if result.pesq is not None else "   n/a"
    stoi_str = f"{result.stoi:6.3f}" if result.stoi is not None else "   n/a"
    print(
        f"  [{done:>4}/{total}] {result.scenario:<32} snr={result.snr_db:>5.1f} "
        f"seed={result.seed_index} fer={result.fer:.4f} ber={result.ber:.6f} "
        f"ber_before={result.ber_before_ldpc:.6f} ber_after={result.ber_after_ldpc:.6f} "
        f"pesq={pesq_str} stoi={stoi_str} aud={result.audio_snr_vs_ref_db:>7.2f} "
        f"esn0={result.channel_es_n0_db:>7.2f}",
        flush=True,
    )


def write_csv(results: List[TestResult], path: str) -> None:
    with open(path, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(asdict(results[0]).keys()))
        w.writeheader()
        for r in results:
            w.writerow(asdict(r))
    print(f"\nCSV  -> {path}")


def write_json(results: List[TestResult], path: str) -> None:
    with open(path, "w") as f:
        json.dump([asdict(r) for r in results], f, indent=2)
    print(f"JSON -> {path}")


def aggregate_rows(results: List[TestResult]) -> List[dict]:
    grouped: Dict[Tuple[str, float, float], List[TestResult]] = {}
    for r in results:
        grouped.setdefault((r.scenario, r.snr_db, r.freq_offset_hz), []).append(r)

    rows: List[dict] = []
    for (scenario, snr_db, freq_offset_hz), group in grouped.items():
        group = sorted(group, key=lambda x: x.seed_index)
        row = {
            "scenario": scenario,
            "snr_db": snr_db,
            "freq_offset_hz": freq_offset_hz,
            "n_seeds": len(group),
        }
        for metric in (
            "fer",
            "ber",
            "ber_before_ldpc",
            "ber_after_ldpc",
            "pesq",
            "stoi",
            "audio_snr_vs_ref_db",
            "channel_es_n0_db",
        ):
            spread = _metric_spread([getattr(g, metric) for g in group])
            row[f"{metric}_mean"] = spread["mean"]
            row[f"{metric}_std"] = spread["std"]
            row[f"{metric}_min"] = spread["min"]
            row[f"{metric}_max"] = spread["max"]
        rows.append(row)
    rows.sort(key=lambda r: (r["scenario"], r["freq_offset_hz"], r["snr_db"]))
    return rows


def write_aggregate_csv(rows: List[dict], path: str) -> None:
    with open(path, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys()))
        w.writeheader()
        for row in rows:
            w.writerow(row)
    print(f"CSV  -> {path}")


def write_summary(results: List[TestResult], path: str) -> None:
    aggregates = aggregate_rows(results)
    by_scenario: Dict[str, List[dict]] = {}
    for row in aggregates:
        by_scenario.setdefault(row["scenario"], []).append(row)

    lines = [
        "# gr-bifrost ITU VHF Channel Test Summary\n",
        "## Rubber duck antenna, handheld operation\n",
        "## Channel: ITU-R M.1225 QPSK symbols, Quality: ITU-T P.862 PESQ on Opus PCM\n",
        f"## Seeds per row: {N_SEEDS}. Values are mean +/- sample std across seeds.\n\n",
        "| Scenario | Op.SNR (FER mean<5%) | FER mean at max SNR | BER mean at max SNR | "
        "BER before LDPC mean | BER after LDPC mean | "
        "PESQ mean at max SNR | STOI mean at max SNR | audio_snr_vs_ref_db mean | "
        "channel_es_n0_db mean | Notes |\n",
        "|----------|----------------------|---------------------|---------------------|"
        "----------------------|---------------------|"
        "----------------------|----------------------|--------------------------|"
        "-----------------------|-------|\n",
    ]

    for name, res in by_scenario.items():
        op_snr = ">{} dB".format(max(r["snr_db"] for r in res))
        for r in sorted(res, key=lambda x: x["snr_db"]):
            if r["fer_mean"] is not None and r["fer_mean"] < 0.05:
                op_snr = f"{r['snr_db']:.0f} dB"
                break
        top = max(res, key=lambda x: x["snr_db"])
        note = (
            f"df={res[0]['freq_offset_hz']:.0f}Hz "
            f"fer_std={top['fer_std']} pesq_std={top['pesq_std']}"
        )
        lines.append(
            f"| {name} | {op_snr} | {top['fer_mean']} | {top['ber_mean']} | "
            f"{top['ber_before_ldpc_mean']} | {top['ber_after_ldpc_mean']} | "
            f"{top['pesq_mean']} | {top['stoi_mean']} | {top['audio_snr_vs_ref_db_mean']} | "
            f"{top['channel_es_n0_db_mean']} | {note} |\n"
        )

    lines.append("\n## urban_stationary negative CFO versus positive CFO\n\n")
    lines.append(
        "Compared at the same absolute offset and SNR, using the three seed values. "
        "A difference holds up when the mean FER or PESQ gap keeps the same sign on every seed "
        "or when the seed ranges do not overlap.\n\n"
    )
    lines.append(
        "| Offset Hz | SNR | FER- mean | FER+ mean | FER- seeds | FER+ seeds | "
        "PESQ- mean | PESQ+ mean | PESQ- seeds | PESQ+ seeds |\n"
    )
    lines.append(
        "|-----------|-----|-----------|-----------|------------|------------|"
        "------------|------------|-------------|-------------|\n"
    )

    seed_map: Dict[Tuple[str, float, float, int], TestResult] = {}
    for r in results:
        seed_map[(r.scenario, r.snr_db, r.freq_offset_hz, r.seed_index)] = r

    for offset in (100, 500, 1000):
        neg_name = f"urban_stationary_cfo_{-offset:+d}Hz"
        pos_name = f"urban_stationary_cfo_{offset:+d}Hz"
        snrs = sorted({r.snr_db for r in results if r.scenario in (neg_name, pos_name)})
        for snr_db in snrs:
            if snr_db not in (0.0, 5.0, 10.0, 15.0) and snr_db != max(snrs):
                continue
            neg_rows = [seed_map.get((neg_name, snr_db, float(-offset), i)) for i in range(N_SEEDS)]
            pos_rows = [seed_map.get((pos_name, snr_db, float(offset), i)) for i in range(N_SEEDS)]
            if any(x is None for x in neg_rows + pos_rows):
                continue
            fer_neg = [x.fer for x in neg_rows]
            fer_pos = [x.fer for x in pos_rows]
            pesq_neg = [x.pesq for x in neg_rows]
            pesq_pos = [x.pesq for x in pos_rows]
            pesq_neg_finite = [v for v in pesq_neg if v is not None]
            pesq_pos_finite = [v for v in pesq_pos if v is not None]
            pesq_neg_mean = f"{statistics.fmean(pesq_neg_finite):.3f}" if pesq_neg_finite else "n/a"
            pesq_pos_mean = f"{statistics.fmean(pesq_pos_finite):.3f}" if pesq_pos_finite else "n/a"
            lines.append(
                f"| {offset} | {snr_db:.0f} | {statistics.fmean(fer_neg):.4f} | "
                f"{statistics.fmean(fer_pos):.4f} | "
                f"{','.join(f'{v:.4f}' for v in fer_neg)} | "
                f"{','.join(f'{v:.4f}' for v in fer_pos)} | "
                f"{pesq_neg_mean} | "
                f"{pesq_pos_mean} | "
                f"{','.join('n/a' if v is None else f'{v:.3f}' for v in pesq_neg)} | "
                f"{','.join('n/a' if v is None else f'{v:.3f}' for v in pesq_pos)} |\n"
            )

    with open(path, "w") as f:
        f.writelines(lines)
    print(f"MD   -> {path}")


def main():
    parser = argparse.ArgumentParser(
        description="gr-bifrost ITU VHF channel model test suite"
    )
    parser.add_argument("--ref", default=str(DEFAULT_REF), help="Reference WAV file")
    parser.add_argument("--out", default=str(HERE / "itu_vhf_results"),
                        help="Output directory for CSV/JSON/Markdown results")
    parser.add_argument("--callsign", default="N0CALL")
    parser.add_argument("--snr_min", type=int, default=-5)
    parser.add_argument("--snr_max", type=int, default=15)
    parser.add_argument("--scenario", type=int, default=None, help="Run only scenario N (1-6)")
    parser.add_argument("--duration", type=float, default=10.0, help="Seconds of reference audio")
    parser.add_argument("--freq_offset", type=int, action="append", default=None,
                        help="Frequency offset Hz; repeatable. Default: 0 and +/-100/500/1000")
    parser.add_argument("--quiet", action="store_true")
    parser.add_argument("--ldpc", dest="enable_ldpc", action="store_true", default=True,
                        help="Enable LDPC encode and soft decode (default)")
    parser.add_argument("--no-ldpc", dest="enable_ldpc", action="store_false",
                        help="Run the uncoded chain")
    parser.add_argument("--jobs", type=int, default=max(1, os.cpu_count() or 1),
                        help="Worker processes for the sweep")
    args = parser.parse_args()

    if not Path(args.ref).exists():
        print(f"ERROR: Reference WAV not found: {args.ref}")
        sys.exit(1)

    selected = SCENARIOS
    if args.scenario is not None:
        idx = args.scenario - 1
        if not 0 <= idx < len(SCENARIOS):
            print(f"ERROR: --scenario must be 1-{len(SCENARIOS)}")
            sys.exit(1)
        selected = [SCENARIOS[idx]]

    freq_offsets = args.freq_offset if args.freq_offset else list(DEFAULT_FREQ_OFFSETS_HZ)
    snr_range = range(args.snr_min, args.snr_max + 1)

    t_total = time.monotonic()
    results = run_sweep(
        ref_path=args.ref,
        scenarios=selected,
        snr_range=snr_range,
        out_dir=args.out,
        freq_offsets=freq_offsets,
        duration_s=args.duration,
        callsign=args.callsign,
        verbose=not args.quiet,
        enable_ldpc=bool(args.enable_ldpc),
        jobs=max(1, int(args.jobs)),
    )
    elapsed = time.monotonic() - t_total

    print(f"\n{'='*70}")
    print(f"Total test time: {elapsed:.1f}s  ({len(results)} seed runs)")

    write_csv(results, os.path.join(args.out, "results.csv"))
    write_json(results, os.path.join(args.out, "results.json"))
    aggregates = aggregate_rows(results)
    write_aggregate_csv(aggregates, os.path.join(args.out, "results_mean.csv"))
    with open(os.path.join(args.out, "results_mean.json"), "w") as f:
        json.dump(aggregates, f, indent=2)
    print(f"JSON -> {os.path.join(args.out, 'results_mean.json')}")
    write_summary(results, os.path.join(args.out, "SUMMARY.md"))

    print("\nDone.")


if __name__ == "__main__":
    main()
