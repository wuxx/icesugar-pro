// SPDX-License-Identifier: BSD-Source-Code
/*
 * iCESugar-Pro (LFE5U-25F-6BG256C) SDRAM test (IS42S16160B, 32MB).
 *
 * Integrated in the LiteX BIOS (see patch_bios.py):
 *   - at power-up: an LED self-test (RED/GREEN/BLUE one by one) followed by a
 *     *quick* read/write check of the whole array,
 *   - on the BIOS console: "sdramcheck" (quick) and "sdramtest" (full test).
 *
 * The full test first runs a *harness self-test* on the internal SRAM (BRAM).
 * If the harness self-test fails, the problem is in the CPU/bus/test code, not
 * in the SDRAM. The SDRAM tests then run on the 32MB IS42S16160B array:
 *
 *   1. address-bit walk   : one word per address bit, detects stuck address lines
 *   2. address lines      : unique signature per 4KB page over the whole array
 *   3. data 0x00000000    : full array
 *   4. data 0xFFFFFFFF    : full array
 *   5. data 0x55/0xAA     : full array, alternating
 *   6. data walking 1s    : full array
 *   7. data random        : full array, xorshift PRNG
 *   8. LiteX memtest()    : stock bus/address/data test
 *
 * The verdict is printed on the UART:
 *      "SDRAM TEST RESULT: PASS (0 errors)"  or  "... FAIL (n errors) ..."
 * and shown on the RGB LED (iCESugar-Pro v1.3, schematic nets):
 *
 *      BLUE  (ball A12 / PT53B) = test running
 *      GREEN (ball A11 / PT53A) = PASS   -> green blinking
 *      RED   (ball B11 / PT49A) = FAIL   -> red blinking
 *
 * All three LED anodes are driven by the FPGA through a series resistor to GND,
 * so a high level lights the LED up.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <system.h>
#include <time.h>
#include <console.h>

#include <generated/csr.h>
#include <generated/soc.h>
#include <generated/mem.h>

#include <memtest.h>
#include <liblitedram/sdram.h>

#include "../command.h"

/* Memory map ----------------------------------------------------------------------------------- */

#ifndef MAIN_RAM_BASE
#error "MAIN_RAM_BASE is undefined: this SoC has no SDRAM"
#endif

#define SDRAM_BASE  ((volatile unsigned int *)MAIN_RAM_BASE)
#define SDRAM_BYTES ((unsigned long)MAIN_RAM_SIZE)
#define SDRAM_WORDS (SDRAM_BYTES/4)

/* LEDs (iCESugar-Pro RGB LED) ------------------------------------------------------------------- */
/* Schematic iCESugar-Pro-v1.3.pdf:                                                              */
/*   ball B11 = PT49A = RED   anode (2.7K to GND) -> high level = ON                            */
/*   ball A11 = PT53A = GREEN anode (2.7K to GND) -> high level = ON                            */
/*   ball A12 = PT53B = BLUE  anode (1K   to GND) -> high level = ON                            */

#define LED_RED   0 /* ball B11 / PT49A */
#define LED_GREEN 1 /* ball A11 / PT53A */
#define LED_BLUE  2 /* ball A12 / PT53B */
#define LED_ALL   ((1u << LED_RED) | (1u << LED_GREEN) | (1u << LED_BLUE))

/* Blink ----------------------------------------------------------------------------------------- */

#define BLINK_HALF_MS 250 /* LED on time (and off time) */
#define BLINK_MAX     0   /* 0 = blink until a key is pressed on the console */
#define LED_SELFTEST_MS 400

/* The generated csr.h names the LED CSR fields "CSR_<csr>_<field>_ADDR" /
 * "CSR_<csr>_<field>_SIZE" (older LiteX used "..._BASE"), so the presence of
 * the CSR has to be probed with all of them: if the probe fails the LED output
 * silently stays at 0 and nothing lights up. */
