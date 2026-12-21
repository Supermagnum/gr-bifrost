# gr-sleipnir

## Table of Contents

- [About the Name](#about-the-name)
- [Overview](#overview)
- [Key Features](#key-features)
- [Legal and Appropriate Uses](#legal-and-appropriate-uses-for-amateur-radio)
- [Why Opus Over Codec2?](#why-opus-over-codec2)
- [System Architecture](#system-architecture)
- [Technical Specifications](#technical-specifications)
- [Performance](#performance)
- [Historical modulation notes](#historical-modulation-notes)
- [Requirements](#requirements)
- [Installation](#installation)
  - [1. Provide GNU Radio 4 and gr-opus](#1-provide-gnu-radio-4-and-gr-opus)
  - [2. Configure and build](#2-configure-and-build)
  - [3. Run unit tests](#3-run-unit-tests)
  - [4. Install headers and CMake package (optional)](#4-install-headers-and-cmake-package-optional)
  - [Troubleshooting CMake](#troubleshooting-cmake)
- [Usage](#usage)
- [Project Structure](#project-structure)
- [Documentation](#documentation)
  - [Supported: GNU Radio 4 module](#supported-gnu-radio-4-module)
  - [Historical: GNU Radio 3 era](#historical-gnu-radio-3-era)
- [Testing](#testing)
  - [CMake (supported)](#cmake-supported)
  - [Legacy Python suites](#legacy-python-suites)
  - [ITU VHF results](#itu-vhf-results)
  - [Reading the test results](#reading-the-test-results)
  - [WarpQ tables (historical context)](#warpq-tables-historical-context)
- [Status](#status)
- [Future Work](#future-work)
- [License](#license)
- [Contributing](#contributing)
- [Legal and Appropriate Uses](#legal-and-appropriate-uses-for-amateur-radio)
- [References](#references)

## Project status


### GNU Radio 4.0 (repository root)

This repository is the **CMake-based GR4 module** (**gr-sleipnir4**): header-only GR4 blocks, tests, and Python helpers built against **GNU Radio 4.0 RC2 or later** (typical prefix `/opt/gnuradio4-gcc`). It is independent of GR3-era GNU Radio installs on the machine: configure with `cmake -S .`, link against **gnuradio4** and **`gnuradio4::gr-opus`** (**required** for the PDU types used by the unit tests); **OpenSSL**, **gr-linux-crypto**, and **gr-nacl** are **optional** for signing/MAC-oriented features.

The module uses GR4's **unified scheduler** (**stream vs. message starvation** addressed compared to classical GR3 scheduling). **`test/`** holds **Boost.UT** C++ tests; **`python/sleipnir/`** exposes helpers mirroring the PDU layout (**`SuperframeAssembler.py`** / **`SuperframeParser.py`**, tooling and offline scripts).

**Example build:**

```bash
cmake -S . -B build \
  -DCMAKE_PREFIX_PATH="/opt/gnuradio4-gcc;<path-to-gr-opus>/gnuradio4/build" \
  -DCMAKE_CXX_COMPILER=g++-14
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
```

Module license: **GPLv3**.

## Current Status

### Current implementation

- **One QPSK stream.** TX maps assembled bytes to a single QPSK symbol stream. The ITU harness uses that same one-stream channel. The GR4 headers contain no 8-carrier modulator.
- **Opus at 48 kHz.** Voice uses 48 kHz mono, 40 ms frames (1920 samples), VOIP, CBR, 7800 bit/s. Each 40-byte packet is stored as 39 bytes in the voice frame.
- **48-byte frames, CRC-16, format version 2.** Voice and sync frames are 48 bytes. Bytes 46-47 hold CRC-16/CCITT-FALSE over bytes 0-45. Byte 45 is format version 2.
- **Soft-decision LDPC.** Voice uses `ldpc_voice_576_384.alist` (n=576, k=384, rate 2/3, 48 info bytes to 72 coded bytes). A 64-byte auth frame uses `ldpc_auth_1536_512.alist` (n=1536, k=512, rate 1/3). RX converts QPSK symbols to LLRs and soft-decodes. `--no-ldpc` keeps the uncoded ITU chain available.
- **SNR is Es/N0** on the QPSK symbol stream in the ITU test.
- **Audio I/O.** `WavAudioSource` / `WavAudioSink` read and write 48 kHz mono WAV files. When ALSA is found at configure time, `AlsaAudioSource` / `AlsaAudioSink` capture and play a soundcard device.
- **Sync and loss recovery.** GR4 RX correlates the sync word, realigns after repeated losses, rejects frames that fail CRC-16 or LDPC, and fills lost voice slots with Opus PLC.
- **Optional signing.** With OpenSSL, TX can prepend a 64-byte ECDSA auth frame. RX verifies it when `require_signatures=true`.
- **Text messaging (GR4):** `TextMessageAssembler` / `TextMessageParser`, superframe TEXT trailer, M17 KISS bridge (`python/sleipnir/kiss_bridge.py`).
- **ITU results:** coded 3-seed sweep in `tests/itu_vhf_results/coded_3seed/`.

---

**IMPORTANT NOTICE**: This is AI-generated code. The developer has a neurological condition that makes it impossible to use and learn traditional programming. The developer has put in a significant effort. This code might not work properly. Use at your own risk.

This code has not been reviewed by professional coders, it is a large task. If there are tests available in the codebase, please review those and their code.

---

A Experimental GNU Radio-based digital voice mode designed for amateur radio narrowband FM (NFM) channel spacing, utilizing modern audio codecs for superior voice quality compared to traditional codec2 implementations.

## Disclaimer and Liability

**Software Provided "As Is"**: This software is provided "as is," without any guarantees, warranties, or representations regarding its performance, reliability, functionality, or fitness for any particular purpose. The software may contain errors, bugs, or limitations that could affect its operation.

**Liability Limitations**: The authors, contributors, and distributors of this software are not liable for any damages, losses, or consequences resulting from the use, misuse, or inability to use this software. This includes, but is not limited to:
- Direct damages
- Indirect damages
- Incidental damages
- Consequential damages
- Loss of data
- Loss of profits
- Business interruption
- Personal injury or property damage

**User Responsibility**: Users are solely responsible for:
- Assessing the software's suitability for their intended use
- Verifying results against other reliable sources
- Ensuring compliance with all applicable laws and regulations
- Understanding and accepting the risks associated with using experimental software
- Taking appropriate precautions and backups before using the software

**No Warranty**: This software is distributed without warranty of any kind, either express or implied, including but not limited to warranties of merchantability, fitness for a particular purpose, or non-infringement.

By using this software, you acknowledge that you have read, understood, and agree to these terms. If you do not agree with these terms, do not use this software.

## About the Name

Sleipnir is the eight-legged horse of Odin, the Allfather in Norse mythology. According to the Prose Edda, Sleipnir was the finest of all horses, capable of traveling between the worlds of the gods, giants, and the dead. The name reflects the project's history and goals:

- **Eight legs**: From the earlier 8-carrier QPSK design. The current path is one QPSK stream. See [Historical modulation notes](#historical-modulation-notes).
- **Speed and reliability**: Sleipnir's legendary speed and ability to traverse difficult terrain mirrors the system's goal of providing fast, reliable digital voice communication
- **Connection between worlds**: Just as Sleipnir bridged the realms of Norse cosmology, this system bridges the gap between traditional ham radio and modern digital communication technology

The name embodies the project's ambition to be a superior mode of digital voice communication for amateur radio, carrying messages reliably across the airwaves.

## Overview

gr-sleipnir is an experimental digital voice communication system for ham radio. The current path uses one QPSK symbol stream, 48 kHz Opus, 48-byte CRC-16 version 2 frames, and soft-decision LDPC. The system is designed to fit within standard NFM channel spacing while providing improved audio quality over older codec2-based systems.

## Key Features

- **One QPSK stream**: Single-carrier QPSK on the current TX/RX and ITU paths
- **Modern Audio Codec**: Opus at 48 kHz, 40 ms, 7800 bit/s CBR
- **Forward Error Correction**: Soft-decision LDPC. Voice matrix n=576, k=384 (rate 2/3). Auth64 matrix n=1536, k=512 (rate 1/3)
- **Frame format**: 48-byte voice/sync frames with CRC-16/CCITT-FALSE and format version 2
- **NFM Channel Spacing**: Designed to operate within standard narrowband FM channel allocations
- **Voice Communication**: Primary digital voice mode; **UTF-8 text messaging** via 64-byte TEXT frames (M17-style callsigns, fragmentation, optional gr-linux-crypto when built with `HAVE_GR_LINUX_CRYPTO`)
- **Audio I/O**: WAV file source/sink, plus ALSA soundcard source/sink when ALSA is available
- **PTT Control**: GNU Radio 3 era notes only. The GR4 headers do not include a PTT block
- **GNU Radio Integration**: Built on GNU Radio 4, with GR3-era files still in the tree


## Why Opus Over Codec2?

Codec2 is a low-bitrate speech codec released in 2010, optimized for very low bandwidth (typically 1200-3200 bps). While effective for its era, codec2 has limitations:

- **Limited Audio Quality**: Designed for intelligibility over quality, resulting in robotic-sounding audio
- **Aging Technology**: Based on older speech coding techniques
- **Fixed Bitrates**: Limited flexibility in bitrate selection
- **Made for HF, not VHF bands**

Opus, standardized in 2012, represents a significant advancement:

- **Superior Quality**: Modern hybrid codec combining CELP and MDCT techniques
- **Adaptive Bitrate**: Supports bitrates from 6 kbps to 510 kbps with excellent quality at low rates
- **Low Latency**: Configurable frame sizes (2.5ms to 60ms) suitable for real-time communication
- **Robust Error Handling**: Better performance under adverse channel conditions
- **Wide Industry Adoption**: Used in modern VoIP, streaming, and communication systems

At comparable bitrates (e.g., 6-8 kbps), Opus provides noticeably better audio quality than codec2 while maintaining low latency suitable for ham radio applications.

## System Architecture

The system consists of two main components:

### 1. Current voice path

The GNU Radio 4 TX block emits an LDPC-coded superframe PDU. The Python ITU harness maps those coded bytes to one QPSK symbol stream, applies the channel, and feeds QPSK LLRs back to soft LDPC decode. GR4 RX accepts those LLRs, or already decoded frame bytes.

**Transmitter** (`SleipnirTxHier`):
- 48 kHz audio, from a WAV file or an ALSA capture device
- Opus encoder (40 ms, 7800 bit/s CBR, 39 stored bytes)
- Superframe assembly of 48-byte voice/sync frames with CRC-16 version 2
- Optional ECDSA auth frame when signing is enabled
- Optional LDPC encode (`ldpc_voice_576_384`, and `ldpc_auth_1536_512` when signed)
- Coded superframe PDU

**ITU channel**:
- One QPSK symbol stream from the coded or uncoded bytes
- Carrier offset and gain recovery from the known sync word
- QPSK LLRs

**Receiver** (`SleipnirRxHier`):
- QPSK LLRs on the production path
- Soft LDPC decode when LDPC is enabled
- Sync-word correlation and realignment after repeated losses
- Superframe parse with CRC-16 and type checks; lost frames use Opus PLC
- Opus decoder at 48 kHz
- 48 kHz audio to a WAV file or an ALSA playback device

### 2. gr-opus Module

The gr-opus module is a separate GNU Radio Out-of-Tree (OOT) module available at [https://github.com/Supermagnum/gr-opus](https://github.com/Supermagnum/gr-opus). It provides:
- Opus audio encoder block
- Opus audio decoder block
- Support for multiple sample rates (8kHz, 12kHz, 16kHz, 24kHz, 48kHz)
- Mono and stereo support
- Configurable bitrate and application profiles

## Technical Specifications

### QPSK and framing

- **Modulation**: One QPSK symbol stream, 2 bits per symbol
- **ITU channel clock**: 48000 symbols per second (`CHANNEL_SYMBOL_RATE_HZ`)
- **Audio**: Opus 48 kHz mono, 40 ms frames, 7800 bit/s CBR
- **Voice/sync frame**: 48 bytes, format version 2, CRC-16/CCITT-FALSE
- **Superframe**: 24 voice frames; unsigned with sync is 25 x 48 = 1200 bytes
- **LDPC voice**: n=576, k=384, rate 2/3; 48 info bytes become 72 coded bytes
- **LDPC auth64**: n=1536, k=512, rate 1/3; 64 info bytes become 192 coded bytes
- **LDPC auth32**: `ldpc_auth_768_256.alist`, n=768, k=256, rate 1/3
- **Decoder**: soft-decision sum-product, max 20 iterations on the superframe path
- **ITU SNR**: requested Es/N0 on the unit-power QPSK symbols

### General Specifications

- **Codec**: Opus (libopus in the ITU harness; GR4 `OpusVoiceCodec.hpp` uses the same 48 kHz / 7800 bit/s settings)
- **Channel Spacing**: Compatible with standard NFM spacing (typically 12.5 kHz or 25 kHz)
- **PTT Control**: Described in the GNU Radio 3 era notes. The GR4 module has no PTT block.
- **Audio devices**: WAV files always. ALSA `default` or `hw:X,Y` when CMake finds ALSA.

## Performance

These figures are from the coded ITU VHF sweep in `tests/itu_vhf_results/coded_3seed/`. Each scenario / SNR / offset row is the mean and sample standard deviation of 3 seeds. SNR is requested Es/N0 on one QPSK symbol stream. The chain is Opus 48 kHz, 48-byte CRC-16 version 2 frames, LDPC encode, QPSK LLRs, soft LDPC decode, then parse.

Operational SNR is the lowest requested Es/N0 at which mean FER is strictly less than 0.05. Vehicle rows do not reach that mean FER by 15 dB.

| Scenario | Op.SNR (mean FER < 5%) | FER mean at 15 dB | PESQ mean at 15 dB |
|----------|------------------------|-------------------|--------------------|
| rural_open | 6 dB | 0.0000 | 3.5995 |
| to_repeater | 7 dB | 0.0000 | 3.5995 |
| urban_stationary | 8 dB | 0.0133 | 3.1897 |
| walking_city | 12 dB | 0.0303 | 3.0020 |
| vehicle_50kmh | >15 dB | 0.1042 | 2.3742 |
| vehicle_120kmh | >15 dB | 0.1224 | 2.0181 |

On this speech clip, codec-only PESQ is 3.5995 and codec-only STOI is 0.9556. Rows with mean FER 0 report those same scores. Vehicle channels remain above the 5 percent mean-FER target at 15 dB. The earlier one-seed urban claim that negative CFO was clearly worse than positive CFO does not hold across the three seeds; seed-level FER and PESQ gaps change sign.

Graphs from the same mean table:

- [FER vs Es/N0](tests/itu_vhf_results/coded_3seed/fer_vs_snr.png)
- [PESQ vs Es/N0](tests/itu_vhf_results/coded_3seed/pesq_vs_snr.png)
- [BER after LDPC vs Es/N0](tests/itu_vhf_results/coded_3seed/ber_after_ldpc_vs_snr.png)
- [STOI vs Es/N0](tests/itu_vhf_results/coded_3seed/stoi_vs_snr.png)
- [urban_stationary CFO FER](tests/itu_vhf_results/coded_3seed/urban_stationary_cfo_fer_vs_snr.png)

![FER vs Es/N0](tests/itu_vhf_results/coded_3seed/fer_vs_snr.png)

![PESQ vs Es/N0](tests/itu_vhf_results/coded_3seed/pesq_vs_snr.png)

![BER after LDPC vs Es/N0](tests/itu_vhf_results/coded_3seed/ber_after_ldpc_vs_snr.png)

![STOI vs Es/N0](tests/itu_vhf_results/coded_3seed/stoi_vs_snr.png)

![urban_stationary CFO FER](tests/itu_vhf_results/coded_3seed/urban_stationary_cfo_fer_vs_snr.png)

The full 15 dB mean+/-std table is in [ITU VHF results](#itu-vhf-results). Column definitions are in [Reading the test results](#reading-the-test-results).

## Historical modulation notes

The following material is historical. It is not the current TX/RX or ITU path.

**4FSK and 8FSK.** An earlier GNU Radio 3 campaign tested 4FSK and 8FSK with WarpQ scoring. Reported Phase 3 figures included 4FSK waterfall SNR -1 dB, 8FSK waterfall SNR 0 to +1 dB, 4FSK FER floor 6.45 percent, 8FSK FER floor 6.92 percent, and a recommendation to use 8FSK as the primary mode with 4FSK as a weak-signal fallback. Those files lived under `test-results-files/`, which is not in this repository layout. Treat those numbers as context only.

**Eight-carrier QPSK.** The project name refers to eight legs. An earlier design described 8 parallel QPSK carriers at 900 baud per carrier, 1300 Hz spacing, RRC pulse shaping, and diversity combining. The GNU Radio 4 headers in this tree contain no 8-carrier modulator. `python/sleipnir/qpsk_8carrier_tx.py` still documents 8 carriers, and its `work` method sends every symbol through a single QPSK chain. Current results use one QPSK stream.

## Requirements

### GNU Radio 4 toolchain

- **GNU Radio 4.0** (RC2 or later) installed so CMake can **`find_package(gnuradio4)`** — typical install prefix **`/opt/gnuradio4-gcc`** (set **`CMAKE_PREFIX_PATH`** to your layout).
- **CMake 3.22** or later.
- **C++23** compiler; this project prefers **`g++-14`** or **`g++-15`** when auto-detected.
- **[gr-opus](https://github.com/Supermagnum/gr-opus)** built for **GNU Radio 4**, installed so **`gnuradio4-gr-opus`** appears under **`lib/cmake/`** (recommended; aligns Opus PDU types with the C++ blocks and tests).

Optional feature packages (enable when their CMake configs are on **`CMAKE_PREFIX_PATH`**):

- **OpenSSL** — signing-related compile definitions in the interface target.
- **[gr-linux-crypto](https://github.com/Supermagnum/gr-linux-crypto)** and **[gr-nacl](https://github.com/Supermagnum/gr-nacl)** — **GNU Radio 4** ports for Linux crypto / NaCl wiring when you use those code paths.

### Boost.UT (tests)

With **`GR_SLEIPNIR4_BUILD_TESTS=ON`** (default), CMake **FetchContent** pulls **Boost.UT** on first configure. You need working Git/HTTPS access from the build machine, or an offline mirror strategy.

### Python (optional scripts)

Diagnostic and channel scripts under **`tests/`** may require **NumPy**, **SciPy**, **pesq**, **pystoi**, etc. Use a **venv**; they are **not** required to compile the CMake library.

## Installation

#### 1. Provide GNU Radio 4 and gr-opus

Install or build **GNU Radio 4** and **gr-opus** for that stack. Note the install prefix that contains **`lib/cmake/gnuradio4/`** and **`lib/cmake/gnuradio4-gr-opus/`** (exact names match your gr-opus install).

#### 2. Configure and build

From the repository root:

```bash
cmake -S . -B build \
  -DCMAKE_PREFIX_PATH="/opt/gnuradio4-gcc;<path-to-gr-opus-install-prefix>" \
  -DCMAKE_CXX_COMPILER=g++-14
cmake --build build -j"$(nproc)"
```

#### 3. Run unit tests

```bash
ctest --test-dir build --output-on-failure
```

#### 4. Install headers and CMake package (optional)

```bash
cmake --install build --prefix /usr/local
```

Use a different **`--prefix`** or **DESTDIR** if you are packaging.

#### Troubleshooting CMake

**`gnuradio4` not found**

- Add the GNU Radio 4 install root to **`CMAKE_PREFIX_PATH`** (directory that contains **`lib/cmake/gnuradio4`**).

**`gnuradio4-gr-opus` not found**

- The project still configures; unit tests link the in-tree **`gnuradio4::gr-sleipnir`** target. Add gr-opus’s prefix to **`CMAKE_PREFIX_PATH`** when you want **`find_package(gnuradio4-gr-opus)`** to succeed.

**Boost.UT download fails**

- Allow network on first configure, or vendor **ut** and adjust **FetchContent** (advanced).

## Usage

### C++ blocks (GNU Radio 4)

Include **`include/gnuradio-4.0/sleipnir.hpp`** (or individual headers under **`include/gnuradio-4.0/sleipnir/`**) in your application. Link **`gnuradio4::gr-sleipnir`** after **`find_package(gr-sleipnir4)`** once the package is installed, or add the **`include/`** tree and link **`gnuradio4::gnuradio-core`** / **`gnuradio4::gnuradio-blocklib-core`** as the **CMakeLists.txt** does for tests.

**`test/qa_*.cpp`** shows how **SuperframeAssembler**, **SuperframeParser**, **TextMessageAssembler**, **TextMessageParser**, **SleipnirTxHier**, and **SleipnirRxHier** are driven from Boost.UT.

#### Text messaging (TX)

Wire blocks in message order:

1. **`TextMessageAssembler`** — `msg_in` property map: `text` (UTF-8, max 800 chars), `dst` (`"ALL"` or callsign), optional `src`.
2. **`TextMessageAssembler.frame_out`** → **`SuperframeAssembler.text_frame_in`** (64-byte PDU per fragment; queue until next voice superframe).
3. **`SuperframeAssembler`** — `opus_frames_in` as before; output superframe includes voice/sync frames plus optional TEXT trailer.

Settings on **`TextMessageAssembler`**: `src_callsign`, `enable_signing`, `enable_encryption`, `key_source` (`json` / `gnupg` / `galdralag`), `key_store_path`. Signing and encryption require **`gnuradio4-gr-linux-crypto`** at build time.

#### Text messaging (RX)

1. **`SuperframeParser`** splits TEXT trailer from voice PDU; **`text_frame_out`** emits each 64-byte fragment.
2. **`TextMessageParser.frame_in`** reassembles fragments; **`msg_out`** property map: `text`, `src`, `dst`, `verified`, `decrypted`, `msg_id`.

#### M17 KISS / LinHT

**`python/sleipnir/kiss_bridge.SleipnirKissBridge`** converts sleipnir TEXT frames to/from M17 full-packet KISS (port 1). **`contact_store.ContactStore`** resolves callsigns and public keys via gr-linux-crypto when available.

### Audio I/O

`WavAudioSource` and `WavAudioSink` use a `file_path` of a mono 16-bit WAV at 48 kHz. `AlsaAudioSource` and `AlsaAudioSink` use an ALSA `device` name and are built only when ALSA is found. Both emit or accept float32 samples for `SleipnirTxHier` and `SleipnirRxHier`.

### Python helpers

**`python/sleipnir/`** implements offline analogues of the PDU path (**`superframe_assembler.py`**, **`superframe_parser.py`**, **`text_message_assembler.py`**, **`text_message_parser.py`**, plus thin **`SuperframeAssembler.py`** / **`TextMessageAssembler.py`** shims). See **`python/README_SUPERFRAME.md`**. Add the repository **`python/`** directory to **`PYTHONPATH`** when running scripts.

Example (offline):

```python
from sleipnir.text_message_assembler import TextMessageAssembler
from sleipnir.text_message_parser import TextMessageParser
from sleipnir.superframe_assembler import SuperframeAssembler

asm = TextMessageAssembler(src_callsign="N0CALL")
parser = TextMessageParser(local_callsign="K1ABC")
sf = SuperframeAssembler(callsign="N0CALL")

frames = asm.assemble("Hello world", dst="K1ABC")
text_concat = b"".join(frames)
superframe = sf.assemble(opus_pdu_bytes, text_frames_concat=text_concat)

# RX side: extract text frames from superframe, feed parser
from sleipnir.superframe_parser import SuperframeParser
opus, stats, text_frames = SuperframeParser(local_callsign="K1ABC").parse(superframe)
for fr in text_frames:
    msg = parser.feed_frame(fr)
    if msg:
        print(msg.text, msg.src)
```

### Legacy GNU Radio 3 material

**`examples/*.grc`**, **`grc/`**, and much of **`tests/`** target the older Python OOT / Companion workflow. They are **not** exercised by **`ctest`** and may be missing dependencies after the GR4 promotion. Use them only if you are reviving that stack.

## Project Structure

GNU Radio 4 module layout at the repository root:

```
gr-sleipnir/
├── CMakeLists.txt                 # gr-sleipnir4 CMake project (interface library + install rules)
├── cmake/
│   ├── gr-sleipnir4-config.cmake.in
│   └── gnuradio4-gr-sleipnir.pc.in
├── include/
│   └── gnuradio-4.0/
│       ├── sleipnir.hpp                    # Convenience umbrella header
│       └── sleipnir/
│           ├── SuperframeAssembler.hpp
│           ├── SuperframeParser.hpp
│           ├── TextMessageAssembler.hpp
│           ├── TextMessageParser.hpp
│           ├── SleipnirTxHier.hpp
│           ├── SleipnirRxHier.hpp
│           ├── LdpcEncoder.hpp
│           ├── LdpcDecoder.hpp
│           ├── AudioIo.hpp
│           └── detail/
│               ├── SleipnirFrameFormat.hpp
│               ├── TextFrameFormat.hpp
│               ├── OpusVoiceCodec.hpp
│               ├── FrameSync.hpp
│               ├── CryptoHelpers.hpp
│               ├── LdpcCodec.hpp
│               └── LdpcSuperframe.hpp
├── python/
│   └── sleipnir/                  # PDU + text helpers (offline / tooling)
├── test/
│   ├── CMakeLists.txt
│   ├── qa_SuperframeAssembler.cpp
│   ├── qa_SuperframeParser.cpp
│   ├── qa_TextMessageAssembler.cpp
│   ├── qa_TextMessageParser.cpp
│   ├── qa_KissBridge.py
│   ├── qa_SleipnirTxHier.cpp
│   ├── qa_SleipnirRxHier.cpp
│   ├── qa_SuperframeSigning.cpp
│   ├── qa_AudioIo.cpp
│   ├── qa_LdpcCrc.cpp
│   └── qa_SignedNewFormat.cpp
├── README.md
├── docs/                          # Supplementary Markdown (historical / analysis)
├── examples/                      # GR3-era .grc material (legacy)
├── tests/                         # Python-based validation scripts (outside CMake `test/`)
├── grc/                           # Legacy GNU Radio Companion blocks (GR 3.x)
└── ldpc_matrices/                 # LDPC alist matrices used by GR4 and Python

Note: External **gr-opus** (GNU Radio 4 build): https://github.com/Supermagnum/gr-opus
```

## Documentation

### Supported: GNU Radio 4 module

- **`include/gnuradio-4.0/sleipnir/`** — block declarations (**SuperframeAssembler**, **SuperframeParser**, **TextMessageAssembler**, **TextMessageParser**, **LdpcEncoder**, **LdpcDecoder**, **SleipnirTxHier**, **SleipnirRxHier**, **AudioIo**).
- **`test/qa_*.cpp`** — runnable examples executed by **`ctest`**.
- **`cmake/gr-sleipnir4-config.cmake.in`** — CMake package template installed with **`cmake --install`**.
- **Python PDU helpers:** [python/README_SUPERFRAME.md](python/README_SUPERFRAME.md), [python/README_TX_MODULE.md](python/README_TX_MODULE.md), [python/README_RX_MODULE.md](python/README_RX_MODULE.md).

### Historical: GNU Radio 3 era

Markdown under **`docs/`**, Companion flowgraphs and notes under **`examples/`**, parity matrices under **`ldpc_matrices/`**, and assorted **`tests/*.md`** describe earlier **4FSK/8FSK** experiments, encryption, APRS/text paths, sync frames, PTT wiring, and LDPC assets. That material is **not** continuously validated by the GR4 **`ctest`** targets; use it as background while migrating flowgraphs.

Useful entry points:

- [Technical glossary](docs/TECHNICAL_GLOSSARY.md)
- [Contributing](docs/CONTRIBUTING.md)
- [Block usage guide](docs/BLOCK_USAGE_GUIDE.md) (historical GR Companion / Python hierarchy reference)
- [Examples index](examples/README_EXAMPLES.md) (lists **`examples/*.grc`**)
- Topic notes: [APRS and text](docs/APRS_TEXT_MESSAGING.md), [crypto integration](docs/CRYPTO_INTEGRATION.md), [crypto wiring](docs/CRYPTO_WIRING.md), [FER tracking](docs/FER_TRACKING.md), [channel thresholds](docs/CHANNEL_THRESHOLDS.md), [sync frame analysis](docs/SYNC_FRAME_ANALYSIS.md), [sync frame implementation](docs/SYNC_FRAME_IMPLEMENTATION.md), [superframe flowgraphs](examples/SUPERFRAME_FLOWGRAPHS.md), [PTT methods](examples/PTT_METHODS.md), [test-suite overview](tests/README_TESTING.md)

## Testing

### CMake (supported)

After a successful configure/build:

```bash
ctest --test-dir build --output-on-failure
```

This executes **`qa_SuperframeAssembler`**, **`qa_SuperframeParser`**, **`qa_SuperframeSigning`**, **`qa_TextMessageAssembler`**, **`qa_TextMessageParser`**, **`qa_KissBridge`** (pytest), **`qa_SleipnirTxHier`**, **`qa_SleipnirRxHier`**, **`qa_AudioIo`**, **`qa_LdpcCrc`**, and **`qa_SignedNewFormat`**. Disable them with **`cmake -D GR_SLEIPNIR4_BUILD_TESTS=OFF`** if you intentionally skip Boost.UT (**FetchContent**).

### Legacy Python suites

Older **`pytest`** scripts and **`tests/run_all_functionality_tests.sh`** targeted the Python OOT and **Companion** toolchain. References inside **`tests/README_TESTING.md`** may list removed files. Scripts that remain (such as **`tests/test_itu_vhf_channel.py`**) pull in **NumPy** / **SciPy** / optional **pesq** / **pystoi**. Treat those runs as **best-effort** until explicitly ported to GR4.

### ITU VHF results

`tests/test_itu_vhf_channel.py --ldpc` writes the coded 3-seed sweep to `tests/itu_vhf_results/coded_3seed/`. Per-seed rows are in `results.csv` / `results.json`. Means and spread are in `results_mean.csv` / `results_mean.json`. The summary is `SUMMARY.md`. `--no-ldpc` runs the uncoded chain. The chain is Opus encode, 48-byte frame assemble with CRC-16, LDPC encode, one QPSK symbol channel, QPSK LLRs, soft LDPC decode, parse, then Opus decode. Column meanings, units, and the FER under 5 percent target are in [Reading the test results](#reading-the-test-results).

The 15 dB rows from `results_mean.csv` (maximum SNR in the default sweep) are:

| Scenario | SNR (dB) | FER mean+/-std | BER before LDPC mean+/-std | BER after LDPC mean+/-std | PESQ mean+/-std | STOI mean+/-std |
|----------|----------|----------------|----------------------------|---------------------------|-----------------|-----------------|
| rural_open | 15 | 0.0000+/-0.0000 | 0.000000+/-0.000000 | 0.000000+/-0.000000 | 3.5995+/-0.0000 | 0.9556+/-0.0000 |
| rural_open_cfo_+1000Hz | 15 | 0.0000+/-0.0000 | 0.000002+/-0.000003 | 0.000000+/-0.000000 | 3.5995+/-0.0000 | 0.9556+/-0.0000 |
| rural_open_cfo_+100Hz | 15 | 0.0024+/-0.0042 | 0.000067+/-0.000117 | 0.000009+/-0.000016 | 3.4787+/-0.2093 | 0.9521+/-0.0061 |
| rural_open_cfo_+500Hz | 15 | 0.0000+/-0.0000 | 0.000000+/-0.000000 | 0.000000+/-0.000000 | 3.5995+/-0.0000 | 0.9556+/-0.0000 |
| rural_open_cfo_-1000Hz | 15 | 0.0000+/-0.0000 | 0.000000+/-0.000000 | 0.000000+/-0.000000 | 3.5995+/-0.0000 | 0.9556+/-0.0000 |
| rural_open_cfo_-100Hz | 15 | 0.0000+/-0.0000 | 0.000000+/-0.000000 | 0.000000+/-0.000000 | 3.5995+/-0.0000 | 0.9556+/-0.0000 |
| rural_open_cfo_-500Hz | 15 | 0.0000+/-0.0000 | 0.000000+/-0.000000 | 0.000000+/-0.000000 | 3.5995+/-0.0000 | 0.9556+/-0.0000 |
| to_repeater | 15 | 0.0000+/-0.0000 | 0.000000+/-0.000000 | 0.000000+/-0.000000 | 3.5995+/-0.0000 | 0.9556+/-0.0000 |
| to_repeater_cfo_+1000Hz | 15 | 0.0000+/-0.0000 | 0.000002+/-0.000003 | 0.000000+/-0.000000 | 3.5995+/-0.0000 | 0.9556+/-0.0000 |
| to_repeater_cfo_+100Hz | 15 | 0.0000+/-0.0000 | 0.000002+/-0.000003 | 0.000000+/-0.000000 | 3.5995+/-0.0000 | 0.9556+/-0.0000 |
| to_repeater_cfo_+500Hz | 15 | 0.0000+/-0.0000 | 0.000002+/-0.000003 | 0.000000+/-0.000000 | 3.5995+/-0.0000 | 0.9556+/-0.0000 |
| to_repeater_cfo_-1000Hz | 15 | 0.0000+/-0.0000 | 0.000051+/-0.000088 | 0.000000+/-0.000000 | 3.5995+/-0.0000 | 0.9556+/-0.0000 |
| to_repeater_cfo_-100Hz | 15 | 0.0000+/-0.0000 | 0.000009+/-0.000008 | 0.000000+/-0.000000 | 3.5995+/-0.0000 | 0.9556+/-0.0000 |
| to_repeater_cfo_-500Hz | 15 | 0.0000+/-0.0000 | 0.000076+/-0.000131 | 0.000000+/-0.000000 | 3.5995+/-0.0000 | 0.9556+/-0.0000 |
| urban_stationary | 15 | 0.0133+/-0.0117 | 0.002294+/-0.002127 | 0.001802+/-0.001635 | 3.1897+/-0.4238 | 0.9432+/-0.0157 |
| urban_stationary_cfo_+1000Hz | 15 | 0.0170+/-0.0151 | 0.001551+/-0.001590 | 0.000903+/-0.001095 | 3.0203+/-0.5161 | 0.9297+/-0.0242 |
| urban_stationary_cfo_+100Hz | 15 | 0.0145+/-0.0126 | 0.001267+/-0.001096 | 0.000660+/-0.000879 | 3.4042+/-0.3383 | 0.9479+/-0.0134 |
| urban_stationary_cfo_+500Hz | 15 | 0.0085+/-0.0147 | 0.001242+/-0.001971 | 0.000887+/-0.001536 | 3.4238+/-0.3044 | 0.9474+/-0.0143 |
| urban_stationary_cfo_-1000Hz | 15 | 0.0243+/-0.0237 | 0.003819+/-0.005611 | 0.003226+/-0.005441 | 3.3088+/-0.2538 | 0.9363+/-0.0195 |
| urban_stationary_cfo_-100Hz | 15 | 0.0145+/-0.0252 | 0.002963+/-0.005040 | 0.002446+/-0.004237 | 3.3205+/-0.4832 | 0.9347+/-0.0361 |
| urban_stationary_cfo_-500Hz | 15 | 0.0085+/-0.0147 | 0.001345+/-0.002275 | 0.000915+/-0.001585 | 3.5646+/-0.0605 | 0.9544+/-0.0020 |
| vehicle_120kmh | 15 | 0.1224+/-0.0283 | 0.023432+/-0.007937 | 0.017108+/-0.006677 | 2.0181+/-0.3280 | 0.8689+/-0.0349 |
| vehicle_120kmh_cfo_+1000Hz | 15 | 0.1152+/-0.0021 | 0.028045+/-0.003157 | 0.022058+/-0.002506 | 2.0826+/-0.1886 | 0.8643+/-0.0227 |
| vehicle_120kmh_cfo_+100Hz | 15 | 0.1042+/-0.0180 | 0.025173+/-0.008216 | 0.018210+/-0.006669 | 2.2109+/-0.2381 | 0.8891+/-0.0269 |
| vehicle_120kmh_cfo_+500Hz | 15 | 0.1224+/-0.0111 | 0.026080+/-0.008279 | 0.019745+/-0.005981 | 2.2252+/-0.1534 | 0.8941+/-0.0080 |
| vehicle_120kmh_cfo_-1000Hz | 15 | 0.1455+/-0.0221 | 0.029421+/-0.008180 | 0.021844+/-0.006859 | 1.8476+/-0.2635 | 0.8295+/-0.0364 |
| vehicle_120kmh_cfo_-100Hz | 15 | 0.1115+/-0.0055 | 0.026393+/-0.003992 | 0.020682+/-0.004148 | 2.2376+/-0.4685 | 0.8732+/-0.0198 |
| vehicle_120kmh_cfo_-500Hz | 15 | 0.1224+/-0.0509 | 0.024341+/-0.010694 | 0.018857+/-0.009550 | 1.9822+/-0.3406 | 0.8384+/-0.0591 |
| vehicle_50kmh | 15 | 0.1042+/-0.0291 | 0.017292+/-0.006820 | 0.013706+/-0.005208 | 2.3742+/-0.2550 | 0.8882+/-0.0275 |
| vehicle_50kmh_cfo_+1000Hz | 15 | 0.0958+/-0.0374 | 0.021469+/-0.009069 | 0.017598+/-0.007579 | 2.2501+/-0.4695 | 0.8701+/-0.0540 |
| vehicle_50kmh_cfo_+100Hz | 15 | 0.1188+/-0.0303 | 0.022450+/-0.013562 | 0.017566+/-0.012199 | 2.0679+/-0.3406 | 0.8633+/-0.0498 |
| vehicle_50kmh_cfo_+500Hz | 15 | 0.1055+/-0.0254 | 0.016536+/-0.008434 | 0.012191+/-0.007323 | 2.1612+/-0.1584 | 0.8706+/-0.0150 |
| vehicle_50kmh_cfo_-1000Hz | 15 | 0.0958+/-0.0213 | 0.017837+/-0.000938 | 0.014242+/-0.001389 | 2.3606+/-0.3509 | 0.8739+/-0.0565 |
| vehicle_50kmh_cfo_-100Hz | 15 | 0.0655+/-0.0364 | 0.009577+/-0.005584 | 0.007099+/-0.004691 | 2.5599+/-0.2636 | 0.8945+/-0.0282 |
| vehicle_50kmh_cfo_-500Hz | 15 | 0.0715+/-0.0236 | 0.010387+/-0.002874 | 0.007342+/-0.003163 | 2.4844+/-0.3938 | 0.8997+/-0.0218 |
| walking_city | 15 | 0.0303+/-0.0263 | 0.003946+/-0.004215 | 0.002813+/-0.003290 | 3.0020+/-0.5680 | 0.9199+/-0.0435 |
| walking_city_cfo_+1000Hz | 15 | 0.0364+/-0.0227 | 0.006429+/-0.005493 | 0.005152+/-0.004981 | 3.1013+/-0.1756 | 0.9316+/-0.0173 |
| walking_city_cfo_+100Hz | 15 | 0.0412+/-0.0373 | 0.004884+/-0.004105 | 0.003589+/-0.003137 | 2.9555+/-0.6082 | 0.9192+/-0.0364 |
| walking_city_cfo_+500Hz | 15 | 0.0230+/-0.0151 | 0.003426+/-0.002582 | 0.002547+/-0.002273 | 3.1718+/-0.3499 | 0.9377+/-0.0151 |
| walking_city_cfo_-1000Hz | 15 | 0.0485+/-0.0179 | 0.007818+/-0.001926 | 0.006199+/-0.002183 | 2.7993+/-0.2044 | 0.9089+/-0.0073 |
| walking_city_cfo_-100Hz | 15 | 0.0279+/-0.0242 | 0.005387+/-0.006940 | 0.004404+/-0.006120 | 3.0565+/-0.3113 | 0.9319+/-0.0196 |
| walking_city_cfo_-500Hz | 15 | 0.0315+/-0.0422 | 0.005886+/-0.009523 | 0.004561+/-0.007826 | 3.0979+/-0.4166 | 0.9279+/-0.0294 |

How to read each column: [Reading the test results](#reading-the-test-results).

Graphs for this sweep:

- [FER vs Es/N0](tests/itu_vhf_results/coded_3seed/fer_vs_snr.png)
- [PESQ vs Es/N0](tests/itu_vhf_results/coded_3seed/pesq_vs_snr.png)
- [BER after LDPC vs Es/N0](tests/itu_vhf_results/coded_3seed/ber_after_ldpc_vs_snr.png)
- [STOI vs Es/N0](tests/itu_vhf_results/coded_3seed/stoi_vs_snr.png)
- [urban_stationary CFO FER](tests/itu_vhf_results/coded_3seed/urban_stationary_cfo_fer_vs_snr.png)

### Reading the test results

This section describes the numbers printed by `tests/test_itu_vhf_channel.py` and stored in `tests/itu_vhf_results/coded_3seed/`. Definitions follow that script and the Python helpers it imports. The GNU Radio 4 C++ blocks assemble and parse the same 48-byte voice frames. The tables below were produced by the Python ITU path.

The default reference is `tests/itu_speech_ref.wav` (LJ Speech clip LJ001-0001, resampled to 48 kHz mono). The sweep uses 10 seconds, trimmed to whole 40 ms Opus frames (`tests/test_itu_vhf_channel.py:17-20`, `:811-817`, `:1192`). The run log reports 9.6 s at 48 kHz after that trim.

Each scenario / SNR / offset row is run with 3 seeds (`N_SEEDS = 3`). Reported means use the sample standard deviation across those seeds, plus min and max in `results_mean.csv`.

#### SNR

**Unit:** decibels (dB). **Sweep in this test:** -5 dB to +15 dB in 1 dB steps (`tests/test_itu_vhf_channel.py:17`, `:1189-1190`).

SNR here is the **requested Es/N0** applied to the QPSK symbol stream. Each complex sample in `apply_itu_symbol_channel` is one QPSK symbol (`tests/test_itu_vhf_channel.py:270-322`, `:600-603`). The channel sample rate passed in is `CHANNEL_SYMBOL_RATE_HZ = 48000` (`tests/test_itu_vhf_channel.py:101`, `:601`). That 48 kHz figure is the rate used for Doppler and frequency-offset time bases. Noise is added per symbol after the faded stream is scaled to unit mean power. The formula does not convert that figure into an NFM channel-bandwidth SNR.

After fading, the script scales the faded symbols so their mean power is 1 (`tests/test_itu_vhf_channel.py:308-310`). It then adds complex Gaussian noise with total power `1 / 10^(snr_db/10)`, split equally between I and Q (`tests/test_itu_vhf_channel.py:316-320`). Because the symbols already have unit mean power, requested SNR is Es/N0 on that symbol stream. The helper argument is named `digital_ebno_db`, but the value passed from the sweep is the CLI `snr_db` with no extra 3 dB Eb-to-Es conversion for QPSK (`tests/test_itu_vhf_channel.py:601-602`).

Higher requested SNR means less added noise and, in general, lower FER. A high requested SNR can still give a high FER when fading or a large frequency offset dominates.

#### FER

**Unit:** fraction, also readable as a percent. **Range:** 0 to 1. **Good:** below 0.05 (5 percent). **Bad:** 0.05 or higher. The summary table reports the lowest SNR at which **mean** FER is strictly less than 0.05 (`tests/test_itu_vhf_channel.py:1111-1114`).

One **frame** in this measurement is one 48-byte slice of the recovered superframe. The ITU chain sets `sync_frame_interval=1`, so each superframe is a 48-byte sync frame plus 24 voice frames (`tests/test_itu_vhf_channel.py:97`, `:531`). For the current 9.6 s clip the parser counts 275 frames (11 superframes times 25).

FER comes from the Python `SuperframeParser` after optional LDPC decode (`python/sleipnir/superframe_parser.py:44-46`, `:90-108`):

- A sync frame (pattern `0xDEADBEEFCAFEBABE`) with a valid CRC increments `total_frames_received` and is not an error.
- Any other 48-byte frame increments `total_frames_received`. The frame is lost if CRC-16 fails, the type byte is not voice `0x00`, or an optional payload compare does not match.
- LDPC decode failure is presented as an invalid frame by `decode_superframe_llrs` (`python/sleipnir/superframe_ldpc.py:115-117`).
- FER is `frame_error_count / total_frames_received`.
- If the recovered PDU length is not a multiple of 48, the Python parser returns without counting those bytes (`python/sleipnir/superframe_parser.py:65-76`).

FER of 0 means every counted frame was either a recognised sync frame or a voice frame whose CRC and type byte survived. FER of 0.0036 is one error in 275 frames.

The C++ `SuperframeParser` uses a related but different rule: it can accept a sync word within Hamming distance 6, can realign after losses, and with `require_signatures=true` it rejects unsigned or badly signed traffic (`include/gnuradio-4.0/sleipnir/SuperframeParser.hpp:53`, `:185-239`; `include/gnuradio-4.0/sleipnir/detail/FrameSync.hpp:16-17`). Those C++ counters are not the FER in the ITU tables.

#### BER before LDPC and BER after LDPC

**BER before LDPC** is the hard-sliced QPSK bit error rate on the coded air bytes, before soft decode.

**BER after LDPC** is the bit error rate on recovered 48-byte information frames after soft decode (`tests/test_itu_vhf_channel.py:610-629`).

When FER is 0, BER after LDPC is 0. BER before LDPC can still be slightly above 0 if the decoder corrected the channel bits.

#### PESQ

**Unit:** MOS-LQO score from ITU-T P.862. **Typical range:** about 1.0 to 4.5. Higher is better.

The test uses **narrowband** PESQ. `compute_pesq` resamples both waveforms to 8000 Hz and calls `pesq(..., "nb")` (`tests/test_itu_vhf_channel.py:723-740`). Alignment of the decoded audio happens first, up to 480 samples at the working sample rate (`tests/test_itu_vhf_channel.py:708-720`).

PESQ compares decoded speech with the original WAV, so it includes Opus coding loss even when FER is 0. On the current speech clip, encode-then-decode with the same `LibOpus` settings as the test, with no channel, gives PESQ **3.5995**. That measured value is the ceiling for these tables: several 15 dB rows with FER 0.0000 also report PESQ 3.5995. Scores well below 3.6 usually mean frame loss, concealment, or leftover demodulation errors.

#### STOI

**Unit:** dimensionless. **Range:** 0 to 1. Higher means the decoded speech envelope is closer to the reference. STOI is an intelligibility proxy.

`compute_stoi` runs `pystoi` with `extended=False` at the working sample rate (48 kHz after resampling) on the delay-aligned pair (`tests/test_itu_vhf_channel.py:743-755`). Codec-only STOI on the current clip is **0.9556**, which matches the FER 0 rows at 15 dB.

#### audio_snr_vs_ref_db

**Unit:** decibels (dB). `audio_snr_vs_ref_db` is the audio waveform SNR of the decoded PCM versus the reference WAV.

After `align_decoded`, `compute_snr_actual` treats the reference WAV as the signal and `reference - decoded` as noise: `10 * log10(mean(ref^2) / mean((ref-decoded)^2))`. If the residual is numerically zero the function returns 99. If the reference has no power it returns 0.

`audio_snr_vs_ref_db` can differ from the requested SNR because requested SNR is symbol Es/N0 on QPSK symbols, Opus is lossy, and frame errors trigger PLC. Codec-only `audio_snr_vs_ref_db` on the current clip is **8.16 dB**, which is what the FER 0 rows at 15 dB report.

#### channel_es_n0_db

**Unit:** decibels (dB). `channel_es_n0_db` is the measured Es/N0 on the received QPSK symbols.

The ITU channel returns both the noisy received symbols and the noiseless faded, power-normalised, CFO-rotated symbols. Es/N0 is `10 * log10(sum(|noiseless|^2) / sum(|noisy - noiseless|^2))` over the clip. Finite-sample noise makes this differ from the requested SNR.

#### Worked example (15 dB table)

Read the `rural_open` row at 15 dB with 0 Hz offset as follows: at a requested QPSK Es/N0 of 15 dB on the rural Rician model, mean FER across 3 seeds is 0.0000, BER before LDPC and BER after LDPC are 0, narrowband PESQ is 3.5995 and STOI is 0.9556, both equal to codec-only scores on this clip.

#### Other terms used in this README

**QPSK.** Quadrature phase-shift keying carries two bits per complex symbol. The ITU test maps assembled or LDPC-coded bytes with `bytes_to_qpsk`: even bits set I to +1 or -1, odd bits set Q, then the pair is scaled by `1/sqrt(2)` (`tests/test_itu_vhf_channel.py:343-349`). Recovery for BER before LDPC is a hard slice (`tests/test_itu_vhf_channel.py:352-357`). Soft decode uses `qpsk_symbols_to_llrs`. There is one symbol stream.

**LDPC.** Voice frames use `ldpc_matrices/ldpc_voice_576_384.alist` (n=576, k=384, rate 2/3). Signed auth uses `ldpc_auth_1536_512.alist` (n=1536, k=512, rate 1/3). RX converts equalised QPSK symbols to LLRs and runs soft-decision sum-product with max 20 iterations. GR4 `SleipnirTxHier` / `SleipnirRxHier` encode and decode the same matrices (`include/gnuradio-4.0/sleipnir/SleipnirTxHier.hpp:32-35`, `:122-123`; `include/gnuradio-4.0/sleipnir/SleipnirRxHier.hpp:53`, `:130-138`). `--no-ldpc` skips encode and decode.

**Rayleigh fading.** Each delayed tap is multiplied by a complex Jakes fade with no line-of-sight term. Scenarios `urban_stationary`, `walking_city`, `vehicle_50kmh`, and `vehicle_120kmh` use this model.

**Rician fading.** A steady line-of-sight phasor is added to the Jakes scatter. `rural_open` uses K = 4 dB and `to_repeater` uses K = 6 dB.

**Frequency offset.** A constant carrier error in hertz, applied after fading and before noise. Default offsets are 0, +/-100, +/-500, and +/-1000 Hz (`tests/test_itu_vhf_channel.py:98`). The receiver estimates offset from the known sync word over -1200 to +1200 Hz (`tests/test_itu_vhf_channel.py:388`).

**Opus.** Both the ITU `LibOpus` wrapper and GR4 `OpusVoiceCodec.hpp` use 48 kHz mono, 40 ms frames (1920 samples), VOIP application, CBR, and 7800 bit/s (`tests/test_itu_vhf_channel.py:116`; `include/gnuradio-4.0/sleipnir/detail/OpusVoiceCodec.hpp:23-28`). Each 40-byte packet is stored as 39 bytes in the voice frame.

**PLC.** Packet-loss concealment. If a voice slot is lost, the ITU decoder calls libopus with a null packet. GR4 `OpusVoiceDecoder::conceal` does the same (`include/gnuradio-4.0/sleipnir/detail/OpusVoiceCodec.hpp:185-197`).

**Superframe.** A group of 24 Opus voice frames. Unsigned layout without a sync frame is 24 times 48 bytes. With a sync frame it is 25 times 48 bytes (`include/gnuradio-4.0/sleipnir/SuperframeAssembler.hpp:33-37`). Optional 64-byte TEXT fragments can follow with a `TEXT` trailer. The ITU assembler uses `sync_frame_interval=1`.

**Sync frame.** A 48-byte marker whose first eight bytes are `0xDEADBEEFCAFEBABE`, with format version 2 and CRC-16 (`include/gnuradio-4.0/sleipnir/detail/SleipnirFrameFormat.hpp:17-39`). GR4 `SuperframeAssembler` inserts it on `sync_frame_interval` boundaries when signing is off (default interval 5). `SleipnirTxHier` prepends a sync frame on every superframe when signing is off.

**Auth frame and signing.** With `enable_signing=true`, `SuperframeAssembler` and `SleipnirTxHier` prepend a 64-byte ECDSA frame (`r||s`) over the assembled 24 voice frames and omit the sync frame (`include/gnuradio-4.0/sleipnir/SuperframeAssembler.hpp:40-42`, `:112-117`; `include/gnuradio-4.0/sleipnir/SleipnirTxHier.hpp:115-119`). A signed superframe is 64 + 24*48 = 1216 bytes (`include/gnuradio-4.0/sleipnir/detail/SleipnirFrameFormat.hpp:20`, `:30`). With `require_signatures=true`, `SuperframeParser` verifies that frame against `{callsign}.pem` under `public_key_store_path` and rejects a missing or invalid signature. The Python assembler and parser used by the ITU test raise if signing or signature checks are requested (`python/sleipnir/superframe_assembler.py:42-45`; `python/sleipnir/superframe_parser.py:48-50`). ITU FER therefore does not include signature failures.

### WarpQ tables (historical context)

Older automation reported **WarpQ** scores (**0 lowest** … **5 reference-like**) on decoded waveforms. Those benchmarks came from GR3-era harnesses and modulations; README tables farther above remain narrative context only.


## Status

This is an experimental project. The GR4 path encodes and decodes 48 kHz Opus, uses 48-byte CRC-16 version 2 frames, soft-decision LDPC, and WAV or ALSA audio I/O. The published channel figures are the coded 3-seed ITU symbol-channel sweep. On-air radio tests are not part of that sweep.

## Known Limitations

### High-SNR Audio Quality

On rural and to-repeater 15 dB rows with mean FER 0, decoded audio matches codec-only PESQ 3.5995 and STOI 0.9556. Urban, walking, and especially vehicle channels still lose frames at 15 dB, which lowers PESQ through Opus PLC.

### Frequency Offset Tolerance

The ITU path estimates carrier offset from the known sync word. Across the 3-seed coded sweep, a consistent urban_stationary advantage of negative CFO over positive CFO does not hold: seed-level FER and PESQ gaps change sign. See `tests/itu_vhf_results/coded_3seed/SUMMARY.md`.

### Frequency Stability Requirements

Use the 3-seed ITU tables for current CFO behaviour. Historical 4FSK/8FSK offset notes are in [Historical modulation notes](#historical-modulation-notes).

#### Hardware Compatibility

Most modern amateur transceivers with TCXO keep carrier error small. Budget radios without TCXO can drift farther.

#### Possible Future Enhancement

Automatic Frequency Control (AFC) implementation for residual offset after the current sync-word estimator.

## Why FER Matters

### Low FER = Good Performance

**FER < 1%:**
- 99+ frames out of 100 decode successfully
- Audio sounds clean and continuous
- Occasional frame loss (human ear interpolates)
- **Excellent quality**

**FER = 4-5%:**
- 95-96 frames out of 100 decode successfully
- 4-5 frames per 100 lost
- At 40ms per frame: ~160-200ms lost audio per 4 seconds
- May cause occasional clicks/warbles
- **Good quality, but not perfect**

**FER = 10-20%:**
- 80-90 frames out of 100 decode successfully
- Frequent dropouts
- Audio choppy but intelligible
- **Marginal quality**

**FER > 40%:**
- Less than 60% frames decode
- Severe dropout
- Difficult to understand
- **Poor quality**

### High FER = Poor Performance

**Comparison to internet voice:**
- VoIP typically: FER < 1% = "good quality"
- VoIP acceptable: FER < 5% = "usable"
- VoIP poor: FER > 10% = "degraded"

### High-SNR FER

The current path uses soft-decision LDPC and CRC-16. On the 3-seed coded sweep, rural and to-repeater 15 dB rows often have mean FER 0. Urban and walking rows can still have a small residual mean FER at 15 dB. Vehicle rows remain above 0.05 mean FER at 15 dB. There is no universal 4-5 percent FER floor on this chain.

## Future Work

WAV file I/O, ALSA soundcard I/O, CRC-16 frame checks, sync-word realignment, Opus PLC, and the 3-seed ITU sweep are already in the tree. Remaining work:

- On-air measurement with a transceiver. The published figures are the ITU symbol-channel sweep.
- Radio control on the GR4 path, including PTT. Current GR4 audio I/O is a WAV file or an ALSA device.
- Residual carrier tracking after the sync-word offset estimate.

## License

GPLv3

## Contributing

Contributions are welcome. Please ensure all code follows the project's coding standards and includes appropriate tests.

## Legal and Appropriate Uses for Amateur Radio

**Note**: The cryptographic features described below are **optional**. The system can operate without encryption or signing for basic voice communication.

### Digital Signatures (Optional Feature)

- **Cryptographically sign transmissions** to verify sender identity
- **Prevent callsign spoofing** through cryptographic authentication
- **Replace error-prone DTMF authentication** with secure digital signatures
- **Legal**: Digital signatures do not obscure content and are generally permitted in amateur radio

### Message Integrity

- **Detect transmission errors** through cryptographic integrity checks
- **Verify message authenticity** to ensure messages haven't been tampered with
- **Non-obscuring authentication tags** that verify but don't hide content
- **Legal**: Integrity verification does not hide message content

### Key Management Infrastructure

- **Secure key storage** using Nitrokey hardware security modules and kernel keyring
- **Off-air key exchange** using ECDH (Elliptic Curve Diffie-Hellman)
- **Authentication key distribution** for establishing trust relationships
- **Legal**: Key management does not encrypt on-air content

### Important Note

**Signing and verifying sender identity is NOT encryption**. Digital signatures provide authentication and integrity verification without obscuring the message content, making them appropriate for amateur radio use where encryption is generally prohibited.

### Experimental and Research Uses

For experiments or research on frequencies where encryption is legally permitted:

- Encryption may be used in accordance with local regulations
- Users must verify applicable frequency bands and regulations
- This module provides the technical capability; users are responsible for legal compliance

## References

- [Opus Codec](https://opus-codec.org/)
- [GNU Radio](https://www.gnuradio.org/)
- [Codec2](https://www.rowetel.com/?page_id=452)
- [gr-opus](https://github.com/Supermagnum/gr-opus) - Opus codec GNU Radio module
- [gr-linux-crypto](https://github.com/Supermagnum/gr-linux-crypto) - BrainpoolP256r1 and Linux crypto integration
