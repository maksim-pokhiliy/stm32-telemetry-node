# Telemetry protocol v1

What the board sends to the host over the UART from M6 on. This file is the detailed protocol specification that [D-012](DECISIONS.md) refers to. D-012 holds the framing decision and its reasoning: COBS with a zero delimiter, the common header, the CRC, the byte order, and the receiver, compatibility and text rules. This file adds the byte layouts of the three frame types, the sensor status codes, the rules for the sequence number, the timestamps and the counters, the sender's rules after a failed transmission, the order of the receiver's checks, the size bounds and three reference frames, a SAMPLE, a DIAG and a CALIB.

State on 1 Dec 2026: the specification of protocol version 1 and its reference SAMPLE are complete. D-012 and the general rules date from 27 Nov 2026. The detailed tables and the reference frame were agreed during the M6 work and written into this file on 28 Nov 2026, after D-012 was committed. The rules for a failed transmission in sections 2.1 and 7.3 were decided later the same day and added together with the reference CALIB of section 7.4. On 30 Nov 2026 D-013 decided the conditions under which the firmware assigns the existing sensor statuses, and sections 4.2, 4.4, 4.5, 5, 6.2, 7.5, 9 and 13 were amended to match. Later that day the saturation of the DIAG interval counters was added to sections 6.1, 6.2, 6.3 and 13. Neither changed the wire format. On 1 Dec 2026 the reference DIAG of section 6.5 was added, taken from the firmware's self-test. The committed firmware sends all three frame types in NORMAL mode and implements D-013. Documenting and implementing the format does not mean that the acceptance of M6 is complete, and the milestone is still open. Section 13 records the three decisions taken after the layouts were agreed.

## 1. Scope and terminology

Protocol version 1 defines three frame types:

| Type | Name | Purpose | Nominal emission |
|---|---|---|---|
| `0x01` | SAMPLE | One common sensor collection round | Approximately every 100 ms |
| `0x02` | DIAG | Application readiness and diagnostic counters | Approximately every 1 s |
| `0x03` | CALIB | BMP280 calibration coefficients | Once after a successful BMP280 initialization |

All offsets in the field tables refer to the **decoded frame, before COBS encoding**, starting at offset zero.

The decoded frame consists of:

1. A two-byte common header.
2. A body specific to the frame type.
3. A two-byte CRC.

The common header is:

| Offset | Field | Width | Representation |
|---:|---|---:|---|
| 0 | `type` | 1 byte | Unsigned frame type |
| 1 | `version` | 1 byte | Global protocol version; `0x01` for this specification |

There is no explicit length field. The receiver compares the decoded length with the expected length for the supported type and version.

All multibyte numeric fields, including the CRC field, use **little-endian byte order**. Signed 16-bit fields use **two's complement**.

A `uint32` with the value `0x12345678` is sent as `78 56 34 12`, and a CRC with the value `0x6D02` is sent as `02 6D`.

The notation `uint24 LE` describes a three-byte wire representation. It does not require a native 24-bit C type.

Serialization follows the specified field offsets. C structure layout and padding do not define the wire format.

## 2. Framing and lengths

The transport uses the existing UART configuration: **115200 baud, 8N1**.

Each frame is transmitted as:

1. Serialize the common header and body.
2. Calculate CRC over those serialized bytes.
3. Append the two-byte CRC in little-endian order.
4. COBS-encode the complete decoded frame, including its CRC.
5. Append one `0x00` delimiter.

The delimiter is outside the COBS-encoded message.

| Type | Body, excluding header and CRC | CRC input | Decoded frame, including CRC | COBS segment, excluding delimiter | Complete wire frame |
|---|---:|---:|---:|---:|---:|
| SAMPLE | 40 bytes | 42 bytes | 44 bytes | 45 bytes | 46 bytes |
| DIAG | 42 bytes | 44 bytes | 46 bytes | 47 bytes | 48 bytes |
| CALIB | 24 bytes | 26 bytes | 28 bytes | 29 bytes | 30 bytes |

For these message lengths, COBS adds exactly one byte. The terminating delimiter adds another byte.

The version 1 receiver bounds are therefore:

- Maximum decoded frame: **46 bytes**.
- Maximum encoded segment, excluding its delimiter: **47 bytes**.
- Maximum complete wire frame: **48 bytes**.

These are different quantities and must not be used interchangeably.

### 2.1. Frame boundary recovery after a failed transmission

After a failed frame transmission, the sender abandons the remaining bytes of that frame. Before transmitting another frame, it must successfully transmit a separate zero delimiter, including waiting for TC. If transmitting that delimiter fails, no useful frame is transmitted in that attempt. The boundary-recovery requirement remains active.

The same boundary-recovery requirement applies after the NORMAL startup text. Extra zero delimiters are harmless because the receiver ignores empty segments.

SAMPLE sequence numbers are not reused after unsuccessful transmission. A transmission failure does not necessarily imply that the receiver lost the frame.

TC is the transmission complete flag in the status register of the USART (RM0383, section 19.6.1). The delimiter counts as transmitted when the transmitter reports the transmission complete, not when the byte has been written to the data register.

The delimiter ends whatever candidate the receiver has collected from the abandoned frame or from the text, so those bytes cannot join the next frame. Section 8.1 holds the receiver's treatment of empty segments, section 4.3 the sequence-number rule and section 10 the startup text.

## 3. CRC