#if defined(CSR_LEDS_OUT_ADDR) || defined(CSR_LEDS_OUT_BASE) || defined(CSR_LEDS_BASE)
static void leds_set(unsigned int value)
{
	leds_out_write((uint8_t)value);
}
#else
#warning "LED CSR not found in csr.h: the RGB LED will not be driven."
static void leds_set(unsigned int value)
{
	(void)value;
}
#endif

/* Blink the verdict LED until a printable character is received on the console
 * (or BLINK_MAX times).  The console stays reachable: any key press stops the
 * blinking.
 * Only printable ASCII characters stop the blinking: re-opening the USB-CDC
 * port pushes stray bytes (line coding / break) into the UART and those must
 * not stop the verdict. */
static void blink_verdict(unsigned int mask, const char *color)
{
	unsigned int cycles = 0;

	printf("  [VERDICT] %s LED blinking (press any key on the console to stop)\n", color);
	for (;;) {
		leds_set(mask);
		busy_wait(BLINK_HALF_MS);
		leds_set(0);
		busy_wait(BLINK_HALF_MS);
		printf(".");
		cycles++;
		if ((BLINK_MAX != 0) && (cycles >= BLINK_MAX)) break;
		if (readchar_nonblock()) {
			char c = readchar();
			if ((c >= 0x20) && (c <= 0x7E)) { /* printable ASCII only */
				printf("\n  [VERDICT] blinking stopped.\n");
				break;
			}
		}
	}
	/* busy_wait() reconfigured timer0: restore it for the LiteX "memspeed" command. */
	time_init();
}

/* LED self-test: light RED, GREEN and BLUE one by one so that the physical
 * LED / ball mapping can be checked with the naked eye. */
static void led_selftest(void)
{
	unsigned int i;

	printf("LED self-test (RED=B11/PT49A, GREEN=A11/PT53A, BLUE=A12/PT53B):\n");
	for (i = 0; i < 2; i++) {
		printf("  RED   ");
		leds_set(1u << LED_RED);
		busy_wait(LED_SELFTEST_MS);
		printf("  GREEN ");
		leds_set(1u << LED_GREEN);
		busy_wait(LED_SELFTEST_MS);
		printf("  BLUE  ");
		leds_set(1u << LED_BLUE);
		busy_wait(LED_SELFTEST_MS);
		printf("  ALL   ");
		leds_set(LED_ALL);
		busy_wait(LED_SELFTEST_MS);
		leds_set(0);
		busy_wait(LED_SELFTEST_MS);
		printf("\n");
	}
}

/* Helpers -------------------------------------------------------------------------------------- */

static void flush_caches(void)
{
	flush_cpu_dcache();
#ifdef CONFIG_L2_SIZE
	flush_l2_cache();
#endif
}

struct test_stats {
	unsigned int errors;
	unsigned int first_offset;
	unsigned int expected;
	unsigned int actual;
};

static void stats_error(struct test_stats *st, unsigned int offset,
	unsigned int expected, unsigned int actual)
{
	if (st->errors == 0) {
		st->first_offset = offset;
		st->expected     = expected;
		st->actual       = actual;
	}
	st->errors++;
}

/* Patterns ------------------------------------------------------------------------------------- */

enum {
	PAT_ZERO = 0,
	PAT_ONES,
	PAT_ALT,
	PAT_WALK,
	PAT_RANDOM,
};

static unsigned int pattern_value(int mode, unsigned int index, unsigned int *state)
{
	switch (mode) {
	case PAT_ZERO:  return 0x00000000;
	case PAT_ONES:  return 0xFFFFFFFF;
	case PAT_ALT:   return (index & 1) ? 0xAAAAAAAA : 0x55555555;
	case PAT_WALK:  return 1u << (index & 31);
	case PAT_RANDOM: {
		unsigned int x = *state;
		x ^= x << 13;
		x ^= x >> 17;
		x ^= x << 5;
		*state = x;
		return x;
	}
	default:        return 0x00000000;
	}
}

