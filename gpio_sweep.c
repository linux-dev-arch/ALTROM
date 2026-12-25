/*
 * gpio_sweep.c - find out what each GPIO pin does: steps through every pin and every function
 * ("mode") the chip offers for it, toggling the pin high and low in each, while you watch the phone
 * (LEDs, vibrator, flash light, speaker clicks, a scope or multimeter) and the screen / USB log.
 *
 *   make NAME=gpio_sweep run
 *
 * Per pin: remember its mode / direction / level, then for each defined mode m: switch to m, make
 * it an output, drive LOW, HIGH, LOW, HIGH (HOLD_MS each), log "GPIO n mode m NAME" to the screen and the USB
 * serial port, and finally put the pin back exactly as it was.  Only one pin is touched at a time.
 *
 * Keys:  OK = pause / resume    RIGHT = skip to the next pin    LEFT = stop
 *
 * Never touched (see SKIP below): the keypad matrix GPIO12..21 (as asked), the display GPIO45..49 (the
 * screen would die), GPIO51 (RESETB, the chip's reset pin) and GPIO52/53 (input-only analog pins).
 * Read before running: this drives pins that other chips on the board may also be driving.  Pins that
 * deserve respect: SIM1/SIM2 GPIO37..42 (take the SIM card out), the BPI_BUS pins 5..7 and 22..24
 * (they switch the radio front end; harmless with the modem idle), SCL/SDA 8/9/43/44 (I2C chips can be
 * left holding the bus).  They are included by default; add them to SKIP_EXTRA to leave them alone.
 * Pin names come from the DZ09 project's table for the MT6261.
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
#include "fonts.c"
#include "font.h"

#define HOLD_MS     400                  /* time at each level */
#define GPIO_FIRST  0
#define GPIO_LAST   55

/* pins that are never touched: bit n of LO = GPIO n (0..31), bit n of HI = GPIO 32+n */
#define BIT_LO(p) (1u << (p))
#define BIT_HI(p) (1u << ((p) - 32))
#define SKIP_LO   (0x003FF000u)                              /* 12..21  keypad (KCOL4..0, KROW4..0) */
#define SKIP_HI   (BIT_HI(45) | BIT_HI(46) | BIT_HI(47) | BIT_HI(48) | BIT_HI(49) /* display */ \
                 | BIT_HI(51)                                /* RESETB */ \
                 | BIT_HI(52) | BIT_HI(53))                  /* input-only analog pins */
#define SKIP_EXTRA_LO 0u                                     /* e.g. BIT_LO(22)|BIT_LO(23)|BIT_LO(24) */
#define SKIP_EXTRA_HI 0u                                     /* e.g. BIT_HI(37)|...|BIT_HI(42) for the SIM pins */

#define GPIO_BASE 0xA0020000u
#define GREG(off) (*(volatile uint32_t *)(GPIO_BASE + (off)))

struct pf { uint8_t mode; const char *name; };