The CRC algorithm is **CRC-16/IBM-3740**.

| Parameter | Value |
|---|---|
| `width` | 16 |
| `poly` | `0x1021` |
| `init` | `0xFFFF` |
| `refin` | `false` |
| `refout` | `false` |
| `xorout` | `0x0000` |
| `check` | `0x29B1` for the nine ASCII bytes of `123456789` |

An empty input produces `0xFFFF`.

CRC covers the serialized **type, version, and complete type-specific body**. It excludes:

- The CRC field itself.
- COBS code bytes.
- The terminating `0x00`.

The CRC field occupies the final two bytes of the decoded frame and is little-endian.

| Type | CRC field offset | Bytes covered by CRC |
|---|---:|---|
| SAMPLE | 42 | 0 to 41 |
| DIAG | 44 | 0 to 43 |
| CALIB | 26 | 0 to 25 |

The receiver recomputes CRC over the protected bytes and compares the result with the little-endian CRC field. Acceptance does not use a requirement that calculating CRC over the complete decoded frame must produce zero.

A matching CRC is required for frame acceptance. Whether an individual sensor measurement is usable is determined separately by its status.

## 4. SAMPLE, type `0x01`

### 4.1. Field layout

| Offset | Field | Width | Representation | Meaning / scale |
|---:|---|---:|---|---|
| 0 | `type` | 1 | `uint8` | `0x01` |
| 1 | `version` | 1 | `uint8` | `0x01` |
| 2 | `seq` | 4 | `uint32 LE` | Common collection-round sequence number |
| 6 | `mpu_time_ms` | 4 | `uint32 LE` | MPU read-attempt or skip-decision time |
| 10 | `bmp_time_ms` | 4 | `uint32 LE` | BMP read-attempt or skip-decision time |
| 14 | `mpu_status` | 1 | `uint8` | Sensor status code |
| 15 | `accel_x` | 2 | `int16 LE` | Raw acceleration counts; 16384 LSB/g |
| 17 | `accel_y` | 2 | `int16 LE` | Raw acceleration counts; 16384 LSB/g |
| 19 | `accel_z` | 2 | `int16 LE` | Raw acceleration counts; 16384 LSB/g |
| 21 | `mpu_temp_centi` | 2 | `int16 LE` | MPU temperature in 0.01 °C |
| 23 | `gyro_x` | 2 | `int16 LE` | Raw angular-rate counts; 131 LSB/(°/s) |
| 25 | `gyro_y` | 2 | `int16 LE` | Raw angular-rate counts; 131 LSB/(°/s) |
| 27 | `gyro_z` | 2 | `int16 LE` | Raw angular-rate counts; 131 LSB/(°/s) |
| 29 | `bmp_status` | 1 | `uint8` | Sensor status code |
| 30 | `raw_press` | 3 | `uint24 LE`, carrying 20 bits | BMP raw pressure; `0x00000` to `0xFFFFF` |
| 33 | `raw_temp` | 3 | `uint24 LE`, carrying 20 bits | BMP raw temperature; `0x00000` to `0xFFFFF` |
| 36 | `temp_centi` | 2 | `int16 LE` | BMP compensated temperature in 0.01 °C |
| 38 | `press_q24_8` | 4 | `uint32 LE` | BMP compensated pressure in units of 1/256 Pa |
| 42 | `crc` | 2 | `uint16 LE` | CRC over bytes 0 to 41 |

Decoded length: **44 bytes**.

Complete wire length: **46 bytes**.

### 4.2. Numeric representation and measurement use

Each signed 16-bit field has the representable integer range `-32768 to 32767`.

For temperature fields, this corresponds to a wire representation range of `-327.68 to 327.67 °C`. This is a representation range, not a statement about the sensors' physical operating ranges.

The MPU scale settings associated with version 1 are:

- Accelerometer: ±2 g, 16384 counts/g.
- Gyroscope: ±250 °/s, 131 counts/(°/s).

D-013 keeps these scales and selects the MPU filter setting DLPF_CFG=6 with SMPLRT_DIV=0. By the MPU-6000/MPU-6050 Register Map rev. 4.2, sections 4.2 and 4.3, this gives:

- Accelerometer: bandwidth 5 Hz, filter delay 19.0 ms.
- Gyroscope: bandwidth 5 Hz, filter delay 18.6 ms.
- Nominal sensor sample rate: 1 kHz.

The raw MPU temperature is not transmitted. `mpu_temp_centi` contains the converted temperature.

For both BMP raw fields, the upper four bits of the third transmitted byte must be zero. Values exceeding `0xFFFFF` are outside the defined field range.

The BMP raw fields contain the sensor's output-register values before software compensation. With the internal IIR filter of the BMP280 enabled, as D-011 configures it, they may already include internal filtering and are not necessarily unfiltered ADC results.

The BMP280 converts on its own cycle in normal mode, and the application polls it without synchronizing to that cycle. This asynchronous polling does not guarantee a newly completed conversion for every SAMPLE. The calculated maximum conversion cycle under the applicable datasheet conditions is 121.325 ms (D-013); this is not an end-to-end age guarantee.

`press_q24_8` is an unsigned integer. Pressure in pascals is:

`press_q24_8 / 256`

The integer-pascal representation is derivable as:

`press_q24_8 >> 8`

It is not transmitted separately.

MPU measurement fields are usable only when `mpu_status == VALID`. BMP measurement fields are usable only when `bmp_status == VALID`. Section 5 gives the meaning of `VALID` under D-013.

