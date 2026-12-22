/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* LittleHakr screens: key handling and the text grid both front ends draw (hakr.h). */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "esp_timer.h"

#include "hakr_priv.h"

static uint32_t drawn_rev[2] = {~0u, ~0u};
static int drawn_cols[2], drawn_rows[2];

static void put(struct hakr_grid *g, int row, int col, uint8_t at, const char *fmt, ...)
{
	char t[HAKR_COLS_MAX * 2];
	va_list ap;
	if (row < 0 || row >= g->rows) return;
	va_start(ap, fmt);
	vsnprintf(t, sizeof(t), fmt, ap);
	va_end(ap);
	for (int i = 0; t[i] && col + i < g->cols; i++) {
		if (col + i < 0) continue;
		g->ch[row][col + i] = t[i];
		g->at[row][col + i] = at;
	}
}

static void fill(struct hakr_grid *g, int row, uint8_t at)
{
	if (row < 0 || row >= g->rows) return;
	for (int i = 0; i < g->cols; i++) g->at[row][i] = at;
}

static int band_of(const struct cell *c) { return c->sib1 && c->si.band < 64 ? c->si.band : c->band; }

static void plmn_str(const struct cell *c, char *s, size_t n, bool hide)
{
	if (!c->sib1 || !c->si.nplmn) snprintf(s, n, "--");
	else if (hide) snprintf(s, n, "***/**");
	else snprintf(s, n, "%03d/%0*d", c->si.plmn[0].mcc, c->si.plmn[0].mnc_digits, c->si.plmn[0].mnc);
}

static uint8_t snr_attr(float snr) { return snr >= 10 ? A_GOOD : snr >= 4 ? A_WARN : A_BAD; }

static void bar(char *s, int width, float snr)
{
	const int k = (int)fmaxf(0.0f, fminf((float)width, snr * (float)width / 20.0f));
	for (int i = 0; i < width; i++) s[i] = i < k ? '#' : '.';
	s[width] = 0;
}

static void title(struct hakr_grid *g, const char *state)
{
	fill(g, 0, A_INV | A_ACC);
	put(g, 0, 0, A_INV | A_ACC, " LITTLEHAKR");
	put(g, 0, g->cols - (int)strlen(state) - 1, A_INV | A_ACC, "%s", state);
}

static void footer(struct hakr_grid *g, const char *hints)
{
	fill(g, g->rows - 1, A_INV | A_DIM);
	put(g, g->rows - 1, 0, A_INV | A_DIM, " %s", hints);
}

static void logs(struct hakr_grid *g, int first, int n)
{
	for (int i = 0; i < n; i++) put(g, first + i, 0, A_DIM, "%s", S.log[HAKR_LOG_LINES - n + i]);
}


/* ---- splash and home menu ---- */
#define SPLASH_MS 4000

static const char *const big[4][5] = {
	{"#...#", "#...#", "#####", "#...#", "#...#"}, /* H */
	{".###.", "#...#", "#####", "#...#", "#...#"}, /* A */
	{"#...#", "#..#.", "###..", "#..#.", "#...#"}, /* K */
	{"####.", "#...#", "####.", "#..#.", "#...#"}, /* R */
};

