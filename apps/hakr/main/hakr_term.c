/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* LittleHakr terminal front end: the text grid as ANSI/VT100 over the USB console (any Android USB serial
 * terminal app, or a PC). No network, no web server: just a serial port. */
#include <string.h>

#include "hakr_priv.h"
#include "hakr_term.h"
#include "sdr_os.h"

static const int widths[] = {40, 52, 64};
static int wi = 1;
static const int ROWS = 22;

static const char *sgr(uint8_t at)
{
	switch (at & 0x7f) {
	case A_DIM: return (at & A_INV) ? "\x1b[0;7;90m" : "\x1b[0;90m";
	case A_ACC: return (at & A_INV) ? "\x1b[0;7;36m" : "\x1b[0;36m";
	case A_GOOD: return (at & A_INV) ? "\x1b[0;7;32m" : "\x1b[0;32m";
	case A_WARN: return (at & A_INV) ? "\x1b[0;7;33m" : "\x1b[0;33m";
	case A_BAD: return (at & A_INV) ? "\x1b[0;7;31m" : "\x1b[0;31m";
	default: return (at & A_INV) ? "\x1b[0;7m" : "\x1b[0m";
	}
}

static void draw(const struct hakr_grid *g)
{
	sdr_console_write("\x1b[H", 3);
	for (int r = 0; r < g->rows; r++) {
		int c = 0;
		while (c < g->cols) {
			int e = c + 1;
			while (e < g->cols && g->at[r][e] == g->at[r][c]) e++;
			const char *s = sgr(g->at[r][c]);
			sdr_console_write(s, strlen(s));
			sdr_console_write(&g->ch[r][c], (size_t)(e - c));
			c = e;
		}
		sdr_console_write("\x1b[0m\x1b[K", 7);
		if (r < g->rows - 1) sdr_console_write("\r\n", 2);
	}
	sdr_console_sync();
}

/* Keys from the console: printable characters, arrows (ESC [ A..D, ESC O A..D), Enter, Backspace, lone ESC. */
static int next_key(int *state)
{
	const int ch = sdr_console_getc();
	if (ch < 0) return *state == 1 ? (*state = 0, HK_ESC) : HK_NONE; /* ESC with nothing after it */
	switch (*state) {
	case 0:
		if (ch == 0x1b) return *state = 1, HK_NONE;
		if (ch == '\r' || ch == '\n') return HK_ENTER;
		if (ch == 0x7f || ch == 0x08) return HK_BACKSPACE;
		return ch >= 0x20 && ch < 0x7f ? ch : HK_NONE;
	case 1:
		*state = (ch == '[' || ch == 'O') ? 2 : 0;
		return *state ? HK_NONE : ch;
	default:
		*state = 0;
		return ch == 'A' ? HK_UP : ch == 'B' ? HK_DOWN : ch == 'C' ? HK_RIGHT : ch == 'D' ? HK_LEFT : HK_NONE;
	}
}

void hakr_term_run(void)
{
	static struct hakr_grid g;
	int state = 0;
	int64_t last = 0;
	hakr_grab_console(true);
	sdr_console_write("\x1b[?25l\x1b[2J", 10);
	while (!hakr_shell_requested()) {
		int k, got = 0;
		while ((k = next_key(&state)) != HK_NONE || state == 1) {
			if (k == HK_NONE) break;
			got = 1;
			if (k == 'W') wi = (wi + 1) % 3, sdr_console_write("\x1b[2J", 4);
			else if (k == 'R') sdr_console_write("\x1b[2J", 4);
			else hakr_key(k);
		}
		(void)got;
		g.cols = widths[wi];
		g.rows = ROWS;
		const int64_t now = esp_timer_get_time();
		if (hakr_compose(&g, 1) || now - last > 2000000) {
			draw(&g);
			last = now;
		}
		vTaskDelay(pdMS_TO_TICKS(40));
	}
	hakr_grab_console(false);
	sdr_console_write("\x1b[0m\x1b[?25h\x1b[2J\x1b[H", 17);
}