### 4.3. Sequence number

The first SAMPLE sequence number is zero.

The sequence advances once per performed common collection round, independently of:

- Whether either sensor read succeeds.
- Whether either sensor is ready.
- Whether UART transmission succeeds.

A sequence number associated with a failed transmission is not reused for a later collection round.

The counter wraps modulo 2^32: `0xFFFFFFFF` is followed by `0x00000000`.

After a board reset, it starts from zero again.

### 4.4. Timestamps

Both timestamp fields are present in every SAMPLE.

Their interpretation is:

| Sensor outcome | Timestamp meaning |
|---|---|
| Read succeeds | Time immediately after the corresponding raw-read driver call returns |
| Read fails | Time immediately after that failed read call returns |
| Read is skipped because the sensor is not ready | Time of the decision to skip the read |

For MPU, the corresponding call is `mpu6050_read_sample()`.

For BMP, it is `bmp280_read_raw()`. The BMP timestamp is taken after that call and before subsequent compensation. A later compensation failure does not change the timestamp.

Under D-013 the read-completion timestamp includes the measurement-read transaction and all configuration-validation transactions performed by the corresponding sensor-read function. It is taken after that function returns, regardless of success or failure. The BMP timestamp remains before software compensation. For `NOT_READY`, the timestamp remains the time of the decision to skip the read.

The timestamps use the board's unsigned 32-bit millisecond clock. They wrap after approximately 49.7 days and restart after a board reset.

These are software read-completion or skip-decision times. They are not the times at which the sensors physically performed their measurements.

No filter-delay subtraction or estimate of the physical conversion time is applied.

Two timestamp fields are retained because the sensors are read sequentially.

### 4.5. Invalid measurements and zero filling

For every known status other than `VALID`, all measurement fields belonging to that sensor must contain zero:

| Sensor | Measurement byte range to zero |
|---|---|
| MPU | 15 to 28 inclusive |
| BMP | 30 to 41 inclusive |

The sequence number, timestamps, and status fields are not measurement placeholders and are not zeroed by this rule.

A failure of one sensor does not invalidate a valid measurement from the other sensor.

Zero-valued measurement fields alone do not indicate a failed measurement. The corresponding status determines whether they can be used.

If a measurement value cannot be represented in its selected wire field, the application assigns that sensor `INVALID_DATA` and zeroes all of that sensor's measurement fields.

This representability rule applies to SAMPLE measurements. It does not define overflow handling for DIAG counters.

A mismatch between the sensor's expected and observed configuration results in `INVALID_DATA` for that sensor (D-013).

The sensor driver's output is not published on a failed read or configuration validation.

## 5. Sensor status codes

These are explicit protocol codes. They must not be obtained by blindly casting the firmware's internal `status_t`, whose numeric values need not match.

| Code | Name | Meaning | Measurement fields usable? | Measurement contents |
|---|---|---|---|---|
| `0x00` | `VALID` | Measurement passed the required checks | Yes | Actual values |
| `0x01` | `NOT_READY` | Sensor not ready; read skipped | No | All zero |
| `0x02` | `INVALID_DATA` | Read data rejected during required conversion or validation | No | All zero |
| `0x03` | `NACK_ADDR` | Address NACK | No | All zero |
| `0x04` | `NACK_DATA` | Data NACK | No | All zero |
| `0x05` | `TIMEOUT` | Read attempt timed out | No | All zero |
| `0x06` | `BUS_ERROR` | Bus error | No | All zero |
| `0x07` | `OTHER_ERROR` | Other read failure | No | All zero |

`INVALID_DATA` includes compensation failures, measurement values that cannot be represented in the selected wire fields, and a sensor configuration that does not match the expected settings (D-013).

D-013 distinguishes transport failures, configuration-validation failures and compensation failures:

| Measurement outcome | Protocol status | Readiness effect |
|---|---|---|
| Successful read, validation and conversion | `VALID` | Retained |
| Read skipped because sensor is not ready | `NOT_READY` | Unchanged |
| Required I2C transaction fails | Corresponding existing I2C error code | Cleared |
| Sensor configuration mismatch | `INVALID_DATA` | Cleared |
| Compensation or conversion fails | `INVALID_DATA` | Retained |
| Measurement cannot fit its wire fields | `INVALID_DATA` | Retained |

Readiness is the application readiness that DIAG reports, section 6.3. While a sensor is not ready, its read is skipped and SAMPLE reports `NOT_READY` for it; D-013 holds the reinitialization policy.

The firmware's `DRIVER_INVALID_DATA` maps explicitly to protocol `INVALID_DATA` (`0x02`). The internal driver status value is not transmitted directly.

Under D-013, `VALID` means that:

- The sensor was ready for the attempted measurement.
- All required measurement and configuration reads succeeded.
- The checked configuration matched the expected settings.
- Required conversion or compensation succeeded.
- The resulting measurement fits the existing protocol fields.

`VALID` does not guarantee absolute physical accuracy, removal of bias, complete elimination of aliasing, a distinct physical conversion for every application poll, or an exact physical measurement time.

D-013 does not alter the protocol status numbers and introduces no new wire status.

For a supported protocol version, an unknown sensor status makes the **entire SAMPLE invalid**. The receiver rejects that SAMPLE, including the other sensor's measurement.

This is a violation of the protocol specification; it does not by itself prove that the bytes were corrupted during transport.

