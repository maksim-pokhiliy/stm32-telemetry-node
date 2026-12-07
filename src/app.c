#include "bmp280.h"
#include "conversions.h"
#include "i2c.h"
#include "mpu6050.h"
#include "selftest.h"
#include "status.h"
#include "stm32f411_regs.h"
#include "systick.h"
#include "telemetry.h"
#include "uart.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LED_BREATH_STEP_MS 100u
#define LED_DUTY_STEP_PERCENT 5u
#define LED_PWM_PSC 15u
#define LED_PWM_ARR 999u
#define LED_PWM_PERIOD_TICKS (LED_PWM_ARR + 1u)
#define LED_PWM_FULL_PERCENT 100u
#define UART_REPORT_DELAY_MS 1000u
#define DIAG_PERIOD_MS 1000u

#define MPU_SAMPLE_PERIOD_MS 100u
#define BMP_SAMPLE_PERIOD_MS 100u
#define SENSOR_REINIT_PERIOD_MS 1000u
#define MPU_SAMPLE_VALUE_COUNT 7u

typedef struct {
  uint32_t ok;
  uint32_t nack;
  uint32_t timeout;
  uint32_t bus;
  uint32_t other;
  uint32_t comp_error;
} sensor_stats_t;

static int16_t led_duty_percent;
static int8_t led_duty_dir;

static mpu6050_sample_t mpu_sample;
static bmp280_sample_t bmp_sample;
static sensor_stats_t mpu_stats;
static sensor_stats_t bmp_stats;
static bool mpu_is_ready;
static bool bmp_is_ready;
static uint32_t mpu_fail_ms;
static uint32_t bmp_fail_ms;
static uint32_t next_seq;
static bool sample_formed;
static bool need_boundary = true;
static bool calib_pending;
static bool normal_mode;

static void uptime_report(uint32_t now_ms);
static void mpu_print_sample(const mpu6050_sample_t *sample);
static bool mpu_stream_step(void);
static void mpu_print_temp_centi(int16_t raw);
static void user_button_init(void);
static void bmp_stream_step(void);
static bool user_button_is_pressed(void);
static void sensor_stats_classify(sensor_stats_t *stats, status_t status);
static void sensor_mark_failed(bool *ready, uint32_t *fail_ms);
static void bmp_mark_failed(void);
static void try_recover_sensors(void);
static void sensor_stats_reset(sensor_stats_t *stats);

static void sensor_stats_print(const char *name, const sensor_stats_t *stats,
                               bool is_ready);

static uint8_t status_to_telemetry(status_t status);
static status_t send_frame_with_boundary(const uint8_t *frame, size_t len);
static void try_send_calib(void);
static void collect_and_send_sample(void);
static uint16_t diag_saturate(uint32_t value);
static void try_send_diag(void);
static void led_pwm_init(void);
static void led_set_duty_percent(uint8_t percent);

static void mpu_print_sample(const mpu6050_sample_t *sample) {
  const int16_t values[MPU_SAMPLE_VALUE_COUNT] = {
      sample->accel_x, sample->accel_y, sample->accel_z, sample->temp,
      sample->gyro_x,  sample->gyro_y,  sample->gyro_z,
  };

  for (uint32_t i = 0u; i < MPU_SAMPLE_VALUE_COUNT; i++) {
    if (i > 0u) {
      uart_send_byte(' ');
    }

    uart_send_int32(values[i]);
  }

  uart_send_message("\r\n");
}

static void sensor_stats_classify(sensor_stats_t *stats, status_t status) {
  if (status == DRIVER_NO_ACK_ADDR || status == DRIVER_NO_ACK_DATA) {
    stats->nack++;
  } else if (status == DRIVER_TIMEOUT) {
    stats->timeout++;
  } else if (status == DRIVER_BUS_ERROR) {
    stats->bus++;
  } else if (status == DRIVER_INVALID_DATA) {
    stats->comp_error++;
  } else {
    stats->other++;
  }
}

