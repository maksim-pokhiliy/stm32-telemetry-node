# Telemetry frame format

What the board sends to the host over the UART from M6 on. This file is the specification of the frame format while it is being written: it holds what has been decided, and every open point is named as open. The decision with its reasoning goes into [DECISIONS.md](DECISIONS.md) as D-012 when the format is complete. Today the stream on the wire is still the M5 text.

State on 27 Nov 2026: the framing is chosen and the field inventory is under way. The CRC and the bytes it covers, the byte order, the header, the numeric status codes, the final format of the frames and compatibility are open.

## Framing

A frame is encoded with COBS, and frames are separated by a zero byte.

Why COBS: the overhead is small and bounded for short frames, the encoded frame contains no zero, and a receiver that connects in the middle of the stream finds the boundaries again.

What was rejected:

- A marker byte with a length. The marker value also occurs inside the data, and recovery after corruption is harder.
- SLIP. Its expansion depends on the content and reaches a doubling of the body for the least convenient data.

After the boot text and before the first binary frame the board sends a zero delimiter.

Synchronisation on the delimiter does not by itself confirm integrity. A candidate frame has to pass the COBS, format, length and CRC checks. A lost delimiter can join two frames. The format does not promise that the loss of any single byte costs exactly one frame.

### Worked example

The six bytes `00 A5 C0 DB 11 22`, framed three ways by hand, without a CRC:

| Method | Bytes on the wire | Count |
|---|---|---|
| Marker `A5` with a one-byte body length | `A5 06 00 A5 C0 DB 11 22` | 8 |
| SLIP with a leading and a trailing END | `C0 00 A5 DB DC DB DD 11 22 C0` | 10 |
| COBS with a trailing zero delimiter | `01 06 A5 C0 DB 11 22 00` | 8 |

In the COBS form the code bytes are `01` and `06`.

## Field inventory

Decided so far:

- Status. One status byte carries an extended set of codes: a valid measurement, sensor not ready, invalid data, and distinguishable causes of a failed read.
- Time. After a read attempt, successful or failed, the time field holds the moment the read call completed. The field stays in the frame when a read is skipped because the sensor is not ready: it then holds the moment the application decided to skip the read. These marks are not the moment of the physical measurement inside the sensor.
- MPU-6050 temperature. The ordinary frame carries it in hundredths of a degree Celsius only; the exact raw value is not kept.
- BMP280 coefficients. They are sent in a service frame once after every successful init of the BMP280. A host that did not receive them can use the ready `temp_centi` and `press_q24_8` of the ordinary stream when the measurement status is valid; an independent check of the compensation from `raw_temp` and `raw_press` is then not available. Sending the coefficients on the host's request is not part of M6, because the board receives no commands; it is a possible later extension.

A preliminary budget of the selected fields gives 40 bytes for the data of one sampling period and 40 bytes for the data of the diagnostic report. These are sums of field sizes, not frame sizes on the wire.

Open:

- the numeric status codes;
- the structure of the service frame with the coefficients;
- the exact CRC and the bytes it covers;
- the byte order;
- the header;
- the final format of the frames;
- compatibility.
