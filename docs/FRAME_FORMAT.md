# Sleipnir frame format

This document is the on-wire layout used by the GNU Radio 4 assembler, parser, Tx/Rx hierarchical blocks, and the Python helpers in `python/sleipnir/frame_format.py`.

## Version

`FRAME_FORMAT_VERSION` is 2. Version 1 was the previous 49-byte voice/sync layout with no CRC.

## Voice frame (48 bytes)

The voice information word is 48 bytes so it matches the existing voice LDPC matrix `ldpc_voice_576_384.alist` (k=384).

| Bytes | Field |
|-------|--------|
| 0 | Frame type. `0x00` is voice. |
| 1-39 | Opus payload, first 39 bytes of the 40-byte CBR packet. |
| 40-44 | Callsign marker. Bytes 40-45 are the truncated MAC/metadata area when a MAC is used. |
| 45 | Format version, currently 2. |
| 46-47 | CRC-16/CCITT-FALSE over bytes 0-45, stored big-endian. |

CRC-16/CCITT-FALSE parameters: polynomial `0x1021`, init `0xFFFF`, no input or output reflection, xorout `0x0000`.

A received voice frame is lost when LDPC decoding fails or when the CRC does not match. Lost frames count toward FER and are replaced with Opus PLC.

## Sync frame (48 bytes)

| Bytes | Field |
|-------|--------|
| 0-7 | Sync pattern `0xDEADBEEFCAFEBABE`. |
| 8-11 | Superframe counter, big-endian. |
| 12-44 | Reserved, zero in the base implementation. |
| 45 | Format version, currently 2. |
| 46-47 | CRC-16/CCITT-FALSE over bytes 0-45, big-endian. |

Sync frames use the same voice LDPC matrix.

## Auth frame

The auth frame remains 64 bytes of ECDSA r\|\|s. It is protected with `ldpc_auth_1536_512.alist` (k=512). The signature covers the assembled voice/sync bytes, including version and CRC fields.

## Superframe sizes before LDPC

- Unsigned with sync: 25 x 48 = 1200 bytes.
- Unsigned without sync: 24 x 48 = 1152 bytes.
- Signed: 64 + 24 x 48 = 1216 bytes.

## Superframe sizes after LDPC

- Voice/sync codeword: 72 bytes.
- Auth codeword: 192 bytes.
- Unsigned with sync: 25 x 72 = 1800 bytes.
- Signed: 192 + 24 x 72 = 1920 bytes.

RX demodulates QPSK to LLRs and feeds those LLRs to the soft LDPC decoder. Hard bits are not the production decoder input.