static void compose_splash(struct hakr_grid *g, int ms)
{
	const int oy = g->rows > 16 ? (g->rows - 16) / 2 : 0;
	const int w = g->cols < 40 ? g->cols : 40;
	/* a signal wave that scrolls */
	static const char lv[] = " .:-=+*#";
	char wave[HAKR_COLS_MAX + 1];
	for (int i = 0; i < w; i++) {
		const float a = sinf((float)i * 0.45f - (float)ms * 0.012f) * sinf((float)i * 0.11f + (float)ms * 0.003f);
		wave[i] = lv[(int)((a * 0.5f + 0.5f) * 7.0f)];
	}
	wave[w] = 0;
	put(g, oy + 1, (g->cols - w) / 2, A_DIM, "%s", wave);
	put(g, oy + 3, (g->cols - 11) / 2, A_ACC, "L I T T L E");
	const int shown = ms / 450 > 4 ? 4 : ms / 450;
	const int x0 = (g->cols - 23) / 2;
	for (int l = 0; l < shown; l++)
		for (int r = 0; r < 5; r++)
			for (int c = 0; c < 5; c++)
				if (big[l][r][c] == '#') {
					g->ch[oy + 4 + r][x0 + l * 6 + c] = '#';
					g->at[oy + 4 + r][x0 + l * 6 + c] = A_INV | A_ACC;
				}
	put(g, oy + 10, (g->cols - 30) / 2, A_NORM, "LTE tower scanner for ESP32-S3");
#ifdef CONFIG_HAKR_TX
	put(g, oy + 11, (g->cols - 22) / 2, A_BAD, "LAB IMAGE: TRANSMITS");
#else
	put(g, oy + 11, (g->cols - 12) / 2, A_GOOD, "RECEIVE ONLY");
#endif
	put(g, oy + 13, (g->cols - 28) / 2, A_DIM, "%s", "check local rules before use");
	const int bw = w - 4, k = bw * (ms > SPLASH_MS ? SPLASH_MS : ms) / SPLASH_MS;
	char b[HAKR_COLS_MAX + 1];
	for (int i = 0; i < bw; i++) b[i] = i < k ? '=' : '-';
	b[bw] = 0;
	put(g, oy + 14, (g->cols - bw) / 2, A_ACC, "%s", b);
	put(g, g->rows - 1, 0, A_DIM, " any key: skip");
}

enum home_item { HI_VISION, HI_FIND, HI_PHONE, HI_SCAN, HI_CELLS, HI_LOCK, HI_SAVE, HI_TEST, HI_HIDE, HI_HELP, HI_ATTACH };
#ifdef CONFIG_HAKR_TX
static const enum home_item home_items[] = {HI_ATTACH, HI_HIDE, HI_HELP};
#else
static const enum home_item home_items[] = {HI_VISION, HI_FIND, HI_PHONE, HI_SCAN, HI_CELLS,
					  HI_LOCK,   HI_SAVE, HI_TEST,  HI_HIDE, HI_HELP};
#endif
#define HOME_N ((int)(sizeof(home_items) / sizeof(home_items[0])))

static void home_label(enum home_item it, char *t, size_t n)
{
	switch (it) {
	case HI_VISION: snprintf(t, n, "Radio Vision (Wi-Fi/BT)"); break;
	case HI_FIND: snprintf(t, n, "Signal Finder"); break;
	case HI_PHONE: snprintf(t, n, "My Phone (uplink)"); break;
	case HI_SCAN: snprintf(t, n, "Scan for towers"); break;
	case HI_CELLS: snprintf(t, n, "Cell list (%d)", S.ncells); break;
	case HI_LOCK: snprintf(t, n, "Lock on selected cell"); break;
	case HI_SAVE: snprintf(t, n, "Save session to SD"); break;
	case HI_TEST: snprintf(t, n, "Self test"); break;
	case HI_HIDE: snprintf(t, n, "Hide IDs: %s", S.hide_ids ? "ON" : "off"); break;
	case HI_HELP: snprintf(t, n, "Help and keys"); break;
	case HI_ATTACH: snprintf(t, n, "Lab link (TRANSMITS)"); break;
	}
}

static void compose_home(struct hakr_grid *g)
{
	title(g, !S.ready ? "STARTING" : S.mode == HM_SCAN ? "SCANNING" : S.mode == HM_LOCK ? "LOCKED" : S.mode == HM_BUSY ? "TEST" : S.mode == HM_SWEEP ? "LIVE" : "READY");
	put(g, 1, 0, A_DIM, "%s", S.ncells ? "last scan kept" : "pick an action");
	if (S.hide_ids) put(g, 1, g->cols - 10, A_WARN, "IDs HIDDEN");
	for (int i = 0; i < HOME_N && 3 + i < g->rows - 2; i++) {
		char t[32];
		home_label(home_items[i], t, sizeof(t));
		put(g, 3 + i, 0, A_NORM | (i == S.home_sel ? A_INV : 0), "%c%d %-30s", i == S.home_sel ? '>' : ' ', (i + 1) % 10, t);
	}
	logs(g, g->rows - 2, 1);
	footer(g, HOME_N > 9 ? "up/down  Enter  0-9 jump" : "up/down  Enter  1-9 jump");
}

