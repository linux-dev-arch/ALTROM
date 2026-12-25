/*
 * irq_test.c - hardware test for irq.c: a timer interrupt counting ticks.
 *
 *   make NAME=irq_test
 *
 * Every timer interrupt toggles the keypad backlight, so a working interrupt shows up as a
 * blink: TICK_HZ = 2 interrupts a second gives one slow blink per second.  (At 100 Hz the
 * light would just look half bright, so keep TICK_HZ low to watch it.)
 *
 * Screen: top number = timer interrupts so far, second = interrupts in the last second
 * (should equal TICK_HZ; if it is off, the timer period constant needs a tweak).
 * Press 5 to run an undefined instruction on purpose: the screen turns red and shows the CPU
 * mode (0x1B = undefined), the address after the instruction, and the saved status register.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "defines.h"
#include "watchdog.c"
#include "divmod.c"
#include "init_hw.c"
#define TIMER_MILLIS 1
#include "gpt.c"
#include "usb_driver.c"
#include "helpers.c"
#include "lcd.c"
#include "fb.c"
#include "sd.c"
#include "irq.c"

#define TICK_HZ 2                    /* timer interrupts per second */

static volatile uint32_t isr_count;
static volatile uint32_t kp_on;

static void gpt1_isr(void)
{
	(void)GPT_STA;                   /* reading the status register clears the timeout flag */
	isr_count++;
	kp_on ^= 1;
	KP_BL_set(kp_on ? KP_BL_ON : KP_BL_OFF);      /* visible proof the interrupt ran */
}

static void show_fault(uint32_t mode, uint32_t lr, uint32_t spsr)
{
	fb_clear(COL_RED);
	sd_hex(10, 10, mode, 8, COL_WHITE);
	sd_hex(10, 40, lr, 8, COL_WHITE);
	sd_hex(10, 70, spsr, 8, COL_WHITE);
	fb_flush();
}

void entry_main(void)
{
	uint32_t last_ms, last_cnt = 0, now, c;

	init();
	watchdog_disable();
	timer_init();
	lcd_init();
	backlight(4);                    /* without this the screen stays dark */
	fb_clear(COL_BLACK);
	fb_flush();

	isr_count = 0;                   /* .bss is not zeroed: set every static you rely on */
	kp_on = 0;
	irq_init();
	irq_fault_hook = show_fault;

	GPT1_CON = 0;
	GPT1_PS = 0;                     /* 16384 ticks per second */
	GPT1_DAT = 16384 / TICK_HZ;      /* interrupts per second = TICK_HZ */
	irq_attach(IRQ_GPT, gpt1_isr, 0);
	GPT1_CON = GPT_REPEAT | GPT_EN;
	irq_enable();

	last_ms = millis();
	for (;;) {
		watchdog_feed();
		now = millis();
		if (now - last_ms >= 1000) {
			last_ms = now;
			c = isr_count;
			fb_clear(COL_BLACK);
			sd_hex(10, 10, c, 8, COL_WHITE);
			sd_hex(10, 40, c - last_cnt, 8, COL_GREEN);
			fb_flush();
			last_cnt = c;
		}
		if (!KP_5)
			__asm__ volatile(".hword 0xDEFF");     /* undefined instruction on purpose */
	}
}