static void sensor_mark_failed(bool *ready, uint32_t *fail_ms) {
  *ready = false;
  *fail_ms = systick_get_ms();
}

static void bmp_mark_failed(void) {
  sensor_mark_failed(&bmp_is_ready, &bmp_fail_ms);
  calib_pending = false;
}

static void sensor_stats_reset(sensor_stats_t *stats) {
  stats->ok = 0u;
  stats->nack = 0u;
  stats->timeout = 0u;
  stats->bus = 0u;
  stats->other = 0u;
  stats->comp_error = 0u;
}

static void sensor_stats_print(const char *name, const sensor_stats_t *stats,
                               bool is_ready) {
  uart_send_message(name);
  uart_send_decimal(": ok=", stats->ok);
  uart_send_decimal(" nack=", stats->nack);
  uart_send_decimal(" timeout=", stats->timeout);
  uart_send_decimal(" bus=", stats->bus);
  uart_send_decimal(" other=", stats->other);

  uart_send_decimal(" comp_error=", stats->comp_error);

  if (!is_ready) {
    uart_send_message(" not_ready");
  }

  uart_send_message("\r\n");
}

static bool mpu_stream_step(void) {
  status_t status = mpu6050_read_sample(&mpu_sample);

  if (status == DRIVER_OK) {
    mpu_stats.ok++;

    mpu_print_sample(&mpu_sample);
    mpu_print_temp_centi(mpu_sample.temp);

    return true;
  }

  sensor_stats_classify(&mpu_stats, status);
  sensor_mark_failed(&mpu_is_ready, &mpu_fail_ms);

  uart_send_value("mpu read: status=0x", (uint32_t)status);
  uart_send_message("\r\n");

  return false;
}

static void mpu_print_temp_centi(int16_t raw) {
  uart_send_message("temp_centi=");
  uart_send_int32(mpu_temp_raw_to_centi(raw));
  uart_send_message("\r\n");
}

static void uptime_report(uint32_t now_ms) {
  uart_send_decimal("uptime_s=", now_ms / 1000u);
  uart_send_decimal(" recover=", i2c_get_recover_count());
  uart_send_decimal(" bus_clear=", i2c_get_bus_clear_count());
  uart_send_message("\r\n");

  sensor_stats_print("mpu", &mpu_stats, mpu_is_ready);
  sensor_stats_print("bmp", &bmp_stats, bmp_is_ready);

  if (mpu_is_ready && mpu_stats.ok > 0u) {
    uart_send_message("  last mpu: ");
    mpu_print_sample(&mpu_sample);
  }

  if (bmp_is_ready && bmp_stats.ok > 0u) {
    uart_send_message("  last bmp: temp_centi=");
    uart_send_int32(bmp_sample.temp_centi);
    uart_send_decimal(" press_pa=", bmp_sample.press_q24_8 >> 8);
    uart_send_message("\r\n");
  }

  sensor_stats_reset(&mpu_stats);
  sensor_stats_reset(&bmp_stats);
}