#ifndef CONFIG_HAKR_TX
/* ---- Radio Vision, My Phone, Signal Finder (hakr_sweep.c): receive only ---- */
static void sweep_start(enum hakr_screen_id screen, int band)
{
	if (!S.ready || (S.mode != HM_IDLE && S.mode != HM_SWEEP)) {
		hakr_log(S.ready ? "busy: press x to stop first" : "radio not ready");
		return;
	}
	S.sw.gen++;
	S.sw.run = true;
	S.sw.kind = screen == HS_FIND ? SW_FIND : SW_VISION;
	S.sw.band = band;
	S.sw.lock = false;
	S.sw.meter = 0;
	S.sw.peak_mhz = 0;
	S.sw.filled = 0;
	if (!S.sw.gain) S.sw.gain = 40;
	S.screen = screen;
	hakr_send(HC_SWEEP, S.sw.gen, 0);
}

static void compose_water(struct hakr_grid *g, int fe)
{
	const struct sw_band *b = &sw_bands[S.sw.band];
	const int span = sw_steps(b) * SW_STEP_MHZ;
	title(g, S.sw.band ? "MY PHONE" : "VISION");
	put(g, 1, 0, A_ACC, "%d", b->lo);
	put(g, 1, g->cols / 2 - 4, A_DIM, "%d MHz", b->lo + span / 2);
	put(g, 1, g->cols - 4, A_ACC, "%d", b->lo + span);
	if (fe != 0 && S.sw.hist) { /* text front end: newest line on top (the LCD draws pixels instead) */
		static const char lv[] = " .:-=+*#";
		for (int r = 0; r < g->rows - 3 && r < S.sw.filled; r++) {
			const uint8_t *row = S.sw.hist + ((S.sw.head - r + SW_ROWS) % SW_ROWS) * (SW_COLS / 2);
			for (int x = 0; x < g->cols; x++) {
				int v = 0;
				for (int c = x * SW_COLS / g->cols; c <= ((x + 1) * SW_COLS - 1) / g->cols; c++) {
					const int n = c & 1 ? row[c / 2] >> 4 : row[c / 2] & 0x0f;
					if (n > v) v = n;
				}
				g->ch[2 + r][x] = lv[v / 2];
				g->at[2 + r][x] = v < 4 ? A_DIM : v < 8 ? A_ACC : v < 11 ? A_GOOD : v < 14 ? A_WARN : A_BAD;
			}
		}
	}
	char f[64];
	snprintf(f, sizeof(f), "b:band  up/dn:gain %d  Del:menu", S.sw.gain);
	footer(g, f);
}

static const char *const digits[11][5] = {
	{"###", "# #", "# #", "# #", "###"}, {" # ", "## ", " # ", " # ", "###"}, {"###", "  #", "###", "#  ", "###"},
	{"###", "  #", "###", "  #", "###"}, {"# #", "# #", "###", "  #", "  #"}, {"###", "#  ", "###", "  #", "###"},
	{"###", "#  ", "###", "# #", "###"}, {"###", "  #", "  #", "  #", "  #"}, {"###", "# #", "###", "# #", "###"},
	{"###", "# #", "###", "  #", "###"}, {"# #", "  #", " # ", "#  ", "# #"}, /* 10: % */
};

static void compose_find(struct hakr_grid *g)
{
	const int m = S.sw.meter;
	const uint8_t heat = m < 35 ? A_ACC : m < 65 ? A_WARN : A_BAD;
	title(g, "FINDER");
	if (S.sw.lock) put(g, 1, 0, A_GOOD, "locked on %d MHz", S.sw.lock_mhz);
	else if (S.sw.peak_mhz) put(g, 1, 0, A_ACC, "strongest: %d MHz", S.sw.peak_mhz);
	else put(g, 1, 0, A_DIM, "listening on 2.4 GHz...");
	if (S.sw.mute) put(g, 1, g->cols - 6, A_DIM, "muted");
	const int w = g->cols - 2, k = w * m / 100;
	for (int r = 3; r <= 6; r++)
		for (int i = 0; i < w; i++) {
			g->ch[r][1 + i] = i < k ? ' ' : '.';
			g->at[r][1 + i] = i < k ? (uint8_t)(A_INV | heat) : A_DIM;
		}
	/* big percentage: up to "100%" */
	int d[4], n = 0;
	if (m >= 100) d[n++] = 1;
	if (m >= 10) d[n++] = m / 10 % 10;
	d[n++] = m % 10;
	d[n++] = 10;
	const int x0 = (g->cols - (n * 4 - 1)) / 2;
	for (int i = 0; i < n; i++)
		for (int r = 0; r < 5; r++)
			for (int c = 0; c < 3; c++)
				if (digits[d[i]][r][c] == '#') g->at[8 + r][x0 + i * 4 + c] = (uint8_t)(A_INV | heat);
	const char *word = m < 8 ? "no signal" : m < 35 ? "COLD" : m < 60 ? "WARM" : m < 80 ? "HOT" : "BURNING HOT";
	put(g, 13, (g->cols - (int)strlen(word)) / 2, heat, "%s", word);
	footer(g, S.sw.lock ? "Enter:unlock m:mute up/dn:gain Del" : "Enter:lock  m:mute  up/dn:gain  Del");
}

