#ifndef UART_H
#define UART_H

#include "status.h"
#include <stddef.h>
#include <stdint.h>

/*
 * Contract for all send functions:
 * - Precondition: uart_init() has been called, and SysTick is running
 *   with interrupts enabled. The wait helpers rely on it.
 * - Each wait for TXE or TC is limited to two SysTick ticks. If the
 *   flag is not set in time the function returns DRIVER_TIMEOUT.
 * - There are no retries after a failure. The caller decides whether
 *   to attempt the operation again.
 */

void uart_init(void);

/*
 * Writes one byte to USART_DR after TXE is set.
 * DRIVER_OK means the byte has been written to DR (it may still be
 * inside the transmitter). Does not wait for TC.
 */
status_t uart_send_byte(uint8_t byte);

/*
 * Sends len bytes from data, then waits for TC.
 * data may be NULL only when len == 0. In that case no bytes are sent
 * but the function still waits for TC (useful to flush a previous
 * transmission). Returns DRIVER_INVALID_ARG when data == NULL && len != 0.
 * DRIVER_OK means every byte was written and TC is set.
 */
status_t uart_send_buffer(const uint8_t *data, size_t len);

/*
 * Sends the NUL-terminated string, then waits for TC.
 * msg_cursor must not be NULL. Empty string ("") only waits for TC.
 * DRIVER_OK means every character was written and TC is set.
 */
status_t uart_send_message(const char *msg_cursor);

/*
 * Formats value as 8 uppercase hex digits and writes them to DR.
 * Does not wait for TC. DRIVER_OK means all eight characters were written.
 */
status_t uart_send_hex32(uint32_t value);

/*
 * Formats value as decimal digits (no leading zeros except for 0)
 * and writes them to DR. Does not wait for TC.
 * DRIVER_OK means all digits were written.
 */
status_t uart_send_uint32(uint32_t value);

/*
 * Formats a signed value (leading '-' for negatives) and writes the
 * characters to DR. Does not wait for TC.
 * DRIVER_OK means the sign and all digits were written.
 */
status_t uart_send_int32(int32_t value);

/*
 * Sends label (must not be NULL) via uart_send_message, then the
 * value as hex32. DRIVER_OK means both parts were accepted by the
 * hardware (TC is waited only for the label).
 */
status_t uart_send_value(const char *label, uint32_t value);

/*
 * Sends label (must not be NULL) via uart_send_message, then the
 * value as decimal. DRIVER_OK means both parts were accepted by the
 * hardware (TC is waited only for the label).
 */
status_t uart_send_decimal(const char *label, uint32_t value);

#endif