/* Phase 1: address bit walk --------------------------------------------------------------------- */

static unsigned int test_address_bits(volatile unsigned int *base, unsigned int words,
	struct test_stats *st)
{
	unsigned int errors = 0;
	unsigned int bit;
	unsigned int nbits = 0;

	while ((1u << nbits) < words) nbits++;
	if (nbits == 0) nbits = 1;

	printf("  [%-20s] ", "address-bit walk");
	for (bit = 0; bit < nbits; bit++) {
		volatile unsigned int *a = base;
		volatile unsigned int *b = base + (1u << bit);
		*a = 0x00000000;
		*b = 0xFFFFFFFF;
		flush_caches();
		if ((*a != 0x00000000) || (*b != 0xFFFFFFFF)) {
			if (errors == 0)
				stats_error(st, 1u << bit, 0xFFFFFFFF, *a);
			errors++;
			printf("\n    bit %2d: alias detected (0x%08x / 0x%08x)", bit, *a, *b);
		}
	}
	printf("%s (%u errors)\n", errors ? "FAIL" : "OK", errors);
	return errors;
}

/* Phase 2: address line integrity (unique signature per 4KB page) -------------------------------- */

static unsigned int test_address_lines(volatile unsigned int *base, unsigned int words,
	struct test_stats *st)
{
	const unsigned int page_words = 1024; /* 4KB */
	unsigned int errors = 0;
	unsigned int p;

	if (words < page_words) return 0;

	printf("  [%-20s] ", "address lines");
	for (p = 0; p < words/page_words; p++) {
		base[p*page_words + 0] = 0xA5000000 ^ p;
		base[p*page_words + 1] = 0x5A000000 ^ p;
	}
	flush_caches();
	for (p = 0; p < words/page_words; p++) {
		unsigned int s0 = base[p*page_words + 0];
		unsigned int s1 = base[p*page_words + 1];
		if ((s0 != (0xA5000000 ^ p)) || (s1 != (0x5A000000 ^ p))) {
			if (errors == 0)
				stats_error(st, p*page_words*4, 0xA5000000 ^ p, s0);
			errors++;
			if (errors <= 4)
				printf("\n    page %u (0x%08x): 0x%08x / 0x%08x", p,
					(unsigned int)(base + p*page_words), s0, s1);
		}
	}
	printf("%s (%u errors)\n", errors ? "FAIL" : "OK", errors);
	return errors;
}

/* Phase 3..7: data patterns --------------------------------------------------------------------- */

static unsigned int test_pattern(int mode, const char *name, volatile unsigned int *base,
	unsigned int words, struct test_stats *st)
{
	unsigned int errors = 0;
	unsigned int i;
	unsigned int wstate = 0x12345678;
	unsigned int rstate = 0x12345678;

	printf("  [%-20s] ", name);
	for (i = 0; i < words; i++)
		base[i] = pattern_value(mode, i, &wstate);
	flush_caches();
	for (i = 0; i < words; i++) {
		unsigned int expected = pattern_value(mode, i, &rstate);
		unsigned int actual   = base[i];
		if (actual != expected) {
			if (errors == 0)
				stats_error(st, i*4, expected, actual);
			errors++;
			if (errors <= 4)
				printf("\n    error @0x%08x: expected 0x%08x, got 0x%08x",
					(unsigned int)(base + i), expected, actual);
		}
	}
	printf("%s (%u errors)\n", errors ? "FAIL" : "OK", errors);
	return errors;
}

/* Diagnostics: show what the bus actually returns ----------------------------------------------- */

static void diag_raw(volatile unsigned int *base)
{
	unsigned int i;

	printf("  [raw read @0x%08x] ", (unsigned int)base);
	for (i = 0; i < 8; i++)
		printf("0x%08x ", base[i]);
	printf("\n");
	for (i = 0; i < 8; i++)
		base[i] = 0xA5A5A500 + i;
	flush_caches();
	printf("  [wrote A5A5A5xx]      ");
	for (i = 0; i < 8; i++)
		printf("0x%08x ", base[i]);
	printf("\n");
}