## 6. DIAG, type `0x02`

### 6.1. Field layout

| Offset | Field | Width | Representation | Meaning |
|---:|---|---:|---|---|
| 0 | `type` | 1 | `uint8` | `0x02` |
| 1 | `version` | 1 | `uint8` | `0x01` |
| 2 | `uptime_s` | 4 | `uint32 LE` | Current millisecond clock divided by 1000 |
| 6 | `recover` | 4 | `uint32 LE` | Cumulative I2C recovery count |
| 10 | `bus_clear` | 4 | `uint32 LE` | Cumulative I2C bus-clear count |
| 14 | `mpu_ready` | 1 | `uint8` | MPU readiness snapshot; 0 or 1 |
| 15 | `mpu_ok` | 2 | `uint16 LE` | Successful MPU measurements during the interval |
| 17 | `mpu_nack` | 2 | `uint16 LE` | MPU address or data NACK outcomes |
| 19 | `mpu_timeout` | 2 | `uint16 LE` | MPU timeout outcomes |
| 21 | `mpu_bus` | 2 | `uint16 LE` | MPU bus-error outcomes |
| 23 | `mpu_other` | 2 | `uint16 LE` | Other MPU read-failure outcomes |
| 25 | `mpu_comp_error` | 2 | `uint16 LE` | MPU `INVALID_DATA` outcomes |
| 27 | `bmp_ready` | 1 | `uint8` | BMP readiness snapshot; 0 or 1 |
| 28 | `bmp_ok` | 2 | `uint16 LE` | Successful BMP measurements during the interval |
| 30 | `bmp_nack` | 2 | `uint16 LE` | BMP address or data NACK outcomes |
| 32 | `bmp_timeout` | 2 | `uint16 LE` | BMP timeout outcomes |
| 34 | `bmp_bus` | 2 | `uint16 LE` | BMP bus-error outcomes |
| 36 | `bmp_other` | 2 | `uint16 LE` | Other BMP read-failure outcomes |
| 38 | `bmp_comp_error` | 2 | `uint16 LE` | BMP `INVALID_DATA` outcomes |
| 40 | `last_sample_seq` | 4 | `uint32 LE` | Most recently formed SAMPLE sequence number |
| 44 | `crc` | 2 | `uint16 LE` | CRC over bytes 0 to 43 |

Decoded length: **46 bytes**.

Complete wire length: **48 bytes**.

All interval counters have the wire representation range `0 to 65535`.

All twelve interval outcome counters retain their `uint16` wire representation. The application maintains the internal counters as `uint32`.

Both `mpu_comp_error` and `bmp_comp_error` are present.

### 6.2. One attempt, one final outcome

Each periodic sensor measurement attempt contributes to exactly one final outcome counter:

| Final sensor status | Counter increment |
|---|---|
| `VALID` | `*_ok` |
| `NOT_READY` | None; no read was attempted |
| `INVALID_DATA` | `*_comp_error` |
| `NACK_ADDR` | `*_nack` |
| `NACK_DATA` | `*_nack` |
| `TIMEOUT` | `*_timeout` |
| `BUS_ERROR` | `*_bus` |
| `OTHER_ERROR` | `*_other` |

The historical names `mpu_comp_error` and `bmp_comp_error` are retained with an expanded definition: they count attempts whose read data could not become a usable measurement because required conversion or validation failed.

`*_ok` is incremented only after all required measurement checks succeed.

A successful I2C read followed by failed compensation contributes to `*_comp_error`, not to both `*_ok` and `*_comp_error`.

A configuration-validation failure contributes one `INVALID_DATA` outcome to the corresponding `*_comp_error` counter (D-013).

Failure of a required I2C validation transaction contributes one corresponding transport-error outcome, not an additional `INVALID_DATA` outcome.

A measurement read and its configuration checks are one periodic measurement attempt, not multiple diagnostic attempts.

Initialization and reinitialization operations are not periodic measurement attempts. Their outcomes do not increment the periodic measurement outcome counters. The existing cumulative I2C recovery and bus-clear counters, `recover` and `bus_clear`, retain their meanings.

UART transmission success or failure does not change the sensor outcome.

The sum of a sensor's internal interval counters equals the number of its attempted periodic measurements. It can be smaller than the number of SAMPLE collection rounds because `NOT_READY` rounds do not attempt a read.

The sum of the transmitted counters may be smaller than the number of attempted periodic measurements if saturation occurs (section 6.3).

### 6.3. Snapshot and reset semantics

The interval counters cover the period since their initialization or the previous DIAG formation.

The application snapshots and resets them when forming DIAG, independently of transmission success.

When forming a DIAG snapshot, each interval counter is independently converted to its wire representation by taking the minimum of its current value and 65535.

A received value of 65535 represents 65535 or more outcomes. The receiver cannot distinguish exact equality from saturation.

The application resets the original interval counters after taking the snapshot, independently of subsequent encoding or transmission success. Excess counts are not carried into the following interval.

If a DIAG frame is lost, its interval is not accumulated into the next DIAG.

`recover` and `bus_clear` are cumulative counters since boot. They are not reset after each DIAG.

The cumulative `recover` and `bus_clear` counters retain their existing `uint32` representation and semantics.

`mpu_ready` and `bmp_ready` describe application readiness at the snapshot time. They do not encode the result of the latest read. A ready sensor may still have a failed read attempt.

