#ifndef SYSTICK_H
#define SYSTICK_H

#include <stdint.h>

void systick_init(void);
uint32_t systick_get_ms(void);
uint32_t systick_elapsed_ms(uint32_t now_ms, uint32_t start_ms);

/*
 * Busy-wait for duration_ms ticks. Requires a running SysTick with
 * interrupts enabled; otherwise a positive duration never returns.
 * Valid range is 1..UINT32_MAX-1. Zero and UINT32_MAX return immediately:
 * elapsed <= UINT32_MAX is always true, so that argument would never return.
 * A positive duration ends after duration_ms + 1 ticks. The extra tick keeps
 * the wait from being shortened by the SysTick phase at the call.
 */
void systick_delay_ms(uint32_t duration_ms);

void SysTick_Handler(void);

#endif
