#include "crc16.h"

uint16_t crc16_ibm3740(const uint8_t *data, size_t len) {
  uint16_t crc = 0xFFFFu;

  for (size_t i = 0u; i < len; i++) {
    crc ^= (uint16_t)data[i] << 8;

    for (uint32_t bit = 0u; bit < 8u; bit++) {
      uint16_t msb = crc & 0x8000u;
      crc = (uint16_t)(crc << 1);

      if (msb != 0u) {
        crc ^= 0x1021u;
      }
    }
  }

  return crc;
}