`last_sample_seq` is the sequence number of the last **formed** SAMPLE at the DIAG snapshot. It does not mean the last successfully transmitted or received SAMPLE.

The first DIAG is formed only after the first SAMPLE.

### 6.4. Uptime semantics

`uptime_s` is calculated as:

`floor(uint32_millisecond_clock / 1000)`

Its actual range under this definition is `0 to 4,294,967` seconds.

It wraps when the underlying millisecond clock wraps, approximately every 49.7 days. The `uint32` wire representation does not imply an independently accumulated 32-bit seconds counter.

DIAG does not repeat the latest temperatures or pressure because those measurements are already carried by SAMPLE.

### 6.5. Reference DIAG

A byte-level reference for the layout of section 6.1. Like the reference SAMPLE of section 11 it is a synthetic serialization example, not a measurement captured from the board. Its counter values were chosen for the firmware's self-test and are not asserted to describe a real interval.

| Field | Value | Wire bytes |
|---|---:|---|
| `type` | `0x02` | `02` |
| `version` | `0x01` | `01` |
| `uptime_s` | 12 | `0C 00 00 00` |
| `recover` | 3 | `03 00 00 00` |
| `bus_clear` | 1 | `01 00 00 00` |
| `mpu_ready` | 1 | `01` |
| `mpu_ok` | 10 | `0A 00` |
| `mpu_nack` | 0 | `00 00` |
| `mpu_timeout` | 1 | `01 00` |
| `mpu_bus` | 0 | `00 00` |
| `mpu_other` | 0 | `00 00` |
| `mpu_comp_error` | 0 | `00 00` |
| `bmp_ready` | 1 | `01` |
| `bmp_ok` | 9 | `09 00` |
| `bmp_nack` | 0 | `00 00` |
| `bmp_timeout` | 0 | `00 00` |
| `bmp_bus` | 1 | `01 00` |
| `bmp_other` | 0 | `00 00` |
| `bmp_comp_error` | 2 | `02 00` |
| `last_sample_seq` | 42 | `2A 00 00 00` |

Protected bytes, 44 bytes:

```text
02 01 0C 00 00 00 03 00 00 00 01 00 00 00 01 0A
00 00 00 01 00 00 00 00 00 00 00 01 09 00 00 00
00 00 01 00 00 00 02 00 2A 00 00 00
```

CRC-16/IBM-3740 over these 44 bytes:

`0xFBC0`

The appended CRC bytes are `C0 FB`. They occupy offsets 44 and 45 of the decoded frame.

Complete decoded frame, 46 bytes:

```text
02 01 0C 00 00 00 03 00 00 00 01 00 00 00 01 0A
00 00 00 01 00 00 00 00 00 00 00 01 09 00 00 00
00 00 01 00 00 00 02 00 2A 00 00 00 C0 FB
```

The decoded frame holds 31 zero bytes, so the COBS segment has 32 blocks and 47 bytes. Lengths of the non-zero runs of the decoded frame:

```text
3, 0, 0, 1, 0, 0, 1, 0, 0, 2, 0, 0, 1, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1, 0, 0, 1, 1, 0, 0, 2
```

The corresponding code bytes:

```text
04 01 01 02 01 01 02 01 01 03 01 01 02 01 01 01 01 01 01 03 01 01 01 01 02 01 01 02 02 01 01 03
```

Complete wire frame, 48 bytes:

```text
04 02 01 0C 01 01 02 03 01 01 02 01 01 01 03 01
0A 01 01 02 01 01 01 01 01 01 01 03 01 09 01 01
01 01 02 01 01 01 02 02 02 2A 01 01 03 C0 FB 00
```

The final `00` is the external frame delimiter.

These are the bytes of the author's DIAG self-test in `src/selftest.c`, which compares the firmware's encoder with them, decoded and on the wire. Both verdicts passed in the author's regression run of 1 Dec 2026. An independent recalculation in review, with an encoder written from sections 2, 3 and 6.1, gives the same bytes.

## 7. CALIB, type `0x03`

### 7.1. Field layout

| Offset | Field | Width | Representation | Representable range |
|---:|---|---:|---|---|
| 0 | `type` | 1 | `uint8` | `0x03` |
| 1 | `version` | 1 | `uint8` | `0x01` |
| 2 | `dig_T1` | 2 | `uint16 LE` | 0 to 65535 |
| 4 | `dig_T2` | 2 | `int16 LE` | -32768 to 32767 |
| 6 | `dig_T3` | 2 | `int16 LE` | -32768 to 32767 |
| 8 | `dig_P1` | 2 | `uint16 LE` | 0 to 65535 |
| 10 | `dig_P2` | 2 | `int16 LE` | -32768 to 32767 |
| 12 | `dig_P3` | 2 | `int16 LE` | -32768 to 32767 |
| 14 | `dig_P4` | 2 | `int16 LE` | -32768 to 32767 |
| 16 | `dig_P5` | 2 | `int16 LE` | -32768 to 32767 |
| 18 | `dig_P6` | 2 | `int16 LE` | -32768 to 32767 |
| 20 | `dig_P7` | 2 | `int16 LE` | -32768 to 32767 |
| 22 | `dig_P8` | 2 | `int16 LE` | -32768 to 32767 |
| 24 | `dig_P9` | 2 | `int16 LE` | -32768 to 32767 |
| 26 | `crc` | 2 | `uint16 LE` | CRC over bytes 0 to 25 |