/* function name of every defined mode of every pin (DZ09, MT6261) */
static const struct pf f0[] = {{0,"IO"},{1,"EINT0"},{2,"XP"},{3,"U3RXD"},{4,"CMCSD2"},{5,"CMCSK"},{6,"EDIDO"},{7,"JTDI"},{8,"BTJTDI"},{9,"FMJTDI"},{255, 0}};
static const struct pf f1[] = {{0,"IO"},{1,"EINT1"},{2,"XM"},{3,"U3TXD"},{4,"U1CTS"},{5,"CMMCLK"},{6,"EDIDI"},{7,"JTMS"},{8,"BTJTMS"},{9,"FMJTMS"},{255, 0}};
static const struct pf f2[] = {{0,"IO"},{1,"EINT2"},{2,"YP"},{3,"GPSFSYNC"},{4,"PWM0"},{5,"CMCSD0"},{6,"EDIWS"},{7,"JTRST"},{8,"BTJTRST"},{9,"FMJTRST"},{255, 0}};
static const struct pf f3[] = {{0,"IO"},{1,"MCINS"},{2,"YM"},{4,"PWM1"},{5,"CMCSD1"},{6,"EDICK"},{7,"JTDO"},{8,"BTJTDO"},{9,"FMJTDO"},{255, 0}};
static const struct pf f4[] = {{0,"IO"},{1,"EINT3"},{4,"U1RTS"},{255, 0}};
static const struct pf f5[] = {{0,"IO"},{1,"EINT4"},{3,"BPI_BUS3"},{255, 0}};
static const struct pf f6[] = {{0,"IO"},{1,"EINT5"},{2,"MCINS"},{3,"BPI_BUS4"},{255, 0}};
static const struct pf f7[] = {{0,"IO"},{1,"EINT6"},{3,"BPI_BUS5"},{255, 0}};
static const struct pf f8[] = {{0,"IO"},{1,"EINT7"},{2,"SCL"},{255, 0}};
static const struct pf f9[] = {{0,"IO"},{1,"EINT8"},{2,"SDA"},{255, 0}};
static const struct pf f10[] = {{0,"IO"},{1,"U1RXD"},{2,"CMRST"},{3,"EINT9"},{4,"MCINS"},{255, 0}};
static const struct pf f11[] = {{0,"IO"},{1,"U1TXD"},{2,"CMPDN"},{3,"EINT10"},{255, 0}};
static const struct pf f12[] = {{0,"IO"},{1,"KCOL4"},{2,"U2RXD"},{3,"EDIDI"},{4,"FMJTDI"},{5,"JTDI"},{6,"BTJTDI"},{255, 0}};
static const struct pf f13[] = {{0,"IO"},{1,"KCOL3"},{2,"EINT11"},{3,"PWM0"},{4,"FMJTMS"},{5,"JTMS"},{6,"BTJTMS"},{255, 0}};
static const struct pf f14[] = {{0,"IO"},{1,"KCOL2"},{2,"EINT12"},{3,"U1RTS"},{255, 0}};
static const struct pf f15[] = {{0,"IO"},{1,"KCOL1"},{2,"GPSFSYNC"},{3,"U1CTS"},{4,"FMJTCK"},{5,"JTCK"},{6,"BTJTCK"},{255, 0}};
static const struct pf f16[] = {{0,"IO"},{1,"KCOL0"},{255, 0}};
static const struct pf f17[] = {{0,"IO"},{1,"KROW4"},{2,"U2TXD"},{3,"EDICK"},{255, 0}};
static const struct pf f18[] = {{0,"IO"},{1,"KROW3"},{2,"EINT13"},{3,"CLKO0"},{4,"FMJTRSTB"},{5,"JTRST_B"},{6,"BTJTRSTB"},{255, 0}};
static const struct pf f19[] = {{0,"IO"},{1,"KROW2"},{2,"PWM1"},{3,"EDIWS"},{4,"FMJTDO"},{5,"JTDO"},{6,"BTJTDO"},{255, 0}};
static const struct pf f20[] = {{0,"IO"},{1,"KROW1"},{2,"EINT14"},{3,"EDIDO"},{4,"BTPRI"},{5,"JTRCK"},{6,"BTDBGACKN"},{255, 0}};
static const struct pf f21[] = {{0,"IO"},{1,"KROW0"},{5,"MCINS"},{6,"BTDBGIN"},{255, 0}};
static const struct pf f22[] = {{0,"IO"},{1,"BPI_BUS2"},{255, 0}};
static const struct pf f23[] = {{0,"IO"},{1,"BPI_BUS1"},{255, 0}};
static const struct pf f24[] = {{0,"IO"},{1,"BPI_BUS0"},{255, 0}};
static const struct pf f25[] = {{0,"IO"},{1,"CMRST"},{2,"LSRSTB"},{3,"CLKO1"},{4,"EINT15"},{5,"FMJTDI"},{6,"JTDI"},{255, 0}};
static const struct pf f26[] = {{0,"IO"},{1,"CMPDN"},{2,"LSCK1"},{3,"DAICLK"},{4,"SPICS"},{5,"FMJTMS"},{6,"JTMS"},{255, 0}};
static const struct pf f27[] = {{0,"IO"},{1,"CMCSD0"},{2,"LSCE_B1"},{3,"DAIPCMIN"},{4,"SPISCK"},{5,"FMJTCK"},{6,"JTCK"},{8,"MC2CM0"},{255, 0}};
static const struct pf f28[] = {{0,"IO"},{1,"CMCSD1"},{2,"LSDA1"},{3,"DAIPCMOUT"},{4,"SPIMOSI"},{5,"FMJTRSTB"},{6,"JTRST_B"},{8,"MC2CK"},{255, 0}};
static const struct pf f29[] = {{0,"IO"},{1,"CMMCLK"},{2,"LSA0DA1"},{3,"DAISYNC"},{4,"SPIMISO"},{5,"FMJTDO"},{6,"JTDO"},{8,"MC2DA0"},{255, 0}};
static const struct pf f30[] = {{0,"IO"},{1,"CMCSK"},{2,"LPTE"},{3,"CMCSD2"},{4,"EINT16"},{6,"JTRCK"},{255, 0}};
static const struct pf f31[] = {{0,"IO"},{1,"MCCK"},{4,"U2RXD"},{255, 0}};
static const struct pf f32[] = {{0,"IO"},{1,"MCCM0"},{4,"U2TXD"},{255, 0}};
static const struct pf f33[] = {{0,"IO"},{1,"MCDA0"},{4,"DAISYNC"},{255, 0}};
static const struct pf f34[] = {{0,"IO"},{1,"MCDA1"},{2,"EINT17"},{4,"DAIPCMIN"},{255, 0}};
static const struct pf f35[] = {{0,"IO"},{1,"MCDA2"},{2,"EINT18"},{4,"DAICLK"},{255, 0}};
static const struct pf f36[] = {{0,"IO"},{1,"MCDA3"},{2,"EINT19"},{3,"CLKO2"},{4,"DAIPCMOUT"},{255, 0}};
static const struct pf f37[] = {{0,"IO"},{1,"SIM1_SIO"},{255, 0}};
static const struct pf f38[] = {{0,"IO"},{1,"SIM1_SRST"},{255, 0}};
static const struct pf f39[] = {{0,"IO"},{1,"SIM1_SCLK"},{255, 0}};
static const struct pf f40[] = {{0,"IO"},{1,"SIM2_SIO"},{3,"U2RTS"},{255, 0}};
static const struct pf f41[] = {{0,"IO"},{1,"SIM2_SRST"},{2,"CLKO3"},{3,"U2CTS"},{255, 0}};
static const struct pf f42[] = {{0,"IO"},{1,"SIM2_SCLK"},{2,"LSCE1_B1"},{255, 0}};
static const struct pf f43[] = {{0,"IO"},{1,"SCL"},{255, 0}};
static const struct pf f44[] = {{0,"IO"},{1,"SDA"},{255, 0}};
static const struct pf f45[] = {{0,"IO"},{1,"LSRSTB"},{3,"CMRST"},{255, 0}};
static const struct pf f46[] = {{0,"IO"},{1,"LSCE_B0"},{2,"EINT20"},{3,"CMCSD0"},{4,"CLKO4"},{255, 0}};
static const struct pf f47[] = {{0,"IO"},{1,"LSCK0"},{3,"CMPDN"},{255, 0}};
static const struct pf f48[] = {{0,"IO"},{1,"LSDA0"},{2,"EINT21"},{3,"CMCSD1"},{4,"WIFITOBT"},{255, 0}};
static const struct pf f49[] = {{0,"IO"},{1,"LSA0DA0"},{2,"LSCE1_B0"},{3,"CMMCLK"},{255, 0}};
static const struct pf f50[] = {{0,"IO"},{1,"LPTE"},{2,"EINT22"},{3,"CMCSK"},{4,"CMCSD2"},{6,"MCINS"},{8,"CLKO5"},{255, 0}};
static const struct pf f51[] = {{0,"IO"},{1,"RESETB"},{255, 0}};
static const struct pf f52[] = {{0,"AGPI"},{2,"EINT23"},{255, 0}};
static const struct pf f53[] = {{0,"AGPI53"},{1,"SRCLKENAI"},{2,"EINT24"},{255, 0}};
static const struct pf f54[] = {{0,"AGPIO"},{255, 0}};
static const struct pf f55[] = {{0,"AGPIO"},{255, 0}};
static const struct pf *const pin_f[56] = {
	f0, f1, f2, f3, f4, f5, f6, f7,
	f8, f9, f10, f11, f12, f13, f14, f15,
	f16, f17, f18, f19, f20, f21, f22, f23,
	f24, f25, f26, f27, f28, f29, f30, f31,
	f32, f33, f34, f35, f36, f37, f38, f39,
	f40, f41, f42, f43, f44, f45, f46, f47,
	f48, f49, f50, f51, f52, f53, f54, f55
};