static void sweep_key(int key, bool back)
{
	if (back || key == 'x' || key == 'q') {
		hakr_stop();
		S.screen = HS_HOME;
	} else if (key == HK_UP && S.sw.gain < 70) {
		S.sw.gain += 4;
	} else if (key == HK_DOWN && S.sw.gain > 8) {
		S.sw.gain -= 4;
	} else if (S.screen == HS_WATER && key == 'b') {
		S.sw.band = (S.sw.band + 1) % sw_nbands;
		S.sw.filled = 0;
	} else if (S.screen == HS_FIND && key == 'm') {
		S.sw.mute = !S.sw.mute;
	} else if (S.screen == HS_FIND && key == HK_ENTER) {
		if (S.sw.lock) S.sw.lock = false;
		else if (S.sw.peak_mhz) S.sw.lock_mhz = S.sw.peak_mhz, S.sw.lock = true;
	}
}
#endif

static void home_go(enum home_item it)
{
	switch (it) {
#ifndef CONFIG_HAKR_TX
	case HI_VISION: sweep_start(HS_WATER, 0); break;
	case HI_FIND: sweep_start(HS_FIND, 0); break;
	case HI_PHONE: sweep_start(HS_WATER, 1); break;
#else
	case HI_VISION: case HI_FIND: case HI_PHONE: break;
#endif
	case HI_SCAN: S.screen = HS_MENU; break;
	case HI_CELLS: S.screen = HS_LIST; break;
	case HI_LOCK:
		if (S.ncells == 0) hakr_log("scan first, then lock a cell");
		else if (S.mode != HM_IDLE) hakr_log("busy: press x to stop first");
		else hakr_send(HC_LOCK, (int)S.cells[S.sel].khz, S.cells[S.sel].pci), S.screen = HS_LOCK;
		break;
	case HI_SAVE:
		if (S.mode != HM_IDLE) hakr_log("stop the scan first (x)");
		else hakr_send(HC_SAVE, 0, 0);
		break;
	case HI_TEST:
		if (S.mode == HM_IDLE) hakr_send(HC_SELFTEST, 0, 0), S.screen = HS_LIST;
		else hakr_log("busy: press x to stop first");
		break;
	case HI_HIDE: S.hide_ids = !S.hide_ids; break;
	case HI_HELP: S.screen = HS_HELP; break;
	case HI_ATTACH: S.screen = HS_ATTACH; break;
	}
}