static void led_pwm_init(void) {
  volatile uint32_t *const rcc_ahb1enr = (volatile uint32_t *)RCC_AHB1ENR_ADDR;
  volatile uint32_t *const rcc_apb1enr = (volatile uint32_t *)RCC_APB1ENR_ADDR;

  volatile uint32_t *const tim2_cr1 = (volatile uint32_t *)TIM2_CR1_ADDR;
  volatile uint32_t *const tim2_ccer = (volatile uint32_t *)TIM2_CCER_ADDR;
  volatile uint32_t *const tim2_psc = (volatile uint32_t *)TIM2_PSC_ADDR;
  volatile uint32_t *const tim2_arr = (volatile uint32_t *)TIM2_ARR_ADDR;
  volatile uint32_t *const tim2_ccmr1 = (volatile uint32_t *)TIM2_CCMR1_ADDR;
  volatile uint32_t *const tim2_ccr1 = (volatile uint32_t *)TIM2_CCR1_ADDR;
  volatile uint32_t *const tim2_egr = (volatile uint32_t *)TIM2_EGR_ADDR;

  volatile uint32_t *const gpioa_moder = (volatile uint32_t *)GPIOA_MODER_ADDR;
  volatile uint32_t *const gpioa_afrl = (volatile uint32_t *)GPIOA_AFRL_ADDR;

  volatile uint32_t *const gpioa_otyper =
      (volatile uint32_t *)GPIOA_OTYPER_ADDR;

  volatile uint32_t *const gpioa_ospeedr =
      (volatile uint32_t *)GPIOA_OSPEEDR_ADDR;

  volatile uint32_t *const gpioa_pupdr = (volatile uint32_t *)GPIOA_PUPDR_ADDR;

  *rcc_ahb1enr |= RCC_AHB1ENR_GPIOAEN_MASK;
  (void)*rcc_ahb1enr;

  *rcc_apb1enr |= RCC_APB1ENR_TIM2EN_MASK;
  (void)*rcc_apb1enr;

  *tim2_cr1 = 0;
  *tim2_ccer = 0;

  *tim2_psc = LED_PWM_PSC;
  *tim2_arr = LED_PWM_ARR;
  *tim2_cr1 |= TIM2_CR1_ARPE_MASK;

  *tim2_ccmr1 &= ~TIM2_CCMR1_CC1S_MASK;

  *tim2_ccmr1 = (*tim2_ccmr1 & ~TIM2_CCMR1_OC1M_MASK) | TIM2_CCMR1_OC1M_PWM1 |
                TIM2_CCMR1_OC1PE_MASK;

  *tim2_ccr1 = 0;

  *tim2_egr = TIM2_EGR_UG_MASK;

  *gpioa_moder = (*gpioa_moder & ~GPIOA_MODER_PA5_MASK) | GPIOA_MODER_PA5_AF;
  *gpioa_otyper &= ~GPIOA_OTYPER_PA5_MASK;
  *gpioa_ospeedr &= ~GPIOA_OSPEEDR_PA5_MASK;
  *gpioa_pupdr &= ~GPIOA_PUPDR_PA5_MASK;
  *gpioa_afrl = (*gpioa_afrl & ~GPIOA_AFRL_PA5_MASK) | GPIOA_AFRL_PA5_AF1;

  *tim2_ccer |= TIM2_CCER_CC1E_MASK;
  *tim2_cr1 |= TIM2_CR1_CEN_MASK;
}

static void led_set_duty_percent(uint8_t percent) {
  volatile uint32_t *const tim2_ccr1 = (volatile uint32_t *)TIM2_CCR1_ADDR;

  *tim2_ccr1 = percent * LED_PWM_PERIOD_TICKS / LED_PWM_FULL_PERCENT;
}

static void user_button_init(void) {
  volatile uint32_t *const rcc_ahb1enr = (volatile uint32_t *)RCC_AHB1ENR_ADDR;
  volatile uint32_t *const gpioc_moder = (volatile uint32_t *)GPIOC_MODER_ADDR;
  volatile uint32_t *const gpioc_pupdr = (volatile uint32_t *)GPIOC_PUPDR_ADDR;

  *rcc_ahb1enr |= RCC_AHB1ENR_GPIOCEN_MASK;
  (void)*rcc_ahb1enr;

  *gpioc_moder =
      (*gpioc_moder & ~GPIOC_MODER_PC13_MASK) | GPIOC_MODER_PC13_INPUT;

  *gpioc_pupdr =
      (*gpioc_pupdr & ~GPIOC_PUPDR_PC13_MASK) | GPIOC_PUPDR_PC13_NOPULL;
}