static int skipped(unsigned p)
{
	if (p < 32) return ((SKIP_LO | SKIP_EXTRA_LO) >> p) & 1;
	return ((SKIP_HI | SKIP_EXTRA_HI) >> (p - 32)) & 1;
}

static uint32_t gp_mode_get(unsigned p)
{
	uint32_t a = GPIO_BASE + 0xC00 + (p >> 3) * 0x10;
	return ((*(volatile uint32_t *)a) >> ((p & 7) * 4)) & 0xF;
}

static void gp_mode_set(unsigned p, unsigned m)
{
	uint32_t a = GPIO_BASE + 0xC00 + (p >> 3) * 0x10, s = (p & 7) * 4;
	write_32_masked(a, m << s, 0xFu << s);
}

static int gp_dir_get(unsigned p)  { return p < 32 ? (GREG(0x00) >> p) & 1 : (GREG(0x10) >> (p - 32)) & 1; }
static int gp_dout_get(unsigned p) { return p < 32 ? (GREG(0x300) >> p) & 1 : (GREG(0x310) >> (p - 32)) & 1; }

static void gp_dir(unsigned p, int out)
{
	if (p < 32) GREG(out ? 0x04 : 0x08) = 1u << p;
	else        GREG(out ? 0x14 : 0x18) = 1u << (p - 32);
}