static void compose_list(struct hakr_grid *g)
{
	char st[24];
	const bool small = g->rows <= 16;
	if (S.mode == HM_SCAN) {
		int pct = 0;
		if (S.preset > 0 && S.scan_hi > S.scan_lo) pct = (int)(100L * (S.cur_khz - S.scan_lo) / (S.scan_hi - S.scan_lo));
		else pct = (int)(100L * S.points / 3005);
		snprintf(st, sizeof(st), "SCAN %d%%", pct < 0 ? 0 : pct > 99 ? 99 : pct);
	} else {
		snprintf(st, sizeof(st), "%s", !S.ready ? "STARTING" : S.mode == HM_BUSY ? "TEST" : "IDLE");
	}
	title(g, st);
	if (S.mode == HM_SCAN)
		put(g, 1, 0, A_ACC, "%s %ld.%ld MHz", S.preset > 0 ? hakr_presets[S.preset].name : "all bands",
		    (long)(S.cur_khz / 1000), (long)(S.cur_khz % 1000 / 100));
	else if (S.ncells == 0)
		put(g, 1, 0, A_DIM, "no cells yet: press s to scan");
	else
		put(g, 1, 0, A_NORM, "%d cell%s  xtal %s", S.ncells, S.ncells == 1 ? "" : "s",
		    S.xtal_known ? "ok" : "not measured");
	if (S.hide_ids) put(g, 1, g->cols - 10, A_WARN, "IDs HIDDEN");
	put(g, 2, 0, A_DIM, "   MHz   B  PCI  SNR bar   PLMN");
	const int nlog = small ? 1 : 3;
	const int first = 3, last = g->rows - 2 - nlog;
	const int vis = last - first + 1;
	int top = S.sel - vis + 1;
	if (top < 0) top = 0;
	if (S.sel < top) top = S.sel;
	for (int r = 0; r < vis && top + r < S.ncells; r++) {
		const struct cell *c = &S.cells[top + r];
		char pci[8], pl[12], b[6];
		if (S.hide_ids) snprintf(pci, sizeof(pci), "###");
		else snprintf(pci, sizeof(pci), "%3d", c->pci);
		plmn_str(c, pl, sizeof(pl), S.hide_ids);
		bar(b, 5, c->snr_db);
		const uint8_t sel = top + r == S.sel ? A_INV : 0;
		put(g, first + r, 0, A_NORM | sel, "%c%6.1f B%-2d %s %4.1f %s %s", top + r == S.sel ? '>' : ' ',
		    (double)c->khz / 1000.0, band_of(c), pci, (double)c->snr_db, b, pl);
		for (int i = 21; i < 26 && i < g->cols; i++) g->at[first + r][i] = snr_attr(c->snr_db) | sel;
	}
	logs(g, g->rows - 1 - nlog, nlog);
	footer(g, small ? "s scan l lock w save Del menu" : "s:scan l:lock w:save x:stop h:ids Del:menu ?:help");
}

static void compose_menu(struct hakr_grid *g)
{
	title(g, "BANDS");
	put(g, 1, 0, A_DIM, "pick a band to scan (1-%d, Enter)", hakr_npresets);
	for (int i = 0; i < hakr_npresets && 3 + i < g->rows - 1; i++)
		put(g, 3 + i, 0, A_NORM | (i == S.menu_sel ? A_INV : 0), "%c%d %s", i == S.menu_sel ? '>' : ' ', i + 1,
		    hakr_presets[i].name);
	footer(g, "up/down Enter  Del back");
}

static void compose_lock(struct hakr_grid *g)
{
	title(g, "LOCK");
	put(g, 1, 0, A_ACC, "%ld.%ld MHz  live signal", (long)(S.lock_khz / 1000), (long)(S.lock_khz % 1000 / 100));
	if (!S.lock_have) {
		put(g, 3, 0, A_WARN, "no cell in this second");
	} else {
		const struct cell *c = &S.lock;
		char p[16], b[21], pl[12];
		plmn_str(c, pl, sizeof(pl), S.hide_ids);
		snprintf(p, sizeof(p), S.hide_ids ? "###" : "%d", c->pci);
		bar(b, g->cols > 30 ? 20 : 12, c->snr_db);
		put(g, 3, 0, A_NORM, "PCI %s  band %d  %s", p, band_of(c), c->layout >= CS_TDD_NORMAL ? "TDD" : "FDD");
		put(g, 4, 0, snr_attr(c->snr_db), "SNR %5.1f dB [%s]", (double)c->snr_db, b);
		put(g, 5, 0, A_NORM, "sig %6.1f dB rel  offset %+.0f Hz", (double)c->signal_db, (double)c->cfo_hz);
		if (c->nprb) put(g, 6, 0, A_NORM, "%g MHz  %d port%s", c->nprb == 6 ? 1.4 : c->nprb / 5.0, c->ports,
				 c->ports == 1 ? "" : "s");
		if (c->sib1) {
			char t[24];
			if (S.hide_ids) snprintf(t, sizeof(t), "TAC **** cell *****");
			else snprintf(t, sizeof(t), "TAC %u cell %u", c->si.tac, c->si.cell_id);
			put(g, 7, 0, A_NORM, "PLMN %s  %s", pl, t);
		}
	}
	static const char lv[] = " .:-=+*#";
	const int w = g->cols - 2 < HAKR_HIST ? g->cols - 2 : HAKR_HIST;
	char line[HAKR_COLS_MAX + 1];
	for (int i = 0; i < w; i++) line[i] = lv[S.hist[HAKR_HIST - w + i] * 7 / 20];
	line[w] = 0;
	put(g, g->rows - 4, 0, A_DIM, "SNR history, 1 s per column");
	put(g, g->rows - 3, 1, A_GOOD, "%s", line);
	footer(g, "x stop  c set xtal  h ids");
}

