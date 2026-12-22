/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* cell_scan: the scan (scan.c) and SIB1's fields (sib1.c). */
#ifndef SCAN_H_
#define SCAN_H_

#include <stdbool.h>
#include <stdint.h>

#include "cell_search.h"

struct sib1_info {
	int nplmn, band;
	struct {
		int mcc, mnc, mnc_digits;
	} plmn[6];
	unsigned tac, cell_id;
	bool barred, tdd;
};
int sib1_cell(const uint8_t *b, int size, struct sib1_info *out);

struct cell {
	int32_t khz;		/* the raster point */
	int pci, sf, band;
	enum cs_layout layout;
	float signal_db, snr_db, cfo_hz, sss;
	uint64_t t_pss;		/* cycle count at the PSS's useful part (subframe sf) */
	int nprb, ports, sfn;	/* nprb 0: no MIB */
	int32_t ppb;		/* the crystal value this cell gives (with a MIB) */
	bool xtal_ok;		/* ppb from the CRS sync (precise), not only the PSS */
	bool weak;		/* a weak SSS: kept only with a MIB */
	bool sib1;
	struct sib1_info si;
};

#define SCAN_CELLS_MAX 32
#define SCAN_XTAL_MAX_PPB 25000 /* boards are about 10 ppm off; beyond 25 the raster point may be the wrong one */
/* Scan [lo, hi] kHz ranges on the 100 kHz raster; the cells (by frequency) into out, their count. The PSS search
 * spans +-shifts x 4.9 kHz (CS_SHIFTS_WIDE: an unknown crystal) and narrows once a MIB gives the crystal. */
int scan_run(const int32_t (*ranges)[2], int nranges, int shifts, struct cell *out, int max);
/* Signal meter: a line per PSS round (about a second) for cell pci (-1: the strongest) at khz until a key comes. */
void scan_lock(int32_t khz, int pci, int shifts);
/* Synthetic cells through the search on the chip: wrong ones, time per burst. */
void scan_selftest(void);
/* Non-zero: the scan prints each burst (power, PSS per root), each SSS verdict and each MIB try (`diag`). */
extern int scan_diag;
int scan_init(void);
/* LittleHakr: the two 8 KB burst buffers, free for other use on the scan task while no scan or lock runs. */
float *scan_scratch(int i);

/* LittleHakr hooks: a front end (LCD, terminal UI) can follow a scan without parsing the console text.
 * The listener runs on the scan task (core 1): copy what you need and return quickly. */
enum scan_ev_type {
	SCAN_EV_POINT,	/* a raster point was searched: khz, points, n (cells so far) */
	SCAN_EV_CELL,	/* a cell was found or improved: cell */
	SCAN_EV_LOCK,	/* scan_lock sample: cell (NULL: no cell this second), khz */
	SCAN_EV_DONE,	/* scan_run finished: n cells, points, seconds; the final list is in the caller's array */
};
struct scan_event {
	enum scan_ev_type type;
	int32_t khz;
	int points, n;
	float seconds;
	const struct cell *cell;
};
typedef void (*scan_listener_fn)(const struct scan_event *ev);
void scan_set_listener(scan_listener_fn fn);
/* Set to true from any task to end scan_run / scan_lock early; scan_run and scan_lock clear it on exit. */
extern volatile bool scan_cancel;
/* true (default): scan_lock also stops on any console key. A full-screen UI that reads the console itself sets false. */
extern bool scan_console_stop;
/* The band of a downlink frequency (the common one when bands overlap), 0 if none. */
int scan_band(int32_t khz);

/* The crystal: the strongest cell's offset measured again (4 subframes); 0 and *ppb, or -1 (no cell with a MIB). */
int scan_xtal_measure(const struct cell *cells, int n, int32_t *ppb, int *which);
void scan_print(const struct cell *c, int n);
#endif