static void gp_out(unsigned p, int level)
{
	if (p < 32) GREG(level ? 0x304 : 0x308) = 1u << p;
	else        GREG(level ? 0x314 : 0x318) = 1u << (p - 32);
}

/* ---- screen ---- */
static void put(int r, const char *s, uint16_t col)
{
	char buf[28];
	int i = 0;
	while (s[i] && i < 26) { buf[i] = s[i]; i++; }
	while (i < 26) buf[i++] = ' ';                    /* pad so shorter text covers the old text */
	buf[26] = 0;
	draw_string8(2, 4 + r * 16, buf, col, COL_BLACK, 0, 0);
}

static int ui(char *o, const char *a, int v, const char *b)    /* "<a><v><b>" */
{
	int n = 0, i;
	char d[12];
	for (i = 0; a[i]; i++) o[n++] = a[i];
	i = 0;
	if (v == 0) d[i++] = '0';
	while (v > 0) { d[i++] = '0' + v % 10; v /= 10; }
	while (i) o[n++] = d[--i];
	for (i = 0; b[i]; i++) o[n++] = b[i];
	o[n] = 0;
	return n;
}

/* wait ms; returns 0 = time passed, 1 = skip this pin, 2 = stop.  OK pauses. */
static int wait_ms(uint32_t ms)
{
	uint32_t t = millis();
	while (millis() - t < ms) {
		watchdog_feed();
		usb_poll();
		if (!KP_LEFT) return 2;
		if (!KP_RIGHT) { while (!KP_RIGHT) watchdog_feed(); return 1; }
		if (!KP_OK) {
			put(8, "PAUSED - OK to go on", COL_RED); fb_flush();
			while (!KP_OK) watchdog_feed();                      /* wait for the key to be released */
			while (KP_OK) { watchdog_feed(); usb_poll(); if (!KP_LEFT) return 2; }   /* then for the next press */
			while (!KP_OK) watchdog_feed();
			put(8, "", COL_WHITE); fb_flush();
			t = millis();
		}
	}
	return 0;
}

void entry_main(void)
{
	unsigned p;
	int stop = 0, shown = 0, total = 0;

	init();
	watchdog_disable();
	timer_init();
	usb_init();
	lcd_init();
	backlight(4);
	fb_clear(COL_BLACK);

	for (p = GPIO_FIRST; p <= GPIO_LAST; p++) if (!skipped(p)) total++;
	put(0, "GPIO SWEEP", COL_GREEN);
	put(10, "OK pause RIGHT skip LEFT stop", COL_WHITE);
	fb_flush();
	uart_print("gpio_sweep start\r\n");

	for (p = GPIO_FIRST; p <= GPIO_LAST && !stop; p++) {
		uint32_t m0, d0, o0;
		const struct pf *f;
		int skip_pin = 0;

		if (skipped(p)) continue;
		shown++;
		m0 = gp_mode_get(p); d0 = gp_dir_get(p); o0 = gp_dout_get(p);       /* remember the pin as it is */
		{
			char l[28]; int n = ui(l, "GPIO ", p, "  (");
			n += ui(l + n, "", shown, "/"); n += ui(l + n, "", total, ")");
			put(1, l, COL_WHITE);
		}

		for (f = pin_f[p]; f->name && !skip_pin && !stop; f++) {
			int lv, r;
			{
				char l[28]; int n = ui(l, "mode ", f->mode, ": ");
				const char *s = f->name; while (*s && n < 26) l[n++] = *s++; l[n] = 0;
				put(2, l, COL_GREEN);
				uart_print("GPIO "); { char q[12]; ui(q, "", p, ""); uart_print(q); }
				uart_print(" mode "); { char q[12]; ui(q, "", f->mode, ""); uart_print(q); }
				uart_print(" "); uart_print(f->name); uart_print("\r\n");
			}
			gp_out(p, 0);
			gp_mode_set(p, f->mode);
			gp_dir(p, 1);
			for (lv = 0; lv < 4 && !skip_pin && !stop; lv++) {
				int level = lv & 1;
				gp_out(p, level);
				put(3, level ? "level HIGH" : "level LOW", level ? COL_GREEN : COL_RED);
				fb_flush();
				r = wait_ms(HOLD_MS);
				if (r == 1) skip_pin = 1;
				if (r == 2) stop = 1;
			}
		}

		gp_out(p, o0);                          /* put the pin back as it was: level, direction, then function */
		gp_dir(p, d0);
		gp_mode_set(p, m0);
	}

	put(2, "", COL_WHITE); put(3, "", COL_WHITE);
	put(1, stop ? "stopped" : "all pins done", COL_GREEN);
	fb_flush();
	uart_print("gpio_sweep done\r\n");
	for (;;) { watchdog_feed(); usb_poll(); }
}
