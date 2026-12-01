#include "telemetry.h"
#include "crc16.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static bool is_known_status(uint8_t status) {
  return status <= TELEMETRY_STATUS_OTHER_ERROR;
}

static void write_u16_le(uint8_t *dst, uint16_t value) {
  dst[0] = (uint8_t)(value & 0xFFu);
  dst[1] = (uint8_t)((value >> 8) & 0xFFu);
}

static void write_u32_le(uint8_t *dst, uint32_t value) {
  dst[0] = (uint8_t)(value & 0xFFu);
  dst[1] = (uint8_t)((value >> 8) & 0xFFu);
  dst[2] = (uint8_t)((value >> 16) & 0xFFu);
  dst[3] = (uint8_t)((value >> 24) & 0xFFu);
}

static void write_u24_le(uint8_t *dst, uint32_t value) {
  dst[0] = (uint8_t)(value & 0xFFu);
  dst[1] = (uint8_t)((value >> 8) & 0xFFu);
  dst[2] = (uint8_t)((value >> 16) & 0xFFu);
}

size_t telemetry_encode_sample(const telemetry_sample_t *sample, uint8_t *out,
                               size_t capacity) {
  if (sample == NULL || out == NULL || capacity < TELEMETRY_SAMPLE_LEN) {
    return 0u;
  }

  if (!is_known_status(sample->mpu_status) ||
      !is_known_status(sample->bmp_status)) {
    return 0u;
  }

  if (sample->bmp_status == TELEMETRY_STATUS_VALID) {
    if (sample->raw_press > 0xFFFFFu || sample->raw_temp > 0xFFFFFu) {
      return 0u;
    }
    if (sample->temp_centi < -32768 || sample->temp_centi > 32767) {
      return 0u;
    }
  }

  if (sample->mpu_status == TELEMETRY_STATUS_VALID) {
    if (sample->mpu_temp_centi < -32768 || sample->mpu_temp_centi > 32767) {
      return 0u;
    }
  }

  uint8_t *p = out;

  *p++ = 0x01u;
  *p++ = 0x01u;

  write_u32_le(p, sample->seq);
  p += 4;

  write_u32_le(p, sample->mpu_time_ms);
  p += 4;

  write_u32_le(p, sample->bmp_time_ms);
  p += 4;

  *p++ = sample->mpu_status;

  if (sample->mpu_status == TELEMETRY_STATUS_VALID) {
    write_u16_le(p, (uint16_t)sample->accel_x);
    p += 2;
    write_u16_le(p, (uint16_t)sample->accel_y);
    p += 2;
    write_u16_le(p, (uint16_t)sample->accel_z);
    p += 2;
    write_u16_le(p, (uint16_t)sample->mpu_temp_centi);
    p += 2;
    write_u16_le(p, (uint16_t)sample->gyro_x);
    p += 2;
    write_u16_le(p, (uint16_t)sample->gyro_y);
    p += 2;
    write_u16_le(p, (uint16_t)sample->gyro_z);
    p += 2;
  } else {
    for (uint32_t i = 0u; i < 14u; i++) {
      *p++ = 0u;
    }
  }

  *p++ = sample->bmp_status;

  if (sample->bmp_status == TELEMETRY_STATUS_VALID) {
    write_u24_le(p, sample->raw_press);
    p += 3;
    write_u24_le(p, sample->raw_temp);
    p += 3;
    write_u16_le(p, (uint16_t)sample->temp_centi);
    p += 2;
    write_u32_le(p, sample->press_q24_8);
    p += 4;
  } else {
    for (uint32_t i = 0u; i < 12u; i++) {
      *p++ = 0u;
    }
  }

  uint16_t crc = crc16_ibm3740(out, 42u);
  write_u16_le(p, crc);

  return TELEMETRY_SAMPLE_LEN;
}

size_t telemetry_cobs_encode(const uint8_t *data, size_t len, uint8_t *out,
                             size_t capacity) {
  if (out == NULL || (data == NULL && len != 0u)) {
    return 0u;
  }

  if (len > TELEMETRY_COBS_MAX_INPUT) {
    return 0u;
  }

  size_t needed = len + 1u;
  if (capacity < needed) {
    return 0u;
  }

  uint8_t *dst = out;
  uint8_t *code_ptr = dst++;
  uint8_t code = 1u;

  for (size_t i = 0u; i < len; i++) {
    if (data[i] == 0u) {
      *code_ptr = code;
      code_ptr = dst++;
      code = 1u;
    } else {
      *dst++ = data[i];
      code++;
    }
  }

  *code_ptr = code;
  return (size_t)(dst - out);
}

size_t telemetry_encode_sample_wire(const telemetry_sample_t *sample,
                                    uint8_t *out, size_t capacity) {
  if (out == NULL || capacity < 46u) {
    return 0u;
  }

  uint8_t decoded[TELEMETRY_SAMPLE_LEN];
  size_t decoded_len = telemetry_encode_sample(sample, decoded, sizeof decoded);
  if (decoded_len != TELEMETRY_SAMPLE_LEN) {
    return 0u;
  }

  size_t encoded_len =
      telemetry_cobs_encode(decoded, decoded_len, out, capacity - 1u);
  if (encoded_len == 0u) {
    return 0u;
  }

  out[encoded_len] = 0x00u;
  return encoded_len + 1u;
}

