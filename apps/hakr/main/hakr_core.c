/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* LittleHakr model: the scan task, its commands and the state the screens read (hakr.h). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <esp_sdr/esp_sdr.h>

#include "board_xtal.h"
#include "hakr_priv.h"
#include "sdr_os.h"

#define SCAN_CORE 1
#define P sdr_console_printf

static QueueHandle_t cmdq;
static struct cell g_cells[SCAN_CELLS_MAX];
static int g_n = -1;
static bool g_stored;

/* Every FDD band the radio reaches, as kHz ranges (as apps/cell_scan). */
static const int32_t all_ranges[][2] = {
	{1840000, 1880000}, {1930000, 2020000}, {2110000, 2200000}, {2350000, 2360000}, {2620000, 2690000},
};






static void on_event(const struct scan_event *ev)
{
	hakr_lock();
	switch (ev->type) {
	case SCAN_EV_POINT:
		S.cur_khz = ev->khz;
		S.points = ev->points;
		S.ncells_live = ev->n;
		break;
	case SCAN_EV_CELL: {
		const struct cell *c = ev->cell;
		int j = 0;
		while (j < S.ncells && !(S.cells[j].pci == c->pci && labs(S.cells[j].khz - c->khz) <= 300)) j++;
		if (j < S.ncells || S.ncells < SCAN_CELLS_MAX) {
			S.cells[j] = *c;
			if (j == S.ncells) S.ncells++;
		}
		break;
	}
	case SCAN_EV_LOCK:
		S.lock_have = ev->n > 0;
		if (ev->n) S.lock = *ev->cell;
		S.lock_t = ev->points;
		memmove(S.hist, S.hist + 1, sizeof(S.hist) - 1);
		S.hist[sizeof(S.hist) - 1] = ev->n ? (uint8_t)fmaxf(1.0f, fminf(20.0f, ev->cell->snr_db + 1.0f)) : 0;
		break;
	case SCAN_EV_DONE:
		break;
	}
	S.rev++;
	hakr_unlock();
}

static void calibrate(void)
{
	enum { tolerance_ppb = 1000 };
	int32_t ppb, stored;
	int which;
	if (scan_xtal_measure(g_cells, g_n, &ppb, &which) != 0) return;
	if (labs(ppb) > SCAN_XTAL_MAX_PPB) {
		P("crystal: %ld ppb is out of range, not used\n", (long)ppb);
		return;
	}
	const bool have = board_xtal_load(&stored) == 0;
	if (have && labs(stored - ppb) <= tolerance_ppb) {
		ppb = stored;
	} else {
		g_stored = board_xtal_store(ppb) == 0;
		P("crystal: %ld ppb %s\n", (long)ppb, g_stored ? "stored" : "NOT stored");
	}
	(void)esp_sdr_set_freq_corr_ppb(ppb);
	hakr_lock();
	S.xtal_ppb = ppb;
	S.xtal_known = true;
	hakr_unlock();
}

static void run_scan(int preset)
{
	int32_t r[1][2];
	const int32_t (*ranges)[2] = all_ranges;
	int count = sizeof(all_ranges) / sizeof(all_ranges[0]);
	if (preset > 0 && preset < hakr_npresets) {
		r[0][0] = hakr_presets[preset].lo;
		r[0][1] = hakr_presets[preset].hi;
		ranges = (const int32_t (*)[2])r, count = 1;
	}
	hakr_lock();
	S.ncells = 0;
	S.points = 0;
	S.mode = HM_SCAN;
	S.preset = preset;
	S.scan_lo = count == 1 ? ranges[0][0] : 1840000;
	S.scan_hi = count == 1 ? ranges[0][1] : 2690000;
	S.rev++;
	hakr_unlock();
	g_n = scan_run(ranges, count, g_stored ? 3 : CS_SHIFTS_WIDE, g_cells, SCAN_CELLS_MAX);
	hakr_lock();
	memcpy(S.cells, g_cells, sizeof(struct cell) * (size_t)g_n);
	S.ncells = g_n;
	S.sel = 0;
	S.mode = HM_IDLE;
	S.rev++;
	hakr_unlock();
	calibrate();
}

static void run_lock(int32_t khz, int pci)
{
	hakr_lock();
	S.mode = HM_LOCK;
	S.lock_have = false;
	S.lock_khz = khz;
	memset(S.hist, 0, sizeof(S.hist));
	S.rev++;
	hakr_unlock();
	scan_lock(khz, pci, g_stored ? 3 : CS_SHIFTS_WIDE);
	hakr_lock();
	S.mode = HM_IDLE;
	S.rev++;
	hakr_unlock();
}

static void scan_task(void *arg)
{
	(void)arg;
	int32_t ppb = 0;
	g_stored = board_xtal_load(&ppb) == 0;
	int rc = esp_sdr_set_freq_corr_ppb(ppb);
	if (rc == 0) rc = esp_sdr_init();
	if (rc == 0) rc = esp_sdr_rx_set_lpf(0);
	if (rc == 0) rc = esp_sdr_rx_set_gain(40);
	if (rc == 0) rc = scan_init();
	hakr_lock();
	S.ready = rc == 0;
	S.xtal_ppb = ppb;
	S.xtal_known = g_stored;
	hakr_unlock();
	if (rc != 0) hakr_log("radio start failed (%d)", rc);
	else hakr_log("radio ready, crystal %s", g_stored ? "stored" : "not measured");
	for (;;) {
		struct hakr_cmd c;
		if (xQueueReceive(cmdq, &c, portMAX_DELAY) != pdTRUE || rc != 0) continue;
		scan_cancel = false;
		switch (c.type) {
		case HC_SCAN: run_scan(c.a); break;
		case HC_LOCK: run_lock((int32_t)c.a, c.b); break;
		case HC_SELFTEST:
			hakr_lock();
			S.mode = HM_BUSY;
			S.rev++;
			hakr_unlock();
			scan_selftest();
			hakr_lock();
			S.mode = HM_IDLE;
			S.rev++;
			hakr_unlock();
			break;
		}
	}
}

int hakr_send(enum hakr_cmd_type type, int a, int b)
{
	struct hakr_cmd c = {type, a, b};
	return xQueueSend(cmdq, &c, 0) == pdTRUE ? 0 : -1;
}


void hakr_console_grabbed(bool on) { scan_console_stop = !on; }
void hakr_stop(void) { scan_cancel = S.mode != HM_IDLE; }
void hakr_attach_toggle(void) {} /* the scan image has no lab link */

int hakr_init(void)
{
	hakr_model_init();
	cmdq = xQueueCreate(4, sizeof(struct hakr_cmd));
	if (!cmdq) return -1;
	scan_set_listener(on_event);
	S.screen = HS_LIST;
	if (xTaskCreatePinnedToCore(scan_task, "scan", 16384, NULL, 5, NULL, SCAN_CORE) != pdPASS) return -1;
	return 0;
}
