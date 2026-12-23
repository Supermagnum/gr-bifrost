# gr-bifrost


## Table of Contents

- [About the Name](#about-the-name)
- [Overview](#overview)
- [Key Features](#key-features)
- [Legal and Appropriate Uses](#legal-and-appropriate-uses-for-amateur-radio)
- [Why Opus Over Codec2?](#why-opus-over-codec2)
- [System Architecture](#system-architecture)
- [Technical Specifications](#technical-specifications)
- [Bifrost for dummies](#bifrost-for-dummies)
- [Performance](#performance)
- [P25 Phase 1 and DMR comparison](#p25-phase-1-and-dmr-comparison)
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

This repository is the **CMake-based GR4 module** (**gr-bifrost4**): header-only GR4 blocks, tests, and Python helpers built against **GNU Radio 4.0 RC2 or later** (typical prefix `/opt/gnuradio4-gcc`). It is independent of GR3-era GNU Radio installs on the machine: configure with `cmake -S .`, link against **gnuradio4** and **`gnuradio4::gr-opus`** (**required** for the PDU types used by the unit tests); **OpenSSL**, **gr-linux-crypto**, and **gr-nacl** are **optional** for signing/MAC-oriented features.

The module uses GR4's **unified scheduler** (**stream vs. message starvation** addressed compared to classical GR3 scheduling). **`test/`** holds **Boost.UT** C++ tests; **`python/bifrost/`** exposes helpers mirroring the PDU layout (**`SuperframeAssembler.py`** / **`SuperframeParser.py`**, tooling and offline scripts).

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
- **Text messaging (GR4):** `TextMessageAssembler` / `TextMessageParser`, superframe TEXT trailer, M17 KISS bridge (`python/bifrost/kiss_bridge.py`).
- **ITU results:** coded 3-seed sweep in `tests/itu_vhf_results/coded_3seed_7500/`.

---

**IMPORTANT NOTICE**: This is AI-generated code. The developer has a neurological condition that makes it impossible to use and learn traditional programming. The developer has put in a significant effort. This code might not work properly. Use at your own risk.

This code has not been reviewed by professional coders, it is a large task. If there are tests available in the codebase, please review those and their code.

---

A Experimental GNU Radio-based digital voice mode designed for amateur radio narrowband FM (NFM) channel spacing, utilizing modern audio codecs for superior voice quality compared to traditional codec2 implementations.

For pure data transfers, use [gr-packet-protocols](https://github.com/Supermagnum/gr-packet-protocols).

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

Bifrost is the rainbow bridge in Norse mythology that connects the worlds.

- **One coherent QPSK stream**: The live mode carries two bits on each Gray-coded QPSK symbol. See [Historical modulation notes](#historical-modulation-notes).
- **Connection between worlds**: The bridge image matches a radio mode that carries speech across the air interface.

## Overview

gr-bifrost is an experimental digital voice communication system for ham radio. The current path uses one QPSK symbol stream, 48 kHz Opus, 48-byte CRC-16 version 2 frames, and soft-decision LDPC. The system is designed to fit within standard NFM channel spacing while providing improved audio quality over older codec2-based systems.

## Key Features

- **One QPSK stream**: Coherent Gray QPSK on the live GNU Radio 3, GNU Radio 4 and ITU paths. Retired 4FSK and 8FSK files are in `legacy/`.
- **Modern Audio Codec**: Opus at 48 kHz, 40 ms, 7800 bit/s CBR
- **Forward Error Correction**: Soft-decision LDPC. Voice matrix n=576, k=384 (rate 2/3). Auth64 matrix n=1536, k=512 (rate 1/3)
- **Frame format**: 48-byte voice/sync frames with CRC-16/CCITT-FALSE and format version 2
- **NFM Channel Spacing**: Designed to operate within standard narrowband FM channel allocations
- **Voice Communication**: Primary digital voice mode; **UTF-8 text messaging** via 64-byte TEXT frames (M17-style callsigns, fragmentation, optional gr-linux-crypto when built with `HAVE_GR_LINUX_CRYPTO`)
- **Audio I/O**: WAV file source/sink, plus ALSA soundcard source/sink when ALSA is available
- **PTT Control**: GR4 `BifrostTxHier` has `ptt_in` and `ptt_enable`. `ptt_enable` defaults false. When enabled, key-down sends a sync frame and the first voice frame; key-up finishes the current superframe, then sends an auth frame if signing is on, otherwise a sync frame as the end marker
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

**Transmitter** (`BifrostTxHier`):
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

**Receiver** (`BifrostRxHier`):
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

- **Modulation**: One coherent Gray QPSK symbol stream, 2 bits per symbol, 7500 symbols per second
- **ITU channel clock**: 7500 symbols per second (`CHANNEL_SYMBOL_RATE_HZ`)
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
- **PTT Control**: GR4 `BifrostTxHier` message port `ptt_in`. Parameter `ptt_enable` defaults false. Key-down sends sync and the first frame. Key-up finishes the current superframe, sends auth if signing is on, otherwise a sync end marker, then stops. There is no separate EOT frame.
- **Audio devices**: WAV files always. ALSA `default` or `hw:X,Y` when CMake finds ALSA.

## Bifrost for dummies

This section explains [Performance](#performance) and [P25 Phase 1 and DMR comparison](#p25-phase-1-and-dmr-comparison) without the technical tables. The later sections keep the measurements, citations, and conversion notes.

Bits per second, written bit/s, count how many ones and zeros of data travel each second. Thousands of bits per second are written kbit/s, so 10 kbit/s is about 10 000 bit/s.

A decibel, written dB, is a ratio: a way to say how many times stronger or weaker something is. About 3 dB means roughly twice the power. About 10 dB means about ten times the power. A gain of 3 dB means the signal can be about half as strong and still work, or the same radio reaches farther for the same power, as a rule of thumb.

dBm is signal strength compared with 1 milliwatt. A milliwatt is one thousandth of a watt, a very small amount of radio power. 0 dBm is 1 milliwatt. More negative means weaker. -120 dBm is a very weak radio signal, far below 1 milliwatt. -129 dBm is weaker than -126 dBm. A difference of 3 dB is the same size whether the numbers are written as dB or dBm.

Hertz, written Hz, means cycles per second. Thousands of cycles per second are written kHz. In this section, 12.5 kHz is the width of a radio channel. Sensitivity here means how weak a received signal can be and still copy.

A symbol is one step of the radio signal that carries bits. QPSK is quadrature phase-shift keying. In plain words, each symbol uses one of four signal positions, and those four positions stand for the four possible pairs of bits: 00, 01, 10, and 11. So each symbol carries 2 bits. Bifrost sends 7500 symbols per second. Two bits times 7500 is the 15000 bit/s on-air rate stated below.

Gray means the four positions are labeled so that neighboring positions differ by only one bit. A small error is then more likely to flip one bit than two.

Coherent means the receiver locks to the transmitter's carrier and reads which of the four positions each symbol actually is. A carrier here is the radio signal that carries the data. Phase is where that carrier's wave is in its cycle. Bifrost uses coherent Gray QPSK.

LDPC is low-density parity-check error correction. Extra bits are added so the receiver can repair some damaged bits. Rate 2/3 means that for every 2 information bits, the coded stream carries 3 bits, so 1 of those 3 bits is extra repair data. Voice frames use that rate: 48 information bytes become 72 coded bytes. Soft decisions mean the receiver says how sure it is about each bit, not only 0 or 1.

### Sound, bits, and range

Better sound needs more bits per second. The same transmit power is then spread over more bits, so each one is weaker. Halving the total bit rate gains about 3 dB of sensitivity. A more negative dBm number means the radio can still copy a weaker signal, so -129 dBm is about 3 dB more sensitive than -126 dBm.

The total rate is what counts. Sync is a marker that helps the receiver find the start of the data. A signature is an optional check that the transmission came from a given station. A codec is the method that turns speech into bits and turns those bits back into speech. Sync, signatures, error correction, and other overhead use bits too, so a smaller voice codec alone gains less than the table below suggests.

Bifrost now uses Opus at 7800 bit/s for the voice itself. Opus is the speech codec used in Bifrost. That rate is near the 10 kbit/s row. On the air the total rate is 15000 bit/s, because error correction, sync, and framing ride along with the voice. Framing is the packing of bits into chunks the receiver can check. Those 15000 bits travel as coherent Gray QPSK: 7500 symbols per second, 2 bits on each symbol. The error correction is LDPC. The range rule applies to that 15000 bit/s total, not to the voice codec alone.

The codec sets how good the speech sounds. The total rate sets how far the signal can reach.

Digital voice is different from FM. FM is ordinary analog frequency modulation radio. On FM, noise creeps in gradually. Digital voice keeps nearly full quality until close to the limit, then breaks up quickly.

The table is a rough illustration of that trade. The dBm column is a teaching sketch. Those three levels are not measured Bifrost results, and they do not match the calculated Bifrost level below. Codec 2 is an older, very low-rate speech codec. Codec 2 and a 5 kbit/s mode were not measured in the current simulation runs.

| Total data rate | Sound | Sensitivity |
|-----------------|-------|-------------|
| ~10 kbit/s (near Bifrost Opus now) | Natural, clear voice | about -126 dBm in this sketch |
| ~5 kbit/s (would need a lower-rate codec than Opus) | Between the two | about -129 dBm in this sketch |
| ~1.6 kbit/s (Codec 2) | Understandable but robotic | about -134 dBm in this sketch |

The calculated Bifrost figure is separate from that sketch. On a quiet rural channel in the simulation, Bifrost kept lost voice chunks under 5 percent once the signal was strong enough. A noise figure is the extra noise a receiver adds. Converting that point with a 5 dB noise figure, the assumption used in the calculation, gives about -120.25 dBm. That is a calculation from the simulation. It is not a measured radio sensitivity.

Moving changes the result. At 50 km/h, which is 50 kilometres per hour, the simulation still lost about one voice chunk in four at the highest tested level. The 5 percent target was not reached there.

### Compared with P25 Phase 1 and DMR

P25 Phase 1 and DMR are the usual digital voice radio standards. P25 is Project 25. DMR is Digital Mobile Radio. They run on a 12.5 kHz channel. Each sends 9600 bits per second. P25 Phase 1 uses one voice conversation. DMR splits the same 9600 bits into two conversations. Both squeeze speech into a much smaller voice rate than Opus: about 4400 bit/s for P25 Phase 1, and about 3600 bit/s for one DMR conversation.

The comparison table does not give a 5 percent lost-frame level for P25 or DMR, because the public sources used here do not publish that figure. A lost-frame level is how often a whole voice chunk fails to come through. This README does not invent one. Those radios do have published tests for how weak a signal can be and still copy, measured as bit errors on real radio equipment. A bit error is a received 1 or 0 that is wrong. This README does not copy those radio numbers either.

Advantages of Bifrost, in plain terms:

- Opus speech sounds more natural and clear than the tightly squeezed speech in P25 Phase 1 and DMR.
- LDPC error correction can repair some damaged bits before the voice is played.

Disadvantages of Bifrost, in plain terms:

- The total on-air rate is 15000 bit/s. That is more than P25 Phase 1 at 9600 bit/s, and more than one DMR conversation inside a 9600 bit/s carrier. A carrier here is the radio signal that carries the data. More bits per second means each bit is weaker at the same transmit power.
- DMR can carry two conversations in one 12.5 kHz channel. Bifrost uses the channel for one conversation.
- In the current 50 km/h simulation, Bifrost did not get down to 5 percent lost voice chunks.
- P25 Phase 1 and DMR are finished, widely used radio standards. People with those radios can talk to each other. Bifrost is experimental. The published figures come from a channel simulation, not from a test on the air.

Read the next two sections for the measurement tables and the dBm conversion.

## Performance

These figures are from the coded ITU VHF sweep in `tests/itu_vhf_results/coded_3seed_7500/`. Each scenario / SNR / offset row is the mean and sample standard deviation of 3 seeds. SNR is requested Es/N0 on one QPSK symbol stream at 7500 symbols per second. The chain is Opus 48 kHz, 48-byte CRC-16 version 2 frames, LDPC encode, QPSK LLRs, soft LDPC decode, then parse. The earlier `coded_3seed` directory is superseded.

Operational SNR is the lowest requested Es/N0 at which mean FER is strictly less than 0.05. Urban, walking, and vehicle rows do not reach that mean FER by 15 dB.

| Scenario | Op.SNR (mean FER < 5%) | FER mean at 15 dB | PESQ mean at 15 dB |
|----------|------------------------|-------------------|--------------------|
| rural_open | 10 dB | 0.0000 | 3.5995 |
| to_repeater | 9 dB | 0.0073 | 3.4983 |
| urban_stationary | >15 dB | 0.1249 | 2.4842 |
| walking_city | >15 dB | 0.1297 | 2.1290 |
| vehicle_50kmh | >15 dB | 0.2558 | 1.5320 |
| vehicle_120kmh | >15 dB | 0.4509 | 1.2005 |

On this speech clip, codec-only PESQ is 3.5995 and codec-only STOI is 0.9556. Rows with mean FER 0 report those same scores. Urban, walking, and vehicle channels remain above the 5 percent mean-FER target at 15 dB. Across the three seeds, a consistent urban_stationary advantage of negative CFO over positive CFO does not hold; seed-level FER and PESQ gaps change sign.

Graphs from the same mean table:

- [FER vs Es/N0](tests/itu_vhf_results/coded_3seed_7500/fer_vs_snr.png)
- [PESQ vs Es/N0](tests/itu_vhf_results/coded_3seed_7500/pesq_vs_snr.png)
- [BER after LDPC vs Es/N0](tests/itu_vhf_results/coded_3seed_7500/ber_after_ldpc_vs_snr.png)
- [STOI vs Es/N0](tests/itu_vhf_results/coded_3seed_7500/stoi_vs_snr.png)
- [urban_stationary CFO FER](tests/itu_vhf_results/coded_3seed_7500/urban_stationary_cfo_fer_vs_snr.png)

![FER vs Es/N0](tests/itu_vhf_results/coded_3seed_7500/fer_vs_snr.png)

![PESQ vs Es/N0](tests/itu_vhf_results/coded_3seed_7500/pesq_vs_snr.png)

![BER after LDPC vs Es/N0](tests/itu_vhf_results/coded_3seed_7500/ber_after_ldpc_vs_snr.png)

![STOI vs Es/N0](tests/itu_vhf_results/coded_3seed_7500/stoi_vs_snr.png)

![urban_stationary CFO FER](tests/itu_vhf_results/coded_3seed_7500/urban_stationary_cfo_fer_vs_snr.png)

The full 15 dB mean+/-std table is in [ITU VHF results](#itu-vhf-results). Column definitions are in [Reading the test results](#reading-the-test-results).

## P25 Phase 1 and DMR comparison

This table compares one 12.5 kHz VHF voice channel. Static and 50 km/h rows are listed separately. No graph is included. Every published rate or bandwidth figure is cited. A 5 percent FER Es/N0 or dBm figure is filled only when that figure was measured or published. P25 and DMR public sources checked here do not publish a 5 percent FER Es/N0.

| System | Motion | Bandwidth | Gross rate | Voice rate | Codec | FEC | Es/N0 at 5% FER | dBm at 5% FER, NF 5 dB |
|--------|--------|-----------|------------|------------|-------|-----|-----------------|-------------------------|
| P25 Phase 1 | static | 12.5 kHz channel [1][2] | 9600 bit/s, 4800 baud, 2 bits/symbol, C4FM [1][3] | 4400 bit/s [1]; 88-bit IMBE frame [4] | IMBE [1][4] | 2800 bit/s FEC and 2400 bit/s signalling [1] | not published | not published |
| P25 Phase 1 | 50 km/h | 12.5 kHz channel [1][2] | 9600 bit/s [1][3] | 4400 bit/s [1] | IMBE [1][4] | 2800 bit/s FEC and 2400 bit/s signalling [1] | not published | not published |
| DMR | static | 12.5 kHz RF carrier [5][6] | 9600 bit/s, 4800 symbols/s, 2 bits/symbol, 4FSK [5] | 3600 bit/s vocoder payload including vocoder FEC: 216 bits / 60 ms, or 72 bits / 20 ms [5] | AMBE+2 [7] | vocoder FEC inside the 72-bit / 20 ms frame [5] | not published | not published |
| DMR | 50 km/h | 12.5 kHz RF carrier [5][6] | 9600 bit/s [5] | 3600 bit/s vocoder payload [5] | AMBE+2 [7] | vocoder FEC inside the 72-bit / 20 ms frame [5] | not published | not published |
| Bifrost | static, ITU `rural_open` | 12.5 kHz channel spacing target. Computed RRC 99 percent occupied bandwidth 8723 Hz at 7500 symbols/s and alpha 0.35. Formula `Rs*(1+alpha)` = 10125 Hz. Measured 20 dB two-sided pulse bandwidth 9798 Hz. | 15000 bit/s, 7500 QPSK symbols/s, 2 bits/symbol | Opus 7800 bit/s | Opus | LDPC rate 2/3 on voice frames (`ldpc_voice_576_384`) | 10 dB requested Es/N0, mean FER 0.042433 [8] | -120.25 dBm, conversion below |
| Bifrost | 50 km/h, ITU `vehicle_50kmh` | same as the static Bifrost row | 15000 bit/s | Opus 7800 bit/s | Opus | LDPC rate 2/3 on voice frames | not reached: mean FER is 0.2558 at 15 dB [8] | not reached |

DMR is two-slot TDMA in the 12.5 kHz carrier [6][7]. The 9600 bit/s figure is the carrier gross rate. Each slot carries one voice channel.

The Bifrost 5 percent FER point is the lowest requested Es/N0 in the coded 3-seed sweep at which mean FER is strictly less than 0.05. That sweep is a symbol-rate ITU channel, not an on-air 12.5 kHz receiver measurement [8].

Occupied-bandwidth figures for Bifrost were computed from the same RRC parameters as the GNU Radio 3 TX path: symbol rate 7500, sample rate 75000, alpha 0.35, 110 taps (`python/bifrost_tx_hier.py`). The 99 percent figure is the bandwidth that contains 99 percent of the RRC pulse power spectrum. It was not measured on a radio.

The dBm conversion uses NF 5 dB, N0 = -174 dBm/Hz, and noise bandwidth equal to the symbol rate:

- noise power = -174 + 10*log10(Rs) + 5 dBm
- dBm = noise power + Es/N0

For Bifrost, Rs = 7500, so noise power = -130.25 dBm. At 10 dB Es/N0 the converted level is -120.25 dBm. This conversion is not a published receiver-sensitivity measurement. It assumes the stated noise density, noise figure, and symbol-rate noise bandwidth, with no extra implementation loss.

P25 transceiver performance is specified in TIA-102.CAAB. The current approved document on the September 2024 PTIG list is TIA-102.CAAB-E [9]. That standard text was not available for this table, so no CAAB sensitivity number is copied here. DMR air-interface documents TS 102 361-1 and TS 102 361-2 likewise do not publish a 5 percent FER Es/N0.

Citations:

1. Wikipedia, Project 25, Phase 1: C4FM, 4800 baud, 2 bits/symbol, 9600 bit/s, 4400 bit/s IMBE voice, 2800 bit/s FEC, 2400 bit/s signalling, 12.5 kHz. https://en.wikipedia.org/wiki/Project_25
2. PowerTrunk, Pros and Cons of TETRA vs P25: P25 Phase 1 uses 12.5 kHz channels and C4FM. https://www.powertrunk.com/docs/Pros_and_Cons_of_P25_vs_TETRA.pdf
3. RadioFoundry P25 Phase 1 notes, citing TIA-102.BAAA: C4FM, 4800 symbols/s, 2 bits a symbol. https://radiofoundry.org/docs/spec/p25
4. RadioFoundry MBE core notes, citing TIA-102.BABA: full-rate IMBE is 88 bits a frame. A 20 ms frame at 88 bits is 4400 bit/s. https://radiofoundry.org/docs/spec/mbe.html
5. ETSI TS 102 361-1 V2.5.1 (2017-10): 12.5 kHz RF carrier bandwidth (clauses 10.1.2); 4800 symbols/s with 2 bits per symbol (clause 10.2.1); 4FSK (clause 10.2.2); vocoder socket 216 bits per 60 ms (clause 6.1); 20 ms vocoder frames carried as 72-bit frames including FEC (clause 4). https://www.etsi.org/deliver/etsi_ts/102300_102399/10236101/02.05.01_60/ts_10236101v020501p.pdf
6. DMR Association standards page, archived 2016: DMR operates in 12.5 kHz channels; Tier II specifies two-slot TDMA in 12.5 kHz channels. https://web.archive.org/web/20161216095816/http://dmrassociation.org/dmr-standards.html
7. Wikipedia, Digital mobile radio: AMBE+2 vocoder; two-slot TDMA in a 12.5 kHz channel. https://en.wikipedia.org/wiki/Digital_mobile_radio
8. This repository, `tests/itu_vhf_results/coded_3seed_7500/results_mean.csv` and `SUMMARY.md`.
9. Project 25 Technology Interest Group, Approved Project 25 Standards, approved 13 September 2024, lists TIA-102.CAAB-E. https://www.project25.org/images/stories/ptig/P25_Standards_Documents/P25%20SC%2024-09-002%20P25%20TIA%20Standards_Approved%20Sep2024.pdf

## Historical modulation notes

The following material is historical. It is not the current TX/RX or ITU path.

**4FSK and 8FSK.** An earlier GNU Radio 3 campaign tested 4FSK and 8FSK with WarpQ scoring. Reported Phase 3 figures included 4FSK waterfall SNR -1 dB, 8FSK waterfall SNR 0 to +1 dB, 4FSK FER floor 6.45 percent, 8FSK FER floor 6.92 percent, and a recommendation to use 8FSK as the primary mode with 4FSK as a weak-signal fallback. Those files lived under `test-results-files/`, which is not in this repository layout. Treat those numbers as context only.

**Eight-carrier QPSK.** The former name Sleipnir referred to Odin's eight-legged horse. An earlier design described 8 parallel QPSK carriers at 900 baud per carrier, 1300 Hz spacing, RRC pulse shaping, and diversity combining. The GNU Radio 4 headers in this tree contain no 8-carrier modulator. `python/bifrost/qpsk_8carrier_tx.py` still documents 8 carriers, and its `work` method sends every symbol through a single QPSK chain. Current results use one QPSK stream.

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

With **`GR_BIFROST4_BUILD_TESTS=ON`** (default), CMake **FetchContent** pulls **Boost.UT** on first configure. You need working Git/HTTPS access from the build machine, or an offline mirror strategy.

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

- The project still configures; unit tests link the in-tree **`gnuradio4::gr-bifrost`** target. Add gr-opus’s prefix to **`CMAKE_PREFIX_PATH`** when you want **`find_package(gnuradio4-gr-opus)`** to succeed.

**Boost.UT download fails**

- Allow network on first configure, or vendor **ut** and adjust **FetchContent** (advanced).

## Usage

### C++ blocks (GNU Radio 4)

Include **`include/gnuradio-4.0/bifrost.hpp`** (or individual headers under **`include/gnuradio-4.0/bifrost/`**) in your application. Link **`gnuradio4::gr-bifrost`** after **`find_package(gr-bifrost4)`** once the package is installed, or add the **`include/`** tree and link **`gnuradio4::gnuradio-core`** / **`gnuradio4::gnuradio-blocklib-core`** as the **CMakeLists.txt** does for tests.

**`test/qa_*.cpp`** shows how **SuperframeAssembler**, **SuperframeParser**, **TextMessageAssembler**, **TextMessageParser**, **BifrostTxHier**, and **BifrostRxHier** are driven from Boost.UT.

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

**`python/bifrost/kiss_bridge.BifrostKissBridge`** converts bifrost TEXT frames to/from M17 full-packet KISS (port 1). **`contact_store.ContactStore`** resolves callsigns and public keys via gr-linux-crypto when available.

### Audio I/O

`WavAudioSource` and `WavAudioSink` use a `file_path` of a mono 16-bit WAV at 48 kHz. `AlsaAudioSource` and `AlsaAudioSink` use an ALSA `device` name and are built only when ALSA is found. Both emit or accept float32 samples for `BifrostTxHier` and `BifrostRxHier`.

### Python helpers

**`python/bifrost/`** implements offline analogues of the PDU path (**`superframe_assembler.py`**, **`superframe_parser.py`**, **`text_message_assembler.py`**, **`text_message_parser.py`**, plus thin **`SuperframeAssembler.py`** / **`TextMessageAssembler.py`** shims). See **`python/README_SUPERFRAME.md`**. Add the repository **`python/`** directory to **`PYTHONPATH`** when running scripts.

Example (offline):

```python
from bifrost.text_message_assembler import TextMessageAssembler
from bifrost.text_message_parser import TextMessageParser
from bifrost.superframe_assembler import SuperframeAssembler

asm = TextMessageAssembler(src_callsign="N0CALL")
parser = TextMessageParser(local_callsign="K1ABC")
sf = SuperframeAssembler(callsign="N0CALL")

frames = asm.assemble("Hello world", dst="K1ABC")
text_concat = b"".join(frames)
superframe = sf.assemble(opus_pdu_bytes, text_frames_concat=text_concat)

# RX side: extract text frames from superframe, feed parser
from bifrost.superframe_parser import SuperframeParser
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
gr-bifrost/
├── CMakeLists.txt                 # gr-bifrost4 CMake project (interface library + install rules)
├── cmake/
│   ├── gr-bifrost4-config.cmake.in
│   └── gnuradio4-gr-bifrost.pc.in
├── include/
│   └── gnuradio-4.0/
│       ├── bifrost.hpp                    # Convenience umbrella header
│       └── bifrost/
│           ├── SuperframeAssembler.hpp
│           ├── SuperframeParser.hpp
│           ├── TextMessageAssembler.hpp
│           ├── TextMessageParser.hpp
│           ├── BifrostTxHier.hpp
│           ├── BifrostRxHier.hpp
│           ├── LdpcEncoder.hpp
│           ├── LdpcDecoder.hpp
│           ├── AudioIo.hpp
│           └── detail/
│               ├── BifrostFrameFormat.hpp
│               ├── TextFrameFormat.hpp
│               ├── OpusVoiceCodec.hpp
│               ├── FrameSync.hpp
│               ├── CryptoHelpers.hpp
│               ├── LdpcCodec.hpp
│               └── LdpcSuperframe.hpp
├── python/
│   └── bifrost/                  # PDU + text helpers (offline / tooling)
├── test/
│   ├── CMakeLists.txt
│   ├── qa_SuperframeAssembler.cpp
│   ├── qa_SuperframeParser.cpp
│   ├── qa_TextMessageAssembler.cpp
│   ├── qa_TextMessageParser.cpp
│   ├── qa_KissBridge.py
│   ├── qa_BifrostTxHier.cpp
│   ├── qa_BifrostRxHier.cpp
│   ├── qa_SuperframeSigning.cpp
│   ├── qa_AudioIo.cpp
│   ├── qa_LdpcCrc.cpp
│   ├── qa_SignedNewFormat.cpp
│   ├── qa_QpskMap.cpp
│   ├── qa_Ptt.cpp
│   ├── qa_QpskHier.py
│   └── qa_KissBridge.py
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

- **`include/gnuradio-4.0/bifrost/`** — block declarations (**SuperframeAssembler**, **SuperframeParser**, **TextMessageAssembler**, **TextMessageParser**, **LdpcEncoder**, **LdpcDecoder**, **BifrostTxHier**, **BifrostRxHier**, **AudioIo**).
- **`test/qa_*.cpp`** — runnable examples executed by **`ctest`**.
- **`cmake/gr-bifrost4-config.cmake.in`** — CMake package template installed with **`cmake --install`**.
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

This executes **`qa_SuperframeAssembler`**, **`qa_SuperframeParser`**, **`qa_SuperframeSigning`**, **`qa_TextMessageAssembler`**, **`qa_TextMessageParser`**, **`qa_KissBridge`** (pytest), **`qa_QpskHier`**, **`qa_BifrostTxHier`**, **`qa_BifrostRxHier`**, **`qa_AudioIo`**, **`qa_LdpcCrc`**, **`qa_SignedNewFormat`**, **`qa_QpskMap`**, and **`qa_Ptt`**. Disable them with **`cmake -D GR_BIFROST4_BUILD_TESTS=OFF`** if you intentionally skip Boost.UT (**FetchContent**).

### Legacy Python suites

Older **`pytest`** scripts and **`tests/run_all_functionality_tests.sh`** targeted the Python OOT and **Companion** toolchain. References inside **`tests/README_TESTING.md`** may list removed files. Scripts that remain (such as **`tests/test_itu_vhf_channel.py`**) pull in **NumPy** / **SciPy** / optional **pesq** / **pystoi**. Treat those runs as **best-effort** until explicitly ported to GR4.

### ITU VHF results

`tests/test_itu_vhf_channel.py --ldpc --out tests/itu_vhf_results/coded_3seed_7500` writes the coded 3-seed sweep at 7500 symbols per second. Per-seed rows are in `results.csv` / `results.json`. Means and spread are in `results_mean.csv` / `results_mean.json`. The summary is `SUMMARY.md`. `--no-ldpc` runs the uncoded chain. The chain is Opus encode, 48-byte frame assemble with CRC-16, LDPC encode, one QPSK symbol channel, QPSK LLRs, soft LDPC decode, parse, then Opus decode. Column meanings, units, and the FER under 5 percent target are in [Reading the test results](#reading-the-test-results).

The 15 dB rows from `results_mean.csv` (maximum SNR in the default sweep) are:

| Scenario | SNR (dB) | FER mean+/-std | BER before LDPC mean+/-std | BER after LDPC mean+/-std | PESQ mean+/-std | STOI mean+/-std |
|---------|----------|----------------|----------------------------|---------------------------|-----------------|-----------------|
| rural_open | 15 | 0.0000+/-0.0000 | 0.000080+/-0.000074 | 0.000000+/-0.000000 | 3.5995+/-0.0000 | 0.9556+/-0.0000 |
| rural_open_cfo_+1000Hz | 15 | 0.0024+/-0.0021 | 0.000276+/-0.000100 | 0.000006+/-0.000005 | 3.5314+/-0.0708 | 0.9542+/-0.0017 |
| rural_open_cfo_+100Hz | 15 | 0.0218+/-0.0378 | 0.004028+/-0.006960 | 0.003718+/-0.006440 | 3.3550+/-0.4235 | 0.9427+/-0.0223 |
| rural_open_cfo_+500Hz | 15 | 0.0255+/-0.0255 | 0.002241+/-0.002328 | 0.001553+/-0.001798 | 3.0708+/-0.4585 | 0.9277+/-0.0255 |
| rural_open_cfo_-1000Hz | 15 | 0.0012+/-0.0021 | 0.000282+/-0.000222 | 0.000003+/-0.000005 | 3.5911+/-0.0146 | 0.9556+/-0.0000 |
| rural_open_cfo_-100Hz | 15 | 0.0473+/-0.0274 | 0.003601+/-0.002709 | 0.001458+/-0.001284 | 2.8443+/-0.5104 | 0.9096+/-0.0319 |
| rural_open_cfo_-500Hz | 15 | 0.0012+/-0.0021 | 0.000103+/-0.000131 | 0.000003+/-0.000005 | 3.5995+/-0.0001 | 0.9556+/-0.0000 |
| to_repeater | 15 | 0.0073+/-0.0126 | 0.000434+/-0.000740 | 0.000129+/-0.000224 | 3.4983+/-0.1752 | 0.9532+/-0.0041 |
| to_repeater_cfo_+1000Hz | 15 | 0.0073+/-0.0126 | 0.000939+/-0.001539 | 0.000698+/-0.001208 | 3.4897+/-0.1902 | 0.9477+/-0.0137 |
| to_repeater_cfo_+100Hz | 15 | 0.0085+/-0.0147 | 0.000728+/-0.000956 | 0.000372+/-0.000645 | 3.5310+/-0.1186 | 0.9533+/-0.0040 |
| to_repeater_cfo_+500Hz | 15 | 0.0061+/-0.0105 | 0.000383+/-0.000566 | 0.000088+/-0.000153 | 3.4689+/-0.2261 | 0.9516+/-0.0069 |
| to_repeater_cfo_-1000Hz | 15 | 0.0012+/-0.0021 | 0.000185+/-0.000223 | 0.000016+/-0.000027 | 3.5995+/-0.0000 | 0.9556+/-0.0000 |
| to_repeater_cfo_-100Hz | 15 | 0.0000+/-0.0000 | 0.000114+/-0.000164 | 0.000000+/-0.000000 | 3.5995+/-0.0000 | 0.9556+/-0.0000 |
| to_repeater_cfo_-500Hz | 15 | 0.0133+/-0.0231 | 0.001469+/-0.002365 | 0.001124+/-0.001946 | 3.3738+/-0.3909 | 0.9462+/-0.0163 |
| urban_stationary | 15 | 0.1249+/-0.0326 | 0.019051+/-0.007838 | 0.016231+/-0.007447 | 2.4842+/-0.7310 | 0.8536+/-0.0786 |
| urban_stationary_cfo_+1000Hz | 15 | 0.1212+/-0.0392 | 0.011126+/-0.006320 | 0.007169+/-0.007054 | 2.1929+/-0.1498 | 0.8214+/-0.0528 |
| urban_stationary_cfo_+100Hz | 15 | 0.0958+/-0.0172 | 0.011157+/-0.007581 | 0.007866+/-0.008281 | 2.7327+/-0.2863 | 0.8979+/-0.0374 |
| urban_stationary_cfo_+500Hz | 15 | 0.1624+/-0.1656 | 0.027906+/-0.040924 | 0.024258+/-0.039000 | 2.1255+/-0.7592 | 0.7945+/-0.1520 |
| urban_stationary_cfo_-1000Hz | 15 | 0.0788+/-0.0409 | 0.012696+/-0.008483 | 0.010117+/-0.007862 | 2.6171+/-0.6452 | 0.8766+/-0.0772 |
| urban_stationary_cfo_-100Hz | 15 | 0.0776+/-0.0938 | 0.009541+/-0.012606 | 0.006944+/-0.010477 | 2.8545+/-0.8424 | 0.8907+/-0.0847 |
| urban_stationary_cfo_-500Hz | 15 | 0.2024+/-0.1841 | 0.032588+/-0.030657 | 0.028169+/-0.026868 | 2.2317+/-1.2131 | 0.8034+/-0.1571 |
| vehicle_120kmh | 15 | 0.4509+/-0.0202 | 0.174680+/-0.003959 | 0.124309+/-0.006448 | 1.2005+/-0.0226 | 0.6155+/-0.0278 |
| vehicle_120kmh_cfo_+1000Hz | 15 | 0.4824+/-0.0222 | 0.172883+/-0.007768 | 0.120180+/-0.008652 | 1.1945+/-0.0146 | 0.5648+/-0.0154 |
| vehicle_120kmh_cfo_+100Hz | 15 | 0.5030+/-0.0484 | 0.180604+/-0.019103 | 0.129106+/-0.012204 | 1.1895+/-0.0482 | 0.5463+/-0.0814 |
| vehicle_120kmh_cfo_+500Hz | 15 | 0.4412+/-0.0454 | 0.165187+/-0.011504 | 0.114552+/-0.007664 | 1.2115+/-0.0413 | 0.6022+/-0.0464 |
| vehicle_120kmh_cfo_-1000Hz | 15 | 0.4776+/-0.0418 | 0.182917+/-0.009791 | 0.129123+/-0.006332 | 1.2478+/-0.0242 | 0.6344+/-0.0364 |
| vehicle_120kmh_cfo_-100Hz | 15 | 0.4339+/-0.0242 | 0.163618+/-0.014934 | 0.115404+/-0.010920 | 1.2611+/-0.0322 | 0.6656+/-0.0331 |
| vehicle_120kmh_cfo_-500Hz | 15 | 0.4812+/-0.0460 | 0.177163+/-0.027730 | 0.127058+/-0.022411 | 1.2133+/-0.0233 | 0.6125+/-0.0215 |
| vehicle_50kmh | 15 | 0.2558+/-0.0168 | 0.069148+/-0.011596 | 0.048883+/-0.010685 | 1.5320+/-0.0940 | 0.7920+/-0.0104 |
| vehicle_50kmh_cfo_+1000Hz | 15 | 0.2449+/-0.0402 | 0.076496+/-0.019761 | 0.055818+/-0.017290 | 1.5222+/-0.1057 | 0.7898+/-0.0424 |
| vehicle_50kmh_cfo_+100Hz | 15 | 0.2509+/-0.0334 | 0.066238+/-0.009173 | 0.048125+/-0.009386 | 1.5153+/-0.0938 | 0.7544+/-0.0598 |
| vehicle_50kmh_cfo_+500Hz | 15 | 0.2667+/-0.0522 | 0.074411+/-0.015358 | 0.053725+/-0.011014 | 1.5689+/-0.0954 | 0.8010+/-0.0111 |
| vehicle_50kmh_cfo_-1000Hz | 15 | 0.2594+/-0.0042 | 0.066336+/-0.011117 | 0.047765+/-0.010756 | 1.4748+/-0.0677 | 0.7545+/-0.0381 |
| vehicle_50kmh_cfo_-100Hz | 15 | 0.2303+/-0.0365 | 0.069367+/-0.014642 | 0.051446+/-0.014063 | 1.5984+/-0.2627 | 0.7953+/-0.0409 |
| vehicle_50kmh_cfo_-500Hz | 15 | 0.2097+/-0.0172 | 0.067355+/-0.003805 | 0.048655+/-0.005484 | 1.7319+/-0.0812 | 0.8149+/-0.0380 |
| walking_city | 15 | 0.1297+/-0.0449 | 0.022317+/-0.008971 | 0.018254+/-0.008642 | 2.1290+/-0.1004 | 0.8417+/-0.0187 |
| walking_city_cfo_+1000Hz | 15 | 0.1454+/-0.0691 | 0.023216+/-0.011115 | 0.019113+/-0.009897 | 2.1147+/-0.1910 | 0.8341+/-0.0412 |
| walking_city_cfo_+100Hz | 15 | 0.1454+/-0.0759 | 0.024078+/-0.013215 | 0.019890+/-0.012503 | 1.8904+/-0.1354 | 0.7659+/-0.1061 |
| walking_city_cfo_+500Hz | 15 | 0.1054+/-0.0476 | 0.018138+/-0.009774 | 0.014498+/-0.007974 | 2.2499+/-0.4995 | 0.8667+/-0.0602 |
| walking_city_cfo_-1000Hz | 15 | 0.1370+/-0.0328 | 0.025554+/-0.006332 | 0.021951+/-0.006302 | 2.1052+/-0.0823 | 0.8313+/-0.0426 |
| walking_city_cfo_-100Hz | 15 | 0.1054+/-0.0063 | 0.020892+/-0.003056 | 0.017317+/-0.003240 | 2.1929+/-0.1584 | 0.8398+/-0.0325 |
| walking_city_cfo_-500Hz | 15 | 0.1455+/-0.0738 | 0.021243+/-0.016671 | 0.017159+/-0.014608 | 2.0139+/-0.2859 | 0.8381+/-0.0425 |
How to read each column: [Reading the test results](#reading-the-test-results).

Graphs for this sweep:

- [FER vs Es/N0](tests/itu_vhf_results/coded_3seed_7500/fer_vs_snr.png)
- [PESQ vs Es/N0](tests/itu_vhf_results/coded_3seed_7500/pesq_vs_snr.png)
- [BER after LDPC vs Es/N0](tests/itu_vhf_results/coded_3seed_7500/ber_after_ldpc_vs_snr.png)
- [STOI vs Es/N0](tests/itu_vhf_results/coded_3seed_7500/stoi_vs_snr.png)
- [urban_stationary CFO FER](tests/itu_vhf_results/coded_3seed_7500/urban_stationary_cfo_fer_vs_snr.png)

### Reading the test results

This section describes the numbers printed by `tests/test_itu_vhf_channel.py` and stored in `tests/itu_vhf_results/coded_3seed_7500/`. Definitions follow that script and the Python helpers it imports. The GNU Radio 4 C++ blocks assemble and parse the same 48-byte voice frames. The tables below were produced by the Python ITU path.

The default reference is `tests/itu_speech_ref.wav` (LJ Speech clip LJ001-0001, resampled to 48 kHz mono). The sweep uses 10 seconds, trimmed to whole 40 ms Opus frames (`tests/test_itu_vhf_channel.py:17-20`, `:837-843`, `:1218`). The run log reports 9.6 s at 48 kHz after that trim.

Each scenario / SNR / offset row is run with 3 seeds (`N_SEEDS = 3`). Reported means use the sample standard deviation across those seeds, plus min and max in `results_mean.csv`.

#### SNR

**Unit:** decibels (dB). **Sweep in this test:** -5 dB to +15 dB in 1 dB steps (`tests/test_itu_vhf_channel.py:17`, `:1215-1216`, `:1243`).

SNR here is the **requested Es/N0** applied to the QPSK symbol stream. Each complex sample in `apply_itu_symbol_channel` is one QPSK symbol (`tests/test_itu_vhf_channel.py:294-348`, `:627`). The channel sample rate passed in is `CHANNEL_SYMBOL_RATE_HZ = 7500` (`tests/test_itu_vhf_channel.py:108-114`, `:627`). That 7500 Hz figure is the rate used for Doppler and frequency-offset time bases. Doppler is computed from scenario speed at a 150 MHz carrier. Noise is added per symbol against the nominal unit transmit symbol energy. The script does not rescale each superframe back to unit power after fading, so deep fades are not hidden. The formula does not convert that figure into an NFM channel-bandwidth SNR.

After fading and carrier offset, the script adds complex Gaussian noise with total power `1 / 10^(snr_db/10)`, split equally between I and Q (`tests/test_itu_vhf_channel.py:342-348`). Transmit symbols already have unit energy, so requested SNR is nominal Es/N0 on that symbol stream. Instantaneous fades change the received Es/N0. The sweep passes the CLI `snr_db` into `apply_itu_symbol_channel` as that requested Es/N0, with no extra 3 dB Eb-to-Es conversion for QPSK (`tests/test_itu_vhf_channel.py:32-33`, `:627-628`). Each QPSK symbol carries 2 coded bits, so coded-bit Eb/N0 is Es/N0 minus 10*log10(2).

Higher requested SNR means less added noise and, in general, lower FER. A high requested SNR can still give a high FER when fading or a large frequency offset dominates.

#### FER

**Unit:** fraction, also readable as a percent. **Range:** 0 to 1. **Good:** below 0.05 (5 percent). **Bad:** 0.05 or higher. The summary table reports the lowest SNR at which **mean** FER is strictly less than 0.05 (`tests/test_itu_vhf_channel.py:1136-1140`).

One **frame** in this measurement is one 48-byte slice of the recovered superframe. The ITU chain sets `sync_frame_interval=1`, so each superframe is a 48-byte sync frame plus 24 voice frames (`tests/test_itu_vhf_channel.py:96`, `:557`). For the current 9.6 s clip the parser counts 275 frames (11 superframes times 25).

FER comes from the Python `SuperframeParser` after optional LDPC decode (`python/bifrost/superframe_parser.py:44-46`, `:90-108`):

- A sync frame (pattern `0xDEADBEEFCAFEBABE`) with a valid CRC increments `total_frames_received` and is not an error.
- Any other 48-byte frame increments `total_frames_received`. The frame is lost if CRC-16 fails, the type byte is not voice `0x00`, or an optional payload compare does not match.
- LDPC decode failure is presented as an invalid frame by `decode_superframe_llrs` (`python/bifrost/superframe_ldpc.py:115-117`).
- FER is `frame_error_count / total_frames_received`.
- If the recovered PDU length is not a multiple of 48, the Python parser returns without counting those bytes (`python/bifrost/superframe_parser.py:65-76`).

FER of 0 means every counted frame was either a recognised sync frame or a voice frame whose CRC and type byte survived. FER of 0.0036 is one error in 275 frames.

The C++ `SuperframeParser` uses a related but different rule: it can accept a sync word within Hamming distance 6, can realign after losses, and with `require_signatures=true` it rejects unsigned or badly signed traffic (`include/gnuradio-4.0/bifrost/SuperframeParser.hpp:53`, `:185-239`; `include/gnuradio-4.0/bifrost/detail/FrameSync.hpp:16-17`). Those C++ counters are not the FER in the ITU tables.

#### BER before LDPC and BER after LDPC

**BER before LDPC** is the hard-sliced QPSK bit error rate on the coded air bytes, before soft decode.

**BER after LDPC** is the bit error rate on recovered 48-byte information frames after soft decode (`tests/test_itu_vhf_channel.py:642-700`).

When FER is 0, BER after LDPC is 0. BER before LDPC can still be slightly above 0 if the decoder corrected the channel bits.

#### PESQ

**Unit:** MOS-LQO score from ITU-T P.862. **Typical range:** about 1.0 to 4.5. Higher is better.

The test uses **narrowband** PESQ. `compute_pesq` resamples both waveforms to 8000 Hz and calls `pesq(..., "nb")` (`tests/test_itu_vhf_channel.py:749-766`). Alignment of the decoded audio happens first, up to 480 samples at the working sample rate (`tests/test_itu_vhf_channel.py:734-746`).

PESQ compares decoded speech with the original WAV, so it includes Opus coding loss even when FER is 0. On the current speech clip, encode-then-decode with the same `LibOpus` settings as the test, with no channel, gives PESQ **3.5995**. That measured value is the ceiling for these tables: several 15 dB rows with FER 0.0000 also report PESQ 3.5995. Scores well below 3.6 usually mean frame loss, concealment, or leftover demodulation errors.

#### STOI

**Unit:** dimensionless. **Range:** 0 to 1. Higher means the decoded speech envelope is closer to the reference. STOI is an intelligibility proxy.

`compute_stoi` runs `pystoi` with `extended=False` at the working sample rate (48 kHz after resampling) on the delay-aligned pair (`tests/test_itu_vhf_channel.py:769-781`). Codec-only STOI on the current clip is **0.9556**, which matches the FER 0 rows at 15 dB.

#### audio_snr_vs_ref_db

**Unit:** decibels (dB). `audio_snr_vs_ref_db` is the audio waveform SNR of the decoded PCM versus the reference WAV.

After `align_decoded`, `compute_snr_actual` treats the reference WAV as the signal and `reference - decoded` as noise: `10 * log10(mean(ref^2) / mean((ref-decoded)^2))`. If the residual is numerically zero the function returns 99. If the reference has no power it returns 0.

`audio_snr_vs_ref_db` can differ from the requested SNR because requested SNR is symbol Es/N0 on QPSK symbols, Opus is lossy, and frame errors trigger PLC. Codec-only `audio_snr_vs_ref_db` on the current clip is **8.16 dB**, which is what the FER 0 rows at 15 dB report.

#### channel_es_n0_db

**Unit:** decibels (dB). `channel_es_n0_db` is the measured Es/N0 on the received QPSK symbols.

The ITU channel returns both the noisy received symbols and the noiseless faded, CFO-rotated symbols. Es/N0 is `10 * log10(sum(|noiseless|^2) / sum(|noisy - noiseless|^2))` over the clip. Finite-sample noise makes this differ from the requested SNR.

#### Worked example (15 dB table)

Read the `rural_open` row at 15 dB with 0 Hz offset as follows: at a requested QPSK Es/N0 of 15 dB on the rural Rician model, mean FER across 3 seeds is 0.0000, BER before LDPC is 0.000080, BER after LDPC is 0, narrowband PESQ is 3.5995 and STOI is 0.9556. PESQ and STOI equal the codec-only scores on this clip.

#### Other terms used in this README

**QPSK.** Quadrature phase-shift keying carries two bits per complex symbol. The ITU test maps assembled or LDPC-coded bytes with `bytes_to_qpsk`: even bits set I to +1 or -1, odd bits set Q, then the pair is scaled by `1/sqrt(2)` (`tests/test_itu_vhf_channel.py:369-375`). Recovery for BER before LDPC is a hard slice (`tests/test_itu_vhf_channel.py:378-383`). Soft decode uses `qpsk_symbols_to_llrs`. There is one symbol stream.

**LDPC.** Voice frames use `ldpc_matrices/ldpc_voice_576_384.alist` (n=576, k=384, rate 2/3). Signed auth uses `ldpc_auth_1536_512.alist` (n=1536, k=512, rate 1/3). RX converts equalised QPSK symbols to LLRs and runs soft-decision sum-product with max 20 iterations. GR4 `BifrostTxHier` / `BifrostRxHier` encode and decode the same matrices (`include/gnuradio-4.0/bifrost/BifrostTxHier.hpp:33-35`, `:120-128`; `include/gnuradio-4.0/bifrost/BifrostRxHier.hpp:53`, `:130-138`). `--no-ldpc` skips encode and decode.

**Rayleigh fading.** Each delayed tap is multiplied by a complex Jakes fade with no line-of-sight term. Scenarios `urban_stationary`, `walking_city`, `vehicle_50kmh`, and `vehicle_120kmh` use this model.

**Rician fading.** A steady line-of-sight phasor is added to the Jakes scatter. `rural_open` uses K = 4 dB and `to_repeater` uses K = 6 dB.

**Frequency offset.** A constant carrier error in hertz, applied after fading and before noise. Default offsets are 0, +/-100, +/-500, and +/-1000 Hz (`tests/test_itu_vhf_channel.py:117`). The receiver estimates offset from the known sync word over -1200 to +1200 Hz (`tests/test_itu_vhf_channel.py:414`).

**Opus.** Both the ITU `LibOpus` wrapper and GR4 `OpusVoiceCodec.hpp` use 48 kHz mono, 40 ms frames (1920 samples), VOIP application, CBR, and 7800 bit/s (`tests/test_itu_vhf_channel.py:134`; `include/gnuradio-4.0/bifrost/detail/OpusVoiceCodec.hpp:23-28`). Each 40-byte packet is stored as 39 bytes in the voice frame.

**PLC.** Packet-loss concealment. If a voice slot is lost, the ITU decoder calls libopus with a null packet. GR4 `OpusVoiceDecoder::conceal` does the same (`include/gnuradio-4.0/bifrost/detail/OpusVoiceCodec.hpp:185-197`).

**Superframe.** A group of 24 Opus voice frames. Unsigned layout without a sync frame is 24 times 48 bytes. With a sync frame it is 25 times 48 bytes (`include/gnuradio-4.0/bifrost/SuperframeAssembler.hpp:33-37`). Optional 64-byte TEXT fragments can follow with a `TEXT` trailer. The ITU assembler uses `sync_frame_interval=1`.

**Sync frame.** A 48-byte marker whose first eight bytes are `0xDEADBEEFCAFEBABE`, with format version 2 and CRC-16 (`include/gnuradio-4.0/bifrost/detail/BifrostFrameFormat.hpp:17-39`). GR4 `SuperframeAssembler` inserts it on `sync_frame_interval` boundaries when signing is off (default interval 5). `BifrostTxHier` prepends a sync frame on every superframe when signing is off.

**Auth frame and signing.** With `enable_signing=true`, `SuperframeAssembler` and `BifrostTxHier` prepend a 64-byte ECDSA frame (`r||s`) over the assembled 24 voice frames and omit the sync frame (`include/gnuradio-4.0/bifrost/SuperframeAssembler.hpp:40-42`, `:112-117`; `include/gnuradio-4.0/bifrost/BifrostTxHier.hpp:253-267`). A signed superframe is 64 + 24*48 = 1216 bytes (`include/gnuradio-4.0/bifrost/detail/BifrostFrameFormat.hpp:20`, `:30`). With `require_signatures=true`, `SuperframeParser` verifies that frame against `{callsign}.pem` under `public_key_store_path` and rejects a missing or invalid signature. The Python assembler and parser used by the ITU test raise if signing or signature checks are requested (`python/bifrost/superframe_assembler.py:42-45`; `python/bifrost/superframe_parser.py:48-50`). ITU FER therefore does not include signature failures.

### WarpQ tables (historical context)

Older automation reported **WarpQ** scores (**0 lowest** … **5 reference-like**) on decoded waveforms. Those benchmarks came from GR3-era harnesses and modulations; README tables farther above remain narrative context only.


## Status

This is an experimental project. The live path is coherent Gray QPSK at 7500 symbols per second. The GR4 path encodes and decodes 48 kHz Opus, uses 48-byte CRC-16 version 2 frames, soft-decision LDPC, WAV or ALSA audio I/O, and optional PTT on `BifrostTxHier`. The published channel figures are the coded 3-seed ITU symbol-channel sweep at 7500 symbols per second. On-air radio tests are not part of that sweep.

## Known Limitations

### High-SNR Audio Quality

On the rural_open 15 dB row with mean FER 0, decoded audio matches codec-only PESQ 3.5995 and STOI 0.9556. To-repeater, urban, walking, and especially vehicle channels still lose frames at 15 dB, which lowers PESQ through Opus PLC.

### Frequency Offset Tolerance

The ITU path estimates carrier offset from the known sync word. Across the 3-seed coded sweep, a consistent urban_stationary advantage of negative CFO over positive CFO does not hold: seed-level FER and PESQ gaps change sign. See `tests/itu_vhf_results/coded_3seed_7500/SUMMARY.md`.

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

The current path uses soft-decision LDPC and CRC-16. On the 3-seed 7500 symbol/s coded sweep, the rural_open 15 dB row has mean FER 0. To-repeater still has a small residual mean FER at 15 dB. Urban, walking, and vehicle rows remain above 0.05 mean FER at 15 dB. There is no universal 4-5 percent FER floor on this chain.

## Future Work

WAV file I/O, ALSA soundcard I/O, CRC-16 frame checks, sync-word realignment, Opus PLC, GR4 PTT, and the 3-seed ITU sweep are already in the tree. Remaining work:

- On-air measurement with a transceiver. The published figures are the ITU symbol-channel sweep.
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
- [gr-packet-protocols](https://github.com/Supermagnum/gr-packet-protocols) - Packet protocols for pure data transfers
- [Project 25 (Wikipedia)](https://en.wikipedia.org/wiki/Project_25) - P25 Phase 1 rates cited in the comparison table
- [ETSI TS 102 361-1](https://www.etsi.org/deliver/etsi_ts/102300_102399/10236101/02.05.01_60/ts_10236101v020501p.pdf) - DMR air interface
- [Digital mobile radio (Wikipedia)](https://en.wikipedia.org/wiki/Digital_mobile_radio) - DMR codec and channel notes
- [Approved Project 25 Standards, PTIG, 13 September 2024](https://www.project25.org/images/stories/ptig/P25_Standards_Documents/P25%20SC%2024-09-002%20P25%20TIA%20Standards_Approved%20Sep2024.pdf)