Decoded length: **28 bytes**.

Complete wire length: **30 bytes**.

CALIB contains exactly twelve two-byte coefficients, in this order:

`dig_T1`, `dig_T2`, `dig_T3`, `dig_P1`, `dig_P2`, `dig_P3`, `dig_P4`, `dig_P5`, `dig_P6`, `dig_P7`, `dig_P8`, `dig_P9`.

Only `dig_T1` and `dig_P1` are unsigned.

The coefficients are the calibration values read from the particular BMP280 device. They are not universal constants shared by all sensors.

### 7.2. Emission and host behavior

CALIB is emitted once after a successful BMP280 initialization, before the first SAMPLE using that calibration.

An unsuccessful initialization does not produce CALIB.

If a later successful reinitialization occurs, the same ordering applies to that initialization.

CALIB is not included in the periodic 100 ms or 1 s traffic budget.

If the host misses CALIB, it may still use the compensated `temp_centi` and `press_q24_8` fields from valid SAMPLE frames. It cannot independently reproduce the compensation from the raw fields without the corresponding calibration coefficients.

M6 does not define a host request command, UART receive command protocol, periodic CALIB retransmission, or guaranteed delivery mechanism.

### 7.3. Transmission priority and failure

After successful BMP280 initialization, CALIB takes transmission priority over the first SAMPLE using that calibration.

Failure to transmit the required preliminary delimiter does not count as an attempt to transmit CALIB itself. CALIB remains pending.

Once transmission of the CALIB frame itself has been attempted, it is not automatically retransmitted, regardless of the UART result. Subsequent SAMPLE frames may be transmitted after the boundary has been restored.

No guaranteed delivery, periodic retransmission or host request mechanism is introduced.

The preliminary delimiter is the one that section 2.1 requires after the startup text or after a failed frame.

### 7.4. Reference CALIB

A byte-level reference for the layout of section 7.1. Unlike the reference SAMPLE of section 11 it is not synthetic: the coefficients are those of the author's BMP280, as recorded in [HARDWARE.md](HARDWARE.md). Another sensor has other coefficients and gives other bytes.

| Field | Value | Wire bytes |
|---|---:|---|
| `dig_T1` | 28492 | `4C 6F` |
| `dig_T2` | 26521 | `99 67` |
| `dig_T3` | 50 | `32 00` |
| `dig_P1` | 36606 | `FE 8E` |
| `dig_P2` | -10638 | `72 D6` |
| `dig_P3` | 3024 | `D0 0B` |
| `dig_P4` | 7007 | `5F 1B` |
| `dig_P5` | -114 | `8E FF` |
| `dig_P6` | -7 | `F9 FF` |
| `dig_P7` | 15500 | `8C 3C` |
| `dig_P8` | -14600 | `F8 C6` |
| `dig_P9` | 6000 | `70 17` |

Protected bytes, 26 bytes:

```text
03 01 4C 6F 99 67 32 00 FE 8E 72 D6 D0 0B 5F 1B
8E FF F9 FF 8C 3C F8 C6 70 17
```

CRC-16/IBM-3740 over these 26 bytes:

`0x7FB8`

The appended CRC bytes are `B8 7F`. They occupy offsets 26 and 27 of the decoded frame.

Complete decoded frame, 28 bytes:

```text
03 01 4C 6F 99 67 32 00 FE 8E 72 D6 D0 0B 5F 1B
8E FF F9 FF 8C 3C F8 C6 70 17 B8 7F
```

The decoded frame holds one zero byte, at offset 7: the high byte of `dig_T3`. The COBS segment therefore has two blocks. The code byte `08` is followed by the seven bytes before the zero, and the code byte `15`, which is 21, by the twenty bytes after it.

Complete wire frame, 30 bytes:

```text
08 03 01 4C 6F 99 67 32 15 FE 8E 72 D6 D0 0B 5F
1B 8E FF F9 FF 8C 3C F8 C6 70 17 B8 7F 00
```

The final `00` is the external frame delimiter.

The reference was calculated independently by ChatGPT and subsequently matched byte for byte by a CALIB frame captured from the physical board.

### 7.5. Calibration lifecycle on loss of readiness

A pending CALIB belongs to a particular successful BMP280 initialization. If that initialization's readiness is lost before transmission is attempted, the pending CALIB is cancelled.

A new successful initialization establishes a new pending CALIB with freshly read coefficients.

Cancelling CALIB does not affect UART boundary-recovery state.

A not-ready BMP must not prevent transmission of SAMPLE frames merely because a CALIB from an earlier initialization was pending.

The transmission-attempt and retransmission rules of section 7.3 are unchanged. The decision is D-013.

## 8. Receiver processing order

The receiver uses the following order.

### 8.1. Delimiting and bounds

Collect nonzero bytes until a `0x00` delimiter is received.

An empty segment between delimiters is ignored.

An encoded candidate may contain at most **47 bytes**, excluding its delimiter.

If a 48th nonzero byte arrives before the delimiter:

- Discard the accumulated candidate.
- Discard subsequent bytes through the next `0x00`, inclusive.
- Start collecting a new candidate after that delimiter.

### 8.2. Validation sequence

For each nonempty, bounded candidate:

1. **COBS decode.** Reject malformed encoding. The decoded result must not exceed 46 bytes.
2. **Minimum decoded length.** Require at least four bytes: type, version, and two CRC bytes.
3. **Version.** If the global protocol version is unsupported, skip the frame without checking its CRC.
4. **CRC.** For a supported version, read the final two decoded bytes as a little-endian CRC and compare against CRC calculated over all preceding decoded bytes. Reject a mismatch.
5. **Type.** If the type is unknown, skip the frame.
6. **Exact decoded length.** Require 44 bytes for SAMPLE, 46 for DIAG, or 28 for CALIB.
7. **Mandatory field constraints.** Reject violations of the specified constraints.
8. **Use accepted data.** Apply the per-sensor status rules before using SAMPLE measurements.

Four bytes is only the structural minimum needed to continue validation. It is not the length of a valid known frame type.

For protocol version 1, the following additional field constraints are mandatory and exhaustive after successful structural, version, CRC, type and length validation:

- SAMPLE: both sensor status codes must be known.
- SAMPLE: both BMP raw fields must fit within 20 bits.
- SAMPLE: all measurement fields belonging to a sensor with a non-`VALID` status must be zero.
- DIAG: both readiness flags must be either 0 or 1.
- DIAG: `uptime_s` must not exceed 4,294,967.
- CALIB: no additional field constraints beyond the specified numeric representations.

Physical plausibility checks are not part of receiver validation. Measurement validity is determined by the firmware and communicated through sensor status fields. Further measurement validity rules belong to D-013.

No measurement from a rejected or skipped candidate is used.

### 8.3. Consequences of the selected order

An unknown type with a supported version is checked for CRC before it is classified as an unknown type.

An unsupported version is skipped before CRC checking.

Therefore, corruption that changes the version byte to an unsupported value is classified as an unsupported version under this ordering. Such a classification does not prove that a sender intentionally transmitted a future protocol version.

## 9. Global version and compatibility

The `version` byte identifies a **global protocol version**, shared by all frame types emitted under that version.

An incompatible change to any existing frame type increments the global version for **all types**, including types whose layouts did not change.

A receiver supporting only version 1 skips version 2 frames, including frames whose individual layouts happen to remain unchanged.

Adding a new frame type is compatible without a version increment when the existing protocol rules and existing frame types remain unchanged.

A receiver implementing the version 1 bounds discards an encoded segment longer than 47 bytes as oversized, regardless of its type. It resumes collection after the next zero delimiter. A future longer frame therefore cannot necessarily be classified as an unknown type by an existing receiver. The existing version 1 size bounds remain unchanged.

Changes requiring a new global version include:

- Adding or removing a field in an existing type.
- Changing field order or width.
- Changing a field's meaning.
- Changing units or scale.
- Changing existing sensor status codes or their meanings.

Types do not have independently advancing version numbers.

D-013 specifies the firmware-side conditions for assigning the existing statuses. It introduces no new status encoding, field, unit, scale or wire layout. The protocol version remains `0x01`.

## 10. Text and binary output modes

### NORMAL

A short boot text message is allowed. D-012 limits it to one short text line.

At least one `0x00` must be transmitted after the boot text and before the first useful binary frame. The boundary-recovery requirement of section 2.1 applies to this delimiter: until it has been transmitted successfully, no useful frame is sent.

After this transition, output consists only of binary protocol frames, including error and status reporting.

### SELFTEST

SELFTEST remains textual for its entire execution, including the continuing measurements after the tests.

The NORMAL binary-output rule does not apply to SELFTEST.

## 11. Reference SAMPLE

This is a synthetic serialization reference. It is not a measurement captured from the board.

The BMP raw values and compensated values in this example are not asserted to match a particular real calibration set.

The author assembled it by hand: laid the field values out into the 42 protected bytes, worked through the bitwise CRC calculation on short examples, and built the COBS encoding block by block and the complete frame on the wire. The CRC of the complete message was checked by a tool calculation. The complete COBS result was checked by decoding it back and checking the CRC again.

### 11.1. Input values

| Field | Value |
|---|---|
| `type` | `0x01` |
| `version` | `0x01` |
| `seq` | `0x01020304` |
| `mpu_time_ms` | `0x00100020` |
| `bmp_time_ms` | `0x00100025` |
| `mpu_status` | `VALID`, `0x00` |
| `accel_x` | -3648 |
| `accel_y` | 0 |
| `accel_z` | 16384 |
| `mpu_temp_centi` | 2471 |
| `gyro_x` | -131 |
| `gyro_y` | 0 |
| `gyro_z` | 131 |
| `bmp_status` | `VALID`, `0x00` |
| `raw_press` | `0x54321` |
| `raw_temp` | `0xABCDE` |
| `temp_centi` | 2350 |
| `press_q24_8` | `25600128`, hexadecimal `0x0186A080`, corresponding to 100000.5 Pa |

Two representation examples:

- `-3648` is `0xF1C0` in 16-bit two's complement, wire bytes `C0 F1`.
- Raw `0x54321` has the three-byte little-endian representation `21 43 05`.

### 11.2. Protected bytes: 42 bytes

```text
01 01 04 03 02 01 20 00 10 00 25 00 10 00 00 C0
F1 00 00 00 40 A7 09 7D FF 00 00 83 00 00 21 43
05 DE BC 0A 2E 09 80 A0 86 01
```

CRC-16/IBM-3740 over these 42 bytes:

`0x193E`

The appended CRC bytes are:

`3E 19`

They occupy offsets 42 and 43 of the decoded frame.

### 11.3. Complete decoded frame: 44 bytes