static void bmp_stream_step(void) {
  bmp280_raw_sample_t raw;

  status_t status = bmp280_read_raw(&raw);

  if (status != DRIVER_OK) {
    sensor_stats_classify(&bmp_stats, status);
    bmp_mark_failed();

    uart_send_value("bmp read: status=0x", (uint32_t)status);
    uart_send_message("\r\n");
    return;
  }

  const bmp280_calib_t *calib = bmp280_get_calibration();

  if (calib == NULL) {
    bmp_stats.comp_error++;
    uart_send_message("bmp compensate: no calib\r\n");
    return;
  }

  status = bmp280_compensate(&raw, calib, &bmp_sample);

  if (status != DRIVER_OK) {
    bmp_stats.comp_error++;
    uart_send_value("bmp compensate: status=0x", (uint32_t)status);
    uart_send_message("\r\n");
    return;
  }

  bmp_stats.ok++;

  uart_send_decimal("bmp raw_press=", raw.raw_press);
  uart_send_decimal(" raw_temp=", raw.raw_temp);
  uart_send_message(" temp_centi=");
  uart_send_int32(bmp_sample.temp_centi);
  uart_send_decimal(" press_q24_8=", bmp_sample.press_q24_8);
  uart_send_decimal(" press_pa=", bmp_sample.press_q24_8 >> 8);
  uart_send_message("\r\n");
}

static uint8_t status_to_telemetry(status_t status) {
  switch (status) {
  case DRIVER_OK:
    return TELEMETRY_STATUS_VALID;
  case DRIVER_NO_ACK_ADDR:
    return TELEMETRY_STATUS_NACK_ADDR;
  case DRIVER_NO_ACK_DATA:
    return TELEMETRY_STATUS_NACK_DATA;
  case DRIVER_TIMEOUT:
    return TELEMETRY_STATUS_TIMEOUT;
  case DRIVER_BUS_ERROR:
    return TELEMETRY_STATUS_BUS_ERROR;
  case DRIVER_INVALID_DATA:
    return TELEMETRY_STATUS_INVALID_DATA;
  case DRIVER_INVALID_ARG:
  case DRIVER_WRONG_ID:
    return TELEMETRY_STATUS_OTHER_ERROR;
  }

  return TELEMETRY_STATUS_OTHER_ERROR;
}

static status_t send_frame_with_boundary(const uint8_t *frame, size_t len) {
  if (need_boundary) {
    uint8_t delim = 0x00u;
    status_t st = uart_send_buffer(&delim, 1u);
    if (st != DRIVER_OK) {
      return st;
    }
    need_boundary = false;
  }

  status_t st = uart_send_buffer(frame, len);
  if (st != DRIVER_OK) {
    need_boundary = true;
  }
  return st;
}

static void try_send_calib(void) {
  if (!calib_pending || !bmp_is_ready) {
    return;
  }

  const bmp280_calib_t *src = bmp280_get_calibration();
  if (src == NULL) {
    calib_pending = false;
    return;
  }

  telemetry_calib_t calib = {
      .dig_T1 = src->dig_T1,
      .dig_T2 = src->dig_T2,
      .dig_T3 = src->dig_T3,
      .dig_P1 = src->dig_P1,
      .dig_P2 = src->dig_P2,
      .dig_P3 = src->dig_P3,
      .dig_P4 = src->dig_P4,
      .dig_P5 = src->dig_P5,
      .dig_P6 = src->dig_P6,
      .dig_P7 = src->dig_P7,
      .dig_P8 = src->dig_P8,
      .dig_P9 = src->dig_P9,
  };

  uint8_t wire[64];
  size_t len = telemetry_encode_calib_wire(&calib, wire, sizeof wire);
  if (len == 0u) {
    calib_pending = false;
    return;
  }

  if (need_boundary) {
    uint8_t delim = 0x00u;
    status_t st = uart_send_buffer(&delim, 1u);
    if (st != DRIVER_OK) {
      return;
    }
    need_boundary = false;
  }

  status_t st = uart_send_buffer(wire, len);
  calib_pending = false;
  if (st != DRIVER_OK) {
    need_boundary = true;
  }
}

