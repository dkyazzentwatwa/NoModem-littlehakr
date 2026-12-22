/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* LittleHakr sweep: receive-only spectrum for Radio Vision, Signal Finder and My Phone. It shows energy per
 * frequency only: nothing is decoded. */
#ifndef HAKR_SWEEP_H_
#define HAKR_SWEEP_H_

#include <stdbool.h>
#include <stdint.h>

#define SW_COLS 120		/* frequency columns (2 LCD pixels each) */
#define SW_ROWS 40		/* history rows (2 LCD pixels each) */
#define SW_STEP_MHZ 14		/* used width of one 16 MS/s capture */

enum { SW_VISION, SW_FIND };

struct sw_band {
	const char *name;
	int lo, hi; /* MHz */
};
/* 0: 2.4 GHz; 1..: cellular uplink bands (your phone's own transmissions). */
extern const struct sw_band sw_bands[];
extern const int sw_nbands;

struct hakr_sweep {
	volatile bool run;
	volatile int gen;		/* bumped on every start: an older loop ends */
	int kind, band, gain;
	bool lock, mute;
	int lock_mhz;
	uint32_t seq;			/* one per finished frame */
	uint8_t *hist;			/* SW_ROWS x SW_COLS/2 nibbles, only while running */
	int head, filled;		/* newest row, rows in use */
	uint8_t line[SW_COLS];		/* the newest frame, 0..255 */
	int peak_mhz;
	uint8_t meter;			/* 0..100 */
};

static inline int sw_steps(const struct sw_band *b) { return (b->hi - b->lo + SW_STEP_MHZ - 1) / SW_STEP_MHZ; }

/* Run on the radio task until the screen is left (gen: the start this call belongs to). */
void hakr_sweep_run(int gen);

#endif
