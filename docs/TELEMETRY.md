# Telemetry frame format

What the board sends to the host over the UART from M6 on. This file is the detailed protocol specification that [D-012](DECISIONS.md) refers to, while it is being written: it holds what has been decided, and every open point is named as open. The framing, the common header, the CRC, the byte order, the receiver rules, the compatibility rules and the text allowed on the line are decided in D-012, which also holds the reasoning. Today the stream on the wire is still the M5 text.

State on 27 Nov 2026: the architecture of the format is decided. The detailed specification of the fields, the sensor states and the counters, and a complete reference frame are still being prepared. D-012 requires them to be documented and committed before the implementation. Nothing of the format is implemented yet.

## Framing

A frame is encoded with COBS, and frames are separated by a zero byte.

Why COBS: the overhead is small and bounded for short frames, the encoded frame contains no zero, and a receiver that connects in the middle of the stream finds the boundaries again.

What was rejected:

- A marker byte with a length. The marker value also occurs inside the data, and recovery after corruption is harder.
- SLIP. Its expansion depends on the content and reaches a doubling of the body for the least convenient data.

Synchronisation on the delimiter does not by itself confirm integrity. A candidate frame has to pass the COBS, format, length and CRC checks. A lost delimiter can join two frames. The format does not promise that the loss of any single byte costs exactly one frame.

### Worked example of the framing

The six bytes `00 A5 C0 DB 11 22`, framed three ways by hand, without a CRC:

| Method | Bytes on the wire | Count |
|---|---|---|
| Marker `A5` with a one-byte body length | `A5 06 00 A5 C0 DB 11 22` | 8 |
| SLIP with a leading and a trailing END | `C0 00 A5 DB DC DB DD 11 22 C0` | 10 |
| COBS with a trailing zero delimiter | `01 06 A5 C0 DB 11 22 00` | 8 |

In the COBS form the code bytes are `01` and `06`.

The six bytes are an exercise in framing and not a telemetry message: they have no header and no CRC. The complete reference frame of the protocol is still to be written.

## Message

Before COBS encoding every message consists of a common header, the data of its type and a two-byte CRC.

The common header is exactly two bytes:

| Byte | Field | Type |
|---|---|---|
| 0 | frame type | unsigned 8-bit |
| 1 | protocol version | unsigned 8-bit |

The initial protocol version is `0x01`. The initial frame types:

| Type | Name | Content | Sent |
|---|---|---|---|
| `0x01` | SAMPLE | the results of one sensor polling round | nominally every 100 ms |
| `0x02` | DIAG | diagnostic information | nominally once per second |
| `0x03` | CALIB | BMP280 calibration coefficients | once after each successful BMP280 initialization |

Each supported type and version has a fixed decoded length. There is no length field in the header. The lengths are not specified yet.

## Byte order

Multi-byte integer fields and the CRC field are little-endian. A `uint32` with the value `0x12345678` is sent as `78 56 34 12`, and a CRC with the value `0x6D02` is sent as `02 6D`.

## CRC

The algorithm is CRC-16/IBM-3740:

| Parameter | Value |
|---|---|
| width | 16 |
| poly | `0x1021` |
| init | `0xFFFF` |
| refin | false |
| refout | false |
| xorout | `0x0000` |
| check | `0x29B1` |

The check value is the result for the nine ASCII bytes `123456789`, with no terminating zero and no line feed. The result for an empty input is `0xFFFF`. Both are the expected values for the future test of the implementation; no firmware test has been run yet.

The CRC is computed over all serialised bytes of the header and of the data of the given frame type, in the order in which they are placed. The CRC field itself, the COBS code bytes and the outer `00` delimiter are not covered. The CRC field is the last two bytes of the message before COBS encoding.

A passed CRC check means that the message passed the integrity check of the chosen algorithm. It does not confirm that a measurement is valid, and it does not cancel a NOT_READY state, a read error or the invalidity of the data that was read.

## Building a message

1. Serialise the header and the data.
2. Compute the CRC.
3. Append the two CRC bytes, little-endian.
4. COBS-encode the whole message together with the CRC.
5. Append the `00` delimiter.

## Receiver

The receiver skips unsupported frame types and protocol versions. It discards malformed COBS candidates, known messages with an incorrect decoded length, and messages that fail CRC validation. Empty segments between zero delimiters are ignored. Measurements from rejected or unsupported candidates are not used.

## Compatibility

A new frame type is a compatible extension when the common framing rules and all existing type definitions remain unchanged. Adding, removing, reordering or changing the meaning of fields in an existing type requires a new protocol version. Changes to units, scales or sensor-status encodings also require a new version.

## Text on the line

NORMAL and SELFTEST are the two boot modes of D-010. NORMAL may emit one short text line during startup. A zero delimiter is sent after that text and before the first binary frame. After the transition NORMAL emits only binary frames, including error and diagnostic information. SELFTEST remains textual for its entire run, including the measurements after the tests.

## Field inventory

Decided so far:

- Status. One status byte carries an extended set of codes: a valid measurement, sensor not ready, invalid data, and distinguishable causes of a failed read.
- Time. After a read attempt, successful or failed, the time field holds the moment the read call completed. The field stays in the frame when a read is skipped because the sensor is not ready: it then holds the moment the application decided to skip the read. These marks are not the moment of the physical measurement inside the sensor.
- MPU-6050 temperature. The ordinary frame carries it in hundredths of a degree Celsius only; the exact raw value is not kept.
- BMP280 coefficients. They are sent in the CALIB frame, once after every successful init of the BMP280. A host that did not receive them can use the ready `temp_centi` and `press_q24_8` of the SAMPLE frames when the measurement status is valid; an independent check of the compensation from `raw_temp` and `raw_press` is then not available. Sending the coefficients on the host's request is not part of M6, because the board receives no commands; it is a possible later extension.

A preliminary budget of the selected fields gives 40 bytes for the data of one sampling period and 40 bytes for the data of the diagnostic report. These are sums of field sizes, not frame sizes on the wire.

## Still to be specified

D-012 requires these to be documented and committed before the implementation:

- the exact data layouts of the frame types, and with them the fixed decoded length of each;
- the numeric sensor-status codes;
- the contents of invalid fields;
- the sequence and timestamp semantics;
- the reset and wraparound rules;
- the diagnostic reporting intervals;
- the maximum message sizes;
- a complete reference frame.