static void zero_mpu_fields(telemetry_sample_t *s) {
  s->accel_x = 0;
  s->accel_y = 0;
  s->accel_z = 0;
  s->mpu_temp_centi = 0;
  s->gyro_x = 0;
  s->gyro_y = 0;
  s->gyro_z = 0;
}

static void zero_bmp_fields(telemetry_sample_t *s) {
  s->raw_press = 0u;
  s->raw_temp = 0u;
  s->temp_centi = 0;
  s->press_q24_8 = 0u;
}

static void zero_sample(telemetry_sample_t *s) {
  uint8_t *p = (uint8_t *)s;
  for (size_t i = 0u; i < sizeof *s; i++) {
    p[i] = 0u;
  }
}

static void collect_and_send_sample(void) {
  telemetry_sample_t sample;
  zero_sample(&sample);
  sample.seq = next_seq;
  next_seq++;

  if (!mpu_is_ready) {
    sample.mpu_status = TELEMETRY_STATUS_NOT_READY;
    sample.mpu_time_ms = systick_get_ms();
    zero_mpu_fields(&sample);
  } else {
    mpu6050_sample_t raw;
    status_t st = mpu6050_read_sample(&raw);
    sample.mpu_time_ms = systick_get_ms();

    if (st != DRIVER_OK) {
      sample.mpu_status = status_to_telemetry(st);
      sensor_stats_classify(&mpu_stats, st);
      zero_mpu_fields(&sample);
      sensor_mark_failed(&mpu_is_ready, &mpu_fail_ms);
    } else {
      int32_t temp_centi = mpu_temp_raw_to_centi(raw.temp);
      if (temp_centi < -32768 || temp_centi > 32767) {
        sample.mpu_status = TELEMETRY_STATUS_INVALID_DATA;
        mpu_stats.comp_error++;
        zero_mpu_fields(&sample);
      } else {
        sample.mpu_status = TELEMETRY_STATUS_VALID;
        sample.accel_x = raw.accel_x;
        sample.accel_y = raw.accel_y;
        sample.accel_z = raw.accel_z;
        sample.mpu_temp_centi = temp_centi;
        sample.gyro_x = raw.gyro_x;
        sample.gyro_y = raw.gyro_y;
        sample.gyro_z = raw.gyro_z;
        mpu_stats.ok++;
      }
    }
  }

  if (!bmp_is_ready) {
    sample.bmp_status = TELEMETRY_STATUS_NOT_READY;
    sample.bmp_time_ms = systick_get_ms();
    zero_bmp_fields(&sample);
  } else {
    bmp280_raw_sample_t raw;
    status_t st = bmp280_read_raw(&raw);
    sample.bmp_time_ms = systick_get_ms();

    if (st != DRIVER_OK) {
      sample.bmp_status = status_to_telemetry(st);
      sensor_stats_classify(&bmp_stats, st);
      zero_bmp_fields(&sample);
      bmp_mark_failed();
    } else {
      const bmp280_calib_t *calib = bmp280_get_calibration();
      bmp280_sample_t compensated;
      status_t cst = DRIVER_INVALID_ARG;
      if (calib != NULL) {
        cst = bmp280_compensate(&raw, calib, &compensated);
      }

      if (cst != DRIVER_OK) {
        sample.bmp_status = TELEMETRY_STATUS_INVALID_DATA;
        bmp_stats.comp_error++;
        zero_bmp_fields(&sample);
      } else if (raw.raw_press > 0xFFFFFu || raw.raw_temp > 0xFFFFFu ||
                 compensated.temp_centi < -32768 ||
                 compensated.temp_centi > 32767) {
        sample.bmp_status = TELEMETRY_STATUS_INVALID_DATA;
        bmp_stats.comp_error++;
        zero_bmp_fields(&sample);
      } else {
        sample.bmp_status = TELEMETRY_STATUS_VALID;
        sample.raw_press = raw.raw_press;
        sample.raw_temp = raw.raw_temp;
        sample.temp_centi = compensated.temp_centi;
        sample.press_q24_8 = compensated.press_q24_8;
        bmp_stats.ok++;
      }
    }
  }

  sample_formed = true;

  if (calib_pending) {
    return;
  }

  uint8_t wire[64];
  size_t len = telemetry_encode_sample_wire(&sample, wire, sizeof wire);
  if (len == 0u) {
    return;
  }

  (void)send_frame_with_boundary(wire, len);
}

