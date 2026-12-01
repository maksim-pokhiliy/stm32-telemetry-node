#ifndef TELEMETRY_H
#define TELEMETRY_H

#include <stddef.h>
#include <stdint.h>

#define TELEMETRY_SAMPLE_LEN 44u
#define TELEMETRY_CALIB_LEN 28u
#define TELEMETRY_CALIB_WIRE_LEN 30u
#define TELEMETRY_DIAG_LEN 46u
#define TELEMETRY_DIAG_WIRE_LEN 48u
#define TELEMETRY_UPTIME_S_MAX 4294967u

#define TELEMETRY_STATUS_VALID 0x00u
#define TELEMETRY_STATUS_NOT_READY 0x01u
#define TELEMETRY_STATUS_INVALID_DATA 0x02u
#define TELEMETRY_STATUS_NACK_ADDR 0x03u
#define TELEMETRY_STATUS_NACK_DATA 0x04u
#define TELEMETRY_STATUS_TIMEOUT 0x05u
#define TELEMETRY_STATUS_BUS_ERROR 0x06u
#define TELEMETRY_STATUS_OTHER_ERROR 0x07u

typedef struct {
  uint32_t seq;
  uint32_t mpu_time_ms;
  uint32_t bmp_time_ms;
  uint8_t mpu_status;
  int16_t accel_x;
  int16_t accel_y;
  int16_t accel_z;
  int32_t mpu_temp_centi;
  int16_t gyro_x;
  int16_t gyro_y;
  int16_t gyro_z;
  uint8_t bmp_status;
  uint32_t raw_press;
  uint32_t raw_temp;
  int32_t temp_centi;
  uint32_t press_q24_8;
} telemetry_sample_t;

typedef struct {
  uint16_t dig_T1;
  int16_t dig_T2;
  int16_t dig_T3;
  uint16_t dig_P1;
  int16_t dig_P2;
  int16_t dig_P3;
  int16_t dig_P4;
  int16_t dig_P5;
  int16_t dig_P6;
  int16_t dig_P7;
  int16_t dig_P8;
  int16_t dig_P9;
} telemetry_calib_t;

typedef struct {
  uint32_t uptime_s;
  uint32_t recover;
  uint32_t bus_clear;
  uint8_t mpu_ready;
  uint16_t mpu_ok;
  uint16_t mpu_nack;
  uint16_t mpu_timeout;
  uint16_t mpu_bus;
  uint16_t mpu_other;
  uint16_t mpu_comp_error;
  uint8_t bmp_ready;
  uint16_t bmp_ok;
  uint16_t bmp_nack;
  uint16_t bmp_timeout;
  uint16_t bmp_bus;
  uint16_t bmp_other;
  uint16_t bmp_comp_error;
  uint32_t last_sample_seq;
} telemetry_diag_t;

/*
 * Encodes one SAMPLE frame into out.
 * On success returns 44 (decoded bytes including CRC, without COBS and without
 * the trailing delimiter). On failure returns 0 and leaves out unchanged.
 * sample and out must not overlap.
 */
size_t telemetry_encode_sample(const telemetry_sample_t *sample, uint8_t *out,
                               size_t capacity);

/*
 * Encodes one CALIB frame into out.
 * On success returns 28 (decoded bytes including CRC). On failure returns 0
 * and leaves out unchanged. calib and out must not overlap.
 */
size_t telemetry_encode_calib(const telemetry_calib_t *calib, uint8_t *out,
                              size_t capacity);

#define TELEMETRY_COBS_MAX_INPUT 46u

/*
 * COBS-encodes data into out. Does not add the trailing delimiter.
 * Input length must be in 0…TELEMETRY_COBS_MAX_INPUT.
 * On success returns the encoded length. On failure returns 0 and leaves out
 * unchanged. data and out must not overlap. data may be NULL when len == 0.
 */
size_t telemetry_cobs_encode(const uint8_t *data, size_t len, uint8_t *out,
                             size_t capacity);

/*
 * Encodes a SAMPLE and then COBS-frames it, appending the trailing 00.
 * On success returns the full wire length (46 for a normal SAMPLE).
 * On failure returns 0 and leaves out unchanged.
 */
size_t telemetry_encode_sample_wire(const telemetry_sample_t *sample,
                                    uint8_t *out, size_t capacity);

/*
 * Encodes a CALIB and then COBS-frames it, appending the trailing 00.
 * On success returns the full wire length (30 for a normal CALIB).
 * On failure returns 0 and leaves out unchanged.
 */
size_t telemetry_encode_calib_wire(const telemetry_calib_t *calib, uint8_t *out,
                                   size_t capacity);

/*
 * Encodes one DIAG frame into out.
 * On success returns 46 (decoded bytes including CRC). On failure returns 0
 * and leaves out unchanged. diag and out must not overlap.
 * Interval counters are already saturated. Cumulative counters are written
 * as uint32. Readiness must be 0 or 1. uptime_s must be <= 4294967.
 */
size_t telemetry_encode_diag(const telemetry_diag_t *diag, uint8_t *out,
                             size_t capacity);

/*
 * Encodes a DIAG and then COBS-frames it, appending the trailing 00.
 * On success returns the full wire length (48). On failure returns 0 and
 * leaves out unchanged.
 */
size_t telemetry_encode_diag_wire(const telemetry_diag_t *diag, uint8_t *out,
                                  size_t capacity);

#endif
