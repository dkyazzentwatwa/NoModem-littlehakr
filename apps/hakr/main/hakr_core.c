/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* LittleHakr model: the scan task, its commands and the state the screens read (hakr.h). */
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_timer.h"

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
	hakr_log("scan task stack spare %u B", (unsigned)uxTaskGetStackHighWaterMark(NULL));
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


/* The session as CSV (hide-IDs masks what the screen masks). Under the model lock, into buf. */
static size_t build_csv(char *buf, size_t n)
{
	size_t o = 0;
	hakr_lock();
	o += snprintf(buf + o, n - o, "# littlehakr scan session\n# uptime_s,%lld,band_scan,%s,xtal_ppb,%ld,ids_hidden,%d\n",
		      (long long)(esp_timer_get_time() / 1000000), S.preset > 0 ? hakr_presets[S.preset].name : "all bands",
		      (long)S.xtal_ppb, S.hide_ids);
	o += snprintf(buf + o, n - o, "khz,band,pci,snr_db,signal_db,cfo_hz,prb,ports,plmn,tac,cell_id,duplex\n");
	for (int i = 0; i < S.ncells && o + 120 < n; i++) {
		const struct cell *c = &S.cells[i];
		char pl[12] = "", pci[8], tac[12] = "", id[12] = "";
		if (c->sib1 && c->si.nplmn && !S.hide_ids)
			snprintf(pl, sizeof(pl), "%03d%0*d", c->si.plmn[0].mcc, c->si.plmn[0].mnc_digits, c->si.plmn[0].mnc);
		if (c->sib1 && !S.hide_ids) snprintf(tac, sizeof(tac), "%u", c->si.tac), snprintf(id, sizeof(id), "%u", c->si.cell_id);
		if (S.hide_ids) snprintf(pci, sizeof(pci), "hidden");
		else snprintf(pci, sizeof(pci), "%d", c->pci);
		o += snprintf(buf + o, n - o, "%ld,%d,%s,%.1f,%.1f,%.0f,%d,%d,%s,%s,%s,%s\n", (long)c->khz,
			      c->sib1 && c->si.band < 64 ? c->si.band : c->band, pci, (double)c->snr_db, (double)c->signal_db,
			      (double)c->cfo_hz, c->nprb, c->ports, pl, tac, id, c->layout >= CS_TDD_NORMAL ? "TDD" : "FDD");
	}
	hakr_unlock();
	return o;
}

static void run_save(void)
{
	char *buf = malloc(4096);
	char name[20] = "";
	int n;
	if (!buf) {
		hakr_log("save: no memory");
		return;
	}
	hakr_lock();
	n = S.ncells;
	hakr_unlock();
	if (n == 0) {
		hakr_log("nothing to save: scan first");
		free(buf);
		return;
	}
	const size_t len = build_csv(buf, 4096);
	const int rc = hakr_sd_save(buf, len, name, sizeof(name));
	free(buf);
	if (rc == 0) hakr_log("saved %s (%d cells)", name, n);
	else if (rc == -ENODEV) hakr_log("SD: no card (FAT) found");
	else hakr_log("SD: write failed");
}

static void scan_task(void *arg)
{
	(void)arg;
	int32_t ppb = 0;
	g_stored = board_xtal_load(&ppb) == 0;
	/* The big scan buffers first: they need contiguous memory, which the radio start-up fragments. */
	int rc = scan_init();
	if (rc == 0) rc = esp_sdr_set_freq_corr_ppb(ppb);
	if (rc == 0) rc = esp_sdr_init();
	if (rc == 0) rc = esp_sdr_rx_set_lpf(0);
	if (rc == 0) rc = esp_sdr_rx_set_gain(40);
	hakr_lock();
	S.init_done = true;
	S.ready = rc == 0;
	S.xtal_ppb = ppb;
	S.xtal_known = g_stored;
	hakr_unlock();
	if (rc != 0) hakr_log("start failed %d free %u", rc, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
	else hakr_log("radio ready, heap %u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
	for (;;) {
		struct hakr_cmd c;
		if (xQueueReceive(cmdq, &c, portMAX_DELAY) != pdTRUE || rc != 0) continue;
		scan_cancel = false;
		switch (c.type) {
		case HC_SCAN: run_scan(c.a); break;
		case HC_LOCK: run_lock((int32_t)c.a, c.b); break;
		case HC_XTAL: { /* a: offset in Hz measured by the lock, b: its kHz. The lock shows the residual at the current value. */
			const int32_t cur = esp_sdr_get_freq_corr_ppb();
			const int32_t np = cur - (int32_t)((int64_t)c.a * 1000000 / (c.b ? c.b : 1));
			if (labs(np) > SCAN_XTAL_MAX_PPB) {
				hakr_log("crystal %ld ppb: out of range", (long)np);
				break;
			}
			(void)esp_sdr_set_freq_corr_ppb(np);
			g_stored = board_xtal_store(np) == 0;
			hakr_lock();
			S.xtal_ppb = np;
			S.xtal_known = g_stored;
			S.rev++;
			hakr_unlock();
			hakr_log("crystal %ld ppb %s: rescan", (long)np, g_stored ? "saved" : "NOT saved");
			break;
		}
		case HC_SAVE: run_save(); break;
		case HC_SWEEP:
			hakr_sweep_run(c.a);
			(void)esp_sdr_rx_set_gain(40);
			break;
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
void hakr_stop(void)
{
	S.sw.run = false;
	scan_cancel = S.mode != HM_IDLE;
}
void hakr_attach_toggle(void) {} /* the scan image has no lab link */

int hakr_init(void)
{
	hakr_model_init();
	cmdq = xQueueCreate(4, sizeof(struct hakr_cmd));
	if (!cmdq) return -1;
	scan_set_listener(on_event);
	S.screen = HS_SPLASH;
	if (xTaskCreatePinnedToCore(scan_task, "scan", 16384, NULL, 5, NULL, SCAN_CORE) != pdPASS) return -1;
	return 0;
}