static void compose_attach(struct hakr_grid *g)
{
	static const char *const st[] = {"IDLE", "STARTING", "SIGN-IN", "ONLINE", "STOPPED"};
	const struct hakr_attach *a = &S.att;
	fill(g, 0, A_INV | A_BAD);
	put(g, 0, 0, A_INV | A_BAD, " LAB TX");
	put(g, 0, g->cols - (int)strlen(st[a->st]) - 1, A_INV | A_BAD, "%s", st[a->st]);
	put(g, 1, 0, A_BAD, "TRANSMITS: cabled lab only");
	put(g, 3, 0, A_NORM, "cell %d.%d MHz  PCI %d", a->dl_khz / 1000, a->dl_khz % 1000 / 100, a->pci);
	put(g, 4, 0, a->sim ? A_GOOD : A_WARN, "SIM  %s", a->sim ? "loaded" : "missing: q, softsim load, ui");
	put(g, 5, 0, A_NORM, "try %d  failed in a row %d  stage %d", a->attempt, a->fails, a->stage);
	if (a->st == HA_CONNECTED) {
		put(g, 6, 0, A_GOOD, "ip  %s", a->ip);
		put(g, 7, 0, A_GOOD, "dns %s", a->dns);
	}
	put(g, 8, 0, A_NORM, "links %u  bearers %u", (unsigned)a->links, (unsigned)a->bearers);
	put(g, 9, 0, A_NORM, "packets up %u  down %u", (unsigned)a->ul, (unsigned)a->dl);
	put(g, 11, 0, A_DIM, "%s", a->note);
	logs(g, g->rows - 4, g->rows > 16 ? 3 : 1);
	footer(g, a->st == HA_IDLE || a->st == HA_STOPPED ? "a attach  q shell  ? help" : "a/x detach  q shell");
}

static void compose_help(struct hakr_grid *g)
{
	title(g, "HELP");
	static const char *const h[] = {
		"Del/Esc  back to the menu", "s   pick a band, scan", "l   lock selected cell", "c   (in lock) set crystal", "w   save session to SD", "x   stop scan or lock",
		"h   hide cell IDs (filming)", "up/down  j/k  move", "W   terminal width (phone)", "q   plain lte> shell (phone)",
		"Fn+; , . /  = arrows", "Vision: b band. Finder: m mute",
	};
	for (int i = 0; i < (int)(sizeof(h) / sizeof(h[0])) && 2 + i < g->rows - 1; i++) put(g, 2 + i, 1, A_NORM, "%s", h[i]);
	footer(g, "any key: back");
}

bool hakr_compose(struct hakr_grid *g, int fe)
{
	hakr_lock();
	bool changed = S.rev != drawn_rev[fe] || g->cols != drawn_cols[fe] || g->rows != drawn_rows[fe];
	for (int r = 0; r < g->rows; r++) {
		memset(g->ch[r], ' ', (size_t)g->cols);
		g->ch[r][g->cols] = 0;
		memset(g->at[r], A_NORM, (size_t)g->cols);
	}
	bool animating = false;
	if (S.screen == HS_SPLASH) {
		const int64_t now = esp_timer_get_time();
		if (!S.splash_t0) S.splash_t0 = now;
		const int ms = (int)((now - S.splash_t0) / 1000);
		if (ms >= SPLASH_MS) S.screen = HS_HOME, S.rev++;
		else compose_splash(g, ms), animating = true;
	}
	switch (S.screen) {
	case HS_SPLASH: break;
	case HS_HOME: compose_home(g); break;
	case HS_LIST: compose_list(g); break;
#ifndef CONFIG_HAKR_TX
	case HS_WATER: compose_water(g, fe); break;
	case HS_FIND: compose_find(g); break;
#else
	case HS_WATER: case HS_FIND: break;
#endif
	case HS_MENU: compose_menu(g); break;
	case HS_LOCK: compose_lock(g); break;
	case HS_HELP: compose_help(g); break;
	case HS_ATTACH: compose_attach(g); break;
	}
	changed = changed || S.rev != drawn_rev[fe];
	drawn_rev[fe] = S.rev;
	drawn_cols[fe] = g->cols;
	drawn_rows[fe] = g->rows;
	hakr_unlock();
	return changed || animating;
}