```text
01 01 04 03 02 01 20 00 10 00 25 00 10 00 00 C0
F1 00 00 00 40 A7 09 7D FF 00 00 83 00 00 21 43
05 DE BC 0A 2E 09 80 A0 86 01 3E 19
```

### 11.4. COBS-encoded segment: 45 bytes

Lengths of the non-zero runs of the decoded frame:

```text
7, 1, 1, 1, 0, 2, 0, 0, 5, 0, 1, 0, 14
```

The corresponding code bytes:

```text
08 02 02 02 01 03 01 01 06 01 02 01 0F
```

The encoded segment:

```text
08 01 01 04 03 02 01 20 02 10 02 25 02 10 01 03
C0 F1 01 01 06 40 A7 09 7D FF 01 02 83 01 0F 21
43 05 DE BC 0A 2E 09 80 A0 86 01 3E 19
```

### 11.5. Complete wire frame: 46 bytes

```text
08 01 01 04 03 02 01 20 02 10 02 25 02 10 01 03
C0 F1 01 01 06 40 A7 09 7D FF 01 02 83 01 0F 21
43 05 DE BC 0A 2E 09 80 A0 86 01 3E 19 00
```

The final `00` is the external frame delimiter. It is not part of the decoded frame and is not included in CRC.

Decoding the segment gives exactly the 44 source bytes. The first 42 give the CRC `0x193E`, and the last two hold that number little-endian.

In the stretch `03 C0 F1 01 01 06` the first source zero is restored after the block `03 C0 F1`, the second after the first empty block `01`, the third after the second empty block `01`. After the last block of the frame no extra data zero is added.

## 12. Nominal traffic budget

At ten SAMPLE frames and one DIAG frame per second:

`10 × 46 + 48 = 508 bytes/s`

At 115200 baud with 8N1, the nominal capacity is:

`115200 / 10 = 11520 bytes/s`

The corresponding nominal line utilization is `508 / 11520 × 100`, about 4.41%.

This excludes the boot text and the CALIB frame that follows each successful BMP280 initialization (section 7.2), 30 bytes on the wire.

## 13. Decisions taken after the layouts were agreed

These three matters were left open when the wire layouts were agreed. The author has since decided each of them, and none of the decisions changed a frame layout or a receiver bound.

### DIAG counter representability

Interval counters have a 16-bit wire representation. The author decided on 30 Nov 2026 that an interval count exceeding 65535 saturates at 65535 when a DIAG snapshot is formed, and this matter is no longer open. Section 6.3 gives the rule.

Modulo truncation was rejected because a large count could be misrepresented as a small count. No overflow flag, additional field or wider counter is introduced.

The SAMPLE rule that an unrepresentable measurement gives `INVALID_DATA` does not apply to DIAG counters.

The protocol version remains `0x01`. All frame layouts and receiver bounds remain unchanged.

### Measurement validity and recovery details

The author decided these matters on 30 Nov 2026 in D-013, and they are no longer open: the MPU filter setting, the freshness policy of the BMP280, the configuration check in every measurement read, which also detects a sensor reset that changed the checked configuration, the rule that no physical plausibility threshold rejects a measurement on its own, readiness and reinitialization, and the lifecycle of a pending CALIB. Sections 4.2, 4.4, 4.5, 5, 6.2 and 7.5 state what they mean for the protocol. The retry interval, the initialization delays and the expected register values are in D-013.

### Transmission failure handling

The author decided on 28 Nov 2026 what the sender does after a failed transmission, and these matters are no longer open. Section 2.1 gives the recovery of the frame boundary after a partially transmitted frame, and section 7.3 the handling of a failed CALIB transmission.

The agreed sequence-number and DIAG counter-reset semantics of sections 4.3 and 6.3 still specify what happens to those values when transmission fails.

Protocol version 1 has no guaranteed delivery, no periodic retransmission and no host request mechanism. Implementation details beyond the rules of sections 2.1 and 7.3 must not be inferred as additional accepted protocol rules.

## 14. Background: the framing choice

The framing is decided in D-012. A frame is encoded with COBS, and frames are separated by a zero byte.

Why COBS: the overhead is small and bounded for short frames, the encoded frame contains no zero, and a receiver that connects in the middle of the stream finds the boundaries again.

What was rejected:

- A marker byte with a length. The marker value also occurs inside the data, and recovery after corruption is harder.
- SLIP. Its expansion depends on the content and reaches a doubling of the body for the least convenient data.

Synchronisation on the delimiter does not by itself confirm integrity. A candidate frame has to pass the COBS, format, length and CRC checks; section 8 gives their order. A lost delimiter can join two frames. The format does not promise that the loss of any single byte costs exactly one frame.

### 14.1. Worked exercise of the framing

The six bytes `00 A5 C0 DB 11 22`, framed three ways by hand, without a CRC:

| Method | Bytes on the wire | Count |
|---|---|---|
| Marker `A5` with a one-byte body length | `A5 06 00 A5 C0 DB 11 22` | 8 |
| SLIP with a leading and a trailing END | `C0 00 A5 DB DC DB DD 11 22 C0` | 10 |
| COBS with a trailing zero delimiter | `01 06 A5 C0 DB 11 22 00` | 8 |

In the COBS form the code bytes are `01` and `06`.

The six bytes are an exercise in framing and not a telemetry message: they have no header and no CRC. The reference frames of the protocol are in sections 7.4 and 11.