size_t telemetry_encode_calib(const telemetry_calib_t *calib, uint8_t *out,
                              size_t capacity) {
  if (calib == NULL || out == NULL || capacity < TELEMETRY_CALIB_LEN) {
    return 0u;
  }

  uint8_t *p = out;

  *p++ = 0x03u;
  *p++ = 0x01u;

  write_u16_le(p, calib->dig_T1);
  p += 2;
  write_u16_le(p, (uint16_t)calib->dig_T2);
  p += 2;
  write_u16_le(p, (uint16_t)calib->dig_T3);
  p += 2;
  write_u16_le(p, calib->dig_P1);
  p += 2;
  write_u16_le(p, (uint16_t)calib->dig_P2);
  p += 2;
  write_u16_le(p, (uint16_t)calib->dig_P3);
  p += 2;
  write_u16_le(p, (uint16_t)calib->dig_P4);
  p += 2;
  write_u16_le(p, (uint16_t)calib->dig_P5);
  p += 2;
  write_u16_le(p, (uint16_t)calib->dig_P6);
  p += 2;
  write_u16_le(p, (uint16_t)calib->dig_P7);
  p += 2;
  write_u16_le(p, (uint16_t)calib->dig_P8);
  p += 2;
  write_u16_le(p, (uint16_t)calib->dig_P9);
  p += 2;

  uint16_t crc = crc16_ibm3740(out, 26u);
  write_u16_le(p, crc);

  return TELEMETRY_CALIB_LEN;
}

size_t telemetry_encode_calib_wire(const telemetry_calib_t *calib, uint8_t *out,
                                   size_t capacity) {
  if (out == NULL || capacity < TELEMETRY_CALIB_WIRE_LEN) {
    return 0u;
  }

  uint8_t decoded[TELEMETRY_CALIB_LEN];
  size_t decoded_len = telemetry_encode_calib(calib, decoded, sizeof decoded);
  if (decoded_len != TELEMETRY_CALIB_LEN) {
    return 0u;
  }

  size_t encoded_len =
      telemetry_cobs_encode(decoded, decoded_len, out, capacity - 1u);
  if (encoded_len == 0u) {
    return 0u;
  }

  out[encoded_len] = 0x00u;
  return encoded_len + 1u;
}

size_t telemetry_encode_diag(const telemetry_diag_t *diag, uint8_t *out,
                             size_t capacity) {
  if (diag == NULL || out == NULL || capacity < TELEMETRY_DIAG_LEN) {
    return 0u;
  }

  if (diag->mpu_ready > 1u || diag->bmp_ready > 1u) {
    return 0u;
  }

  if (diag->uptime_s > TELEMETRY_UPTIME_S_MAX) {
    return 0u;
  }

  out[0] = 0x02u;
  out[1] = 0x01u;
  write_u32_le(&out[2], diag->uptime_s);
  write_u32_le(&out[6], diag->recover);
  write_u32_le(&out[10], diag->bus_clear);
  out[14] = diag->mpu_ready;
  write_u16_le(&out[15], diag->mpu_ok);
  write_u16_le(&out[17], diag->mpu_nack);
  write_u16_le(&out[19], diag->mpu_timeout);
  write_u16_le(&out[21], diag->mpu_bus);
  write_u16_le(&out[23], diag->mpu_other);
  write_u16_le(&out[25], diag->mpu_comp_error);
  out[27] = diag->bmp_ready;
  write_u16_le(&out[28], diag->bmp_ok);
  write_u16_le(&out[30], diag->bmp_nack);
  write_u16_le(&out[32], diag->bmp_timeout);
  write_u16_le(&out[34], diag->bmp_bus);
  write_u16_le(&out[36], diag->bmp_other);
  write_u16_le(&out[38], diag->bmp_comp_error);
  write_u32_le(&out[40], diag->last_sample_seq);

  uint16_t crc = crc16_ibm3740(out, 44u);
  write_u16_le(&out[44], crc);

  return TELEMETRY_DIAG_LEN;
}

size_t telemetry_encode_diag_wire(const telemetry_diag_t *diag, uint8_t *out,
                                  size_t capacity) {
  if (out == NULL || capacity < TELEMETRY_DIAG_WIRE_LEN) {
    return 0u;
  }

  uint8_t decoded[TELEMETRY_DIAG_LEN];
  size_t decoded_len = telemetry_encode_diag(diag, decoded, sizeof decoded);
  if (decoded_len != TELEMETRY_DIAG_LEN) {
    return 0u;
  }

  size_t encoded_len =
      telemetry_cobs_encode(decoded, decoded_len, out, capacity - 1u);
  if (encoded_len == 0u) {
    return 0u;
  }

  out[encoded_len] = 0x00u;
  return encoded_len + 1u;
}