void hakr_key(int key)
{
	hakr_lock();
	S.rev++;
	const bool back = key == HK_ESC || key == HK_BACKSPACE;
	switch (S.screen) {
	case HS_SPLASH:
		S.screen = HS_HOME;
		break;
	case HS_HOME:
		if (key == HK_UP || key == 'k') S.home_sel = S.home_sel > 0 ? S.home_sel - 1 : 0;
		else if (key == HK_DOWN || key == 'j') S.home_sel = S.home_sel < HOME_N - 1 ? S.home_sel + 1 : S.home_sel;
		else if (key >= '1' && key <= '9' && key - '1' < HOME_N) S.home_sel = key - '1', home_go(home_items[S.home_sel]);
		else if (key == '0' && HOME_N > 9) S.home_sel = 9, home_go(home_items[9]);
		else if (key == HK_ENTER) home_go(home_items[S.home_sel]);
		else if (key == '?') S.screen = HS_HELP;
		else if (key == 'h') S.hide_ids = !S.hide_ids;
		else if (key == 'q') hakr_request_shell();
		break;
	case HS_ATTACH:
		if (back) S.screen = HS_HOME;
		else if (key == 'a') hakr_attach_toggle();
		else if (key == 'x') hakr_stop();
		else if (key == 'q') hakr_request_shell();
		break;
	case HS_WATER:
	case HS_FIND:
#ifndef CONFIG_HAKR_TX
		sweep_key(key, back);
#endif
		break;
	case HS_HELP:
		S.screen = HS_HOME;
		break;
	case HS_MENU:
		if (key == HK_UP || key == 'k') S.menu_sel = S.menu_sel > 0 ? S.menu_sel - 1 : 0;
		else if (key == HK_DOWN || key == 'j') S.menu_sel = S.menu_sel < hakr_npresets - 1 ? S.menu_sel + 1 : S.menu_sel;
		else if (key >= '1' && key < '1' + hakr_npresets) S.menu_sel = key - '1', key = HK_ENTER;
		if (key == HK_ENTER) {
			if (S.mode == HM_IDLE) hakr_send(HC_SCAN, S.menu_sel, 0);
			else hakr_log("busy: press x to stop first");
			S.screen = HS_LIST;
		} else if (back || key == 'q') {
			S.screen = HS_HOME;
		}
		break;
	case HS_LOCK:
		if (key == 'h') S.hide_ids = !S.hide_ids;
		else if (key == 'c' && S.lock_have) { /* set the crystal from this cell's offset, then rescan */
			hakr_send(HC_XTAL, (int)S.lock.cfo_hz, S.lock_khz);
			hakr_stop();
			S.screen = HS_LIST;
		} else if (key == 'x' || back || key == 'q') {
			hakr_stop();
			S.screen = HS_LIST;
		}
		break;
	case HS_LIST:
		if (key == HK_UP || key == 'k') S.sel = S.sel > 0 ? S.sel - 1 : 0;
		else if (key == HK_DOWN || key == 'j') S.sel = S.sel < S.ncells - 1 ? S.sel + 1 : S.sel;
		else if (back) S.screen = HS_HOME;
		else if (key == 's') S.screen = HS_MENU;
		else if (key == 'w') hakr_send(HC_SAVE, 0, 0);
		else if (key == 'x') hakr_stop();
		else if (key == 'h') S.hide_ids = !S.hide_ids;
		else if (key == '?') S.screen = HS_HELP;
		else if (key == 'q') hakr_request_shell();
		else if ((key == 'l' || key == HK_ENTER) && S.ncells > 0) {
			if (S.mode == HM_IDLE) {
				hakr_send(HC_LOCK, (int)S.cells[S.sel].khz, S.cells[S.sel].pci);
				S.screen = HS_LOCK;
			} else {
				hakr_log("busy: press x to stop first");
			}
		} else if (key == 't') {
			if (S.mode == HM_IDLE) hakr_send(HC_SELFTEST, 0, 0);
		}
		break;
	}
	hakr_unlock();
}