/* Block walk: write/read 4KB blocks one by one to find where the array stops working ------------ */

static unsigned int diag_block_walk(volatile unsigned int *base, unsigned int words)
{
	const unsigned int block = 1024; /* words (4KB) */
	unsigned int blocks = words/block;
	unsigned int b;

	printf("  [block walk 4KB]      ");
	for (b = 0; b < blocks; b++) {
		unsigned int sig = 0xC0DE0000 ^ b;
		base[b*block + 0] = sig;
		base[b*block + 1] = ~sig;
		base[b*block + 2] = sig ^ 0x5555;
		base[b*block + 3] = ~sig ^ 0xAAAA;
		flush_caches();
		if ((base[b*block + 0] != sig) || (base[b*block + 1] != ~sig) ||
			(base[b*block + 2] != (sig ^ 0x5555)) || (base[b*block + 3] != (~sig ^ 0xAAAA))) {
			printf("first bad block at 0x%08x (block %u/%u):", (unsigned int)(base + b*block), b, blocks);
			printf(" got 0x%08x 0x%08x 0x%08x 0x%08x | want 0x%08x ...\n",
				base[b*block + 0], base[b*block + 1], base[b*block + 2], base[b*block + 3], sig);
			return b + 1;
		}
	}
	printf("OK (all %u blocks)\n", blocks);
	return 0;
}

/* Harness self-test area: free space in the internal SRAM (BRAM) ------------------------------- */
/* The BIOS linker script places .data/.bss at the beginning of the SRAM and the stack at its very */
/* top, so the self-test uses the gap between them (and never touches the stack). */

extern char _ebss[];
extern char _fstack[];

#define STACK_RESERVE 0x1000 /* Keep 4KB for the stack. */

static volatile unsigned int *self_test_area(unsigned int *words)
{
	unsigned int start = ((unsigned int)_ebss + 0xFF) & ~0xFF;
	unsigned int end   = ((unsigned int)_fstack) - STACK_RESERVE;

	if (end <= start) return NULL;
	if (end - start > 0x800) end = start + 0x800; /* Use at most 2KB. */
	*words = (end - start)/4;
	return (volatile unsigned int *)start;
}

/* Test runner ----------------------------------------------------------------------------------- */

/* full = 0 : quick basic read/write check of the whole array (default at power-up)
 * full = 1 : the complete test suite (console command "sdramtest")                */
