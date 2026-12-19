/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* LittleHakr screens: key handling and the text grid both front ends draw (hakr.h). */
#include <math.h>
#include <stdio.h>
#include <string.h>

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
	footer(g, small ? "s scan l lock x stop h ids ?" : "s:scan l:lock x:stop h:hide ids t:test ?:help");
}

static void compose_menu(struct hakr_grid *g)
{
	title(g, "BANDS");
	put(g, 1, 0, A_DIM, "pick a band to scan (1-%d, Enter)", hakr_npresets);
	for (int i = 0; i < hakr_npresets && 3 + i < g->rows - 1; i++)
		put(g, 3 + i, 0, A_NORM | (i == S.menu_sel ? A_INV : 0), "%c%d %s", i == S.menu_sel ? '>' : ' ', i + 1,
		    hakr_presets[i].name);
	footer(g, "up/down Enter  Esc back");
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
	footer(g, "x/Esc stop  h hide ids");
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
		"s   pick a band, scan", "l   lock selected cell", "x   stop scan or lock", "h   hide cell IDs (filming)",
		"t   self test", "up/down  j/k  move", "w   terminal width", "q   plain lte> shell", "?   this help",
		"receive only, no transmit",
	};
	for (int i = 0; i < (int)(sizeof(h) / sizeof(h[0])) && 2 + i < g->rows - 1; i++) put(g, 2 + i, 1, A_NORM, "%s", h[i]);
	footer(g, "any key: back");
}

bool hakr_compose(struct hakr_grid *g, int fe)
{
	hakr_lock();
	const bool changed = S.rev != drawn_rev[fe] || g->cols != drawn_cols[fe] || g->rows != drawn_rows[fe];
	drawn_rev[fe] = S.rev;
	drawn_cols[fe] = g->cols;
	drawn_rows[fe] = g->rows;
	for (int r = 0; r < g->rows; r++) {
		memset(g->ch[r], ' ', (size_t)g->cols);
		g->ch[r][g->cols] = 0;
		memset(g->at[r], A_NORM, (size_t)g->cols);
	}
	switch (S.screen) {
	case HS_LIST: compose_list(g); break;
	case HS_MENU: compose_menu(g); break;
	case HS_LOCK: compose_lock(g); break;
	case HS_HELP: compose_help(g); break;
	case HS_ATTACH: compose_attach(g); break;
	}
	hakr_unlock();
	return changed;
}

void hakr_key(int key)
{
	hakr_lock();
	S.rev++;
	switch (S.screen) {
	case HS_ATTACH:
		if (key == 'a') hakr_attach_toggle();
		else if (key == 'x') hakr_stop();
		else if (key == 'q') hakr_request_shell();
		break;
	case HS_HELP:
		S.screen = HS_LIST;
		break;
	case HS_MENU:
		if (key == HK_UP || key == 'k') S.menu_sel = S.menu_sel > 0 ? S.menu_sel - 1 : 0;
		else if (key == HK_DOWN || key == 'j') S.menu_sel = S.menu_sel < hakr_npresets - 1 ? S.menu_sel + 1 : S.menu_sel;
		else if (key >= '1' && key < '1' + hakr_npresets) S.menu_sel = key - '1', key = HK_ENTER;
		if (key == HK_ENTER) {
			if (S.mode == HM_IDLE) hakr_send(HC_SCAN, S.menu_sel, 0);
			else hakr_log("busy: press x to stop first");
			S.screen = HS_LIST;
		} else if (key == HK_ESC || key == 'q') {
			S.screen = HS_LIST;
		}
		break;
	case HS_LOCK:
		if (key == 'h') S.hide_ids = !S.hide_ids;
		else if (key == 'x' || key == HK_ESC || key == 'q') {
			hakr_stop();
			S.screen = HS_LIST;
		}
		break;
	case HS_LIST:
		if (key == HK_UP || key == 'k') S.sel = S.sel > 0 ? S.sel - 1 : 0;
		else if (key == HK_DOWN || key == 'j') S.sel = S.sel < S.ncells - 1 ? S.sel + 1 : S.sel;
		else if (key == 's') S.screen = HS_MENU;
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