static uint16_t diag_saturate(uint32_t value) {
  if (value > 65535u) {
    return 65535u;
  }

  return (uint16_t)value;
}

static void try_send_diag(void) {
  if (!sample_formed) {
    return;
  }

  telemetry_diag_t diag;
  diag.uptime_s = systick_get_ms() / 1000u;
  diag.recover = i2c_get_recover_count();
  diag.bus_clear = i2c_get_bus_clear_count();
  diag.mpu_ready = mpu_is_ready ? 1u : 0u;
  diag.mpu_ok = diag_saturate(mpu_stats.ok);
  diag.mpu_nack = diag_saturate(mpu_stats.nack);
  diag.mpu_timeout = diag_saturate(mpu_stats.timeout);
  diag.mpu_bus = diag_saturate(mpu_stats.bus);
  diag.mpu_other = diag_saturate(mpu_stats.other);
  diag.mpu_comp_error = diag_saturate(mpu_stats.comp_error);
  diag.bmp_ready = bmp_is_ready ? 1u : 0u;
  diag.bmp_ok = diag_saturate(bmp_stats.ok);
  diag.bmp_nack = diag_saturate(bmp_stats.nack);
  diag.bmp_timeout = diag_saturate(bmp_stats.timeout);
  diag.bmp_bus = diag_saturate(bmp_stats.bus);
  diag.bmp_other = diag_saturate(bmp_stats.other);
  diag.bmp_comp_error = diag_saturate(bmp_stats.comp_error);
  diag.last_sample_seq = next_seq - 1u;

  sensor_stats_reset(&mpu_stats);
  sensor_stats_reset(&bmp_stats);

  uint8_t wire[64];
  size_t len = telemetry_encode_diag_wire(&diag, wire, sizeof wire);
  if (len == 0u) {
    return;
  }

  (void)send_frame_with_boundary(wire, len);
}

static bool user_button_is_pressed(void) {
  volatile uint32_t *const gpioc_idr = (volatile uint32_t *)GPIOC_IDR_ADDR;

  return (*gpioc_idr & GPIOC_IDR_PC13_MASK) == 0u;
}

static void try_recover_sensors(void) {
  uint32_t now_ms = systick_get_ms();

  if (!mpu_is_ready &&
      systick_elapsed_ms(now_ms, mpu_fail_ms) >= SENSOR_REINIT_PERIOD_MS) {
    status_t st = mpu6050_init();
    if (st == DRIVER_OK) {
      mpu_is_ready = true;
    } else {
      mpu_fail_ms = systick_get_ms();
    }
  }

  now_ms = systick_get_ms();

  if (!bmp_is_ready &&
      systick_elapsed_ms(now_ms, bmp_fail_ms) >= SENSOR_REINIT_PERIOD_MS) {
    status_t st = bmp280_init();
    if (st == DRIVER_OK) {
      bmp_is_ready = true;
      if (normal_mode) {
        calib_pending = true;
      }
    } else {
      bmp_fail_ms = systick_get_ms();
    }
  }
}