static void sdram_run(int full)
{
	struct test_stats st;
	struct test_stats st_self;
	unsigned int errors = 0;
	unsigned int self_errors = 0;

	memset(&st, 0, sizeof(st));
	memset(&st_self, 0, sizeof(st_self));

	printf("\n");
	printf("--- iCESugar-Pro SDRAM %s (IS42S16160B) ---\n", full ? "FULL test" : "quick check");
	printf("FPGA          : LFE5U-25F-6BG256C\n");
	printf("SDRAM base   : 0x%08x\n", (unsigned int)MAIN_RAM_BASE);
	printf("SDRAM size   : %lu bytes (%lu MB)\n", SDRAM_BYTES, SDRAM_BYTES/(1024*1024));
	printf("CPU          : %s @ %dMHz\n", CONFIG_CPU_HUMAN_NAME, CONFIG_CLOCK_FREQUENCY/1000000);
	printf("LEDs         : BLUE=A12 (running), GREEN=A11 (PASS), RED=B11 (FAIL)\n");

	/* Test running: BLUE LED on. */
	leds_set(1u << LED_BLUE);

	/* Harness self-test on the internal SRAM (BRAM) ---------------------------------------------- */
	{
		unsigned int self_words = 0;
		volatile unsigned int *self = self_test_area(&self_words);
		if (self == NULL) {
			printf("Harness self-test: skipped (no free SRAM)\n\n");
		} else {
			printf("Harness self-test (internal SRAM @0x%08x, %u words):\n",
				(unsigned int)self, self_words);
			self_errors += test_address_bits(self, self_words, &st_self);
			self_errors += test_pattern(PAT_ALT,    "sram 0x55/0xAA", self, self_words, &st_self);
			self_errors += test_pattern(PAT_RANDOM, "sram random",    self, self_words, &st_self);
			if (self_errors == 0) {
				printf("HARNESS SELF-TEST: PASS (the test code and the CPU/bus are fine)\n\n");
			} else {
				printf("HARNESS SELF-TEST: FAIL (%u errors) -- the problem is NOT specific to the SDRAM!\n\n",
					self_errors);
			}
		}
	}

	/* SDRAM tests -------------------------------------------------------------------------------- */
	printf("SDRAM tests:\n");
	if (full) {
		diag_raw(SDRAM_BASE);
		diag_block_walk(SDRAM_BASE, SDRAM_WORDS);
	}

	errors += test_address_bits(SDRAM_BASE, SDRAM_WORDS, &st);
	errors += test_address_lines(SDRAM_BASE, SDRAM_WORDS, &st);
	errors += test_pattern(PAT_ALT, "data 0x55/0xAA", SDRAM_BASE, SDRAM_WORDS, &st);

	if (full) {
		errors += test_pattern(PAT_ZERO,   "data 0x00000000", SDRAM_BASE, SDRAM_WORDS, &st);
		errors += test_pattern(PAT_ONES,   "data 0xFFFFFFFF", SDRAM_BASE, SDRAM_WORDS, &st);
		errors += test_pattern(PAT_WALK,   "data walking 1s", SDRAM_BASE, SDRAM_WORDS, &st);
		errors += test_pattern(PAT_RANDOM, "data random",     SDRAM_BASE, SDRAM_WORDS, &st);

		/* Stock LiteX test (bus / address / data) */
		printf("  [%-20s] ", "litex memtest");
		if (memtest((unsigned int *)MAIN_RAM_BASE, SDRAM_BYTES)) {
			printf("OK\n");
		} else {
			printf("FAIL\n");
			errors++;
		}
	}

	/* Verdict ------------------------------------------------------------------------------------ */
	leds_set(0); /* Test running LED off. */
	printf("\n");
	if (errors == 0) {
		printf("SDRAM TEST RESULT: PASS (0 errors)\n");
		printf("--- end of SDRAM test ---\n\n");
		blink_verdict(1u << LED_GREEN, "GREEN");
	} else {
		printf("SDRAM TEST RESULT: FAIL (%u errors)\n", errors);
		printf("  first error @0x%08x: expected 0x%08x, got 0x%08x\n",
			MAIN_RAM_BASE + st.first_offset, st.expected, st.actual);
		printf("--- end of SDRAM test ---\n\n");
		blink_verdict(1u << LED_RED, "RED");
	}
}

/* Power-up entry point: LED self-test + quick basic read/write check. -------------------------- */

void sdram_boot_check(void)
{
	led_selftest();
	sdram_run(0);
}

/* BIOS commands -------------------------------------------------------------------------------- */

static void sdramtest_handler(int nb_params, char **params)
{
	(void)nb_params;
	(void)params;
	sdram_run(1); /* full test suite */
}
define_command(sdramtest, sdramtest_handler, "Run the full iCESugar-Pro SDRAM test", MEM_CMDS);

static void sdramcheck_handler(int nb_params, char **params)
{
	(void)nb_params;
	(void)params;
	sdram_run(0); /* quick read/write check */
}
define_command(sdramcheck, sdramcheck_handler, "Run the quick iCESugar-Pro SDRAM read/write check", MEM_CMDS);

static void ledtest_handler(int nb_params, char **params)
{
	(void)nb_params;
	(void)params;
	led_selftest();
}
define_command(ledtest, ledtest_handler, "Blink RED, GREEN and BLUE one by one (LED wiring check)", MEM_CMDS);