int main(void) {
  led_pwm_init();

  led_duty_percent = 0;
  led_duty_dir = +1;

  systick_init();

  uart_init();
  user_button_init();

  bool selftest_requested = user_button_is_pressed();
  normal_mode = !selftest_requested;

  if (selftest_requested) {
    uart_send_message("boot mode: SELFTEST\r\n");
  } else {
    uart_send_message("boot mode: NORMAL\r\n");
  }

  status_t i2c_init_result = i2c_init();

  if (i2c_init_result == DRIVER_OK) {
    if (selftest_requested) {
      uart_send_message("i2c_init: OK\r\n");
      selftest_run();
    }

    status_t mpu_init_result = mpu6050_init();
    if (selftest_requested) {
      uart_send_value("mpu6050_init: status=0x", (uint32_t)mpu_init_result);
      uart_send_message("\r\n");
    }
    if (mpu_init_result == DRIVER_OK) {
      mpu_is_ready = true;
    } else {
      sensor_mark_failed(&mpu_is_ready, &mpu_fail_ms);
    }

    status_t bmp_init_result = bmp280_init();
    if (selftest_requested) {
      uart_send_value("bmp280_init: status=0x", (uint32_t)bmp_init_result);
      uart_send_message("\r\n");
    }
    if (bmp_init_result == DRIVER_OK) {
      bmp_is_ready = true;
      if (normal_mode) {
        calib_pending = true;
      }
    } else {
      bmp_mark_failed();
    }
  } else {
    sensor_mark_failed(&mpu_is_ready, &mpu_fail_ms);
    bmp_mark_failed();
    if (selftest_requested) {
      uart_send_message("i2c_init: FAIL\r\n");
    }
  }

  bool first_sample_reported = false;
  uint32_t last_led_update_ms = systick_get_ms();
  uint32_t last_sample_ms = systick_get_ms();
  uint32_t last_bmp_sample_ms = systick_get_ms();
  uint32_t last_uptime_report_ms = systick_get_ms();
  uint32_t last_diag_ms = systick_get_ms();

  while (1) {
    uint32_t now_ms = systick_get_ms();

    if (systick_elapsed_ms(now_ms, last_led_update_ms) >= LED_BREATH_STEP_MS) {
      last_led_update_ms = now_ms;
      int16_t step = (int16_t)led_duty_dir * (int16_t)LED_DUTY_STEP_PERCENT;
      led_duty_percent += step;

      if (led_duty_percent >= 100) {
        led_duty_percent = 100;
        led_duty_dir = -1;
      } else if (led_duty_percent <= 0) {
        led_duty_percent = 0;
        led_duty_dir = +1;
      }

      led_set_duty_percent((uint8_t)led_duty_percent);
    }

    try_recover_sensors();
    now_ms = systick_get_ms();

    if (normal_mode) {
      if (systick_elapsed_ms(now_ms, last_sample_ms) >= MPU_SAMPLE_PERIOD_MS) {
        last_sample_ms = now_ms;
        if (calib_pending) {
          try_send_calib();
        }
        collect_and_send_sample();
      }

      now_ms = systick_get_ms();

      if (systick_elapsed_ms(now_ms, last_diag_ms) >= DIAG_PERIOD_MS) {
        last_diag_ms = now_ms;
        try_send_diag();
      }
    } else {
      if (mpu_is_ready && (systick_elapsed_ms(now_ms, last_sample_ms) >=
                           MPU_SAMPLE_PERIOD_MS)) {
        last_sample_ms = now_ms;

        if (mpu_stream_step() && !first_sample_reported) {
          uart_send_decimal("boot_first_sample_ms=", systick_get_ms());
          uart_send_message("\r\n");

          first_sample_reported = true;
        }
      }

      now_ms = systick_get_ms();

      if (bmp_is_ready && (systick_elapsed_ms(now_ms, last_bmp_sample_ms) >=
                           BMP_SAMPLE_PERIOD_MS)) {
        last_bmp_sample_ms = now_ms;
        bmp_stream_step();
      }

      now_ms = systick_get_ms();

      if (systick_elapsed_ms(now_ms, last_uptime_report_ms) >=
          UART_REPORT_DELAY_MS) {
        last_uptime_report_ms = now_ms;
        uptime_report(now_ms);
      }
    }
  }
}
