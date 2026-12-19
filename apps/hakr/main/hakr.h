/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* LittleHakr: one UI model (hakr_core.c, hakr_screen.c) with two front ends that draw the same text grid:
 * the Cardputer LCD (hakr_lcd.cpp) and an ANSI terminal over the USB console (hakr_term.c, for a phone). */
#ifndef HAKR_H_
#define HAKR_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "scan.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- text grid: what every front end draws ---- */
enum { HAKR_COLS_MAX = 64, HAKR_ROWS_MAX = 24 };
enum hakr_attr { A_NORM, A_DIM, A_ACC, A_GOOD, A_WARN, A_BAD, A_INV = 0x80 }; /* A_INV: or'ed, inverse video */

struct hakr_grid {
	int cols, rows;			/* set by the front end before hakr_compose() */
	char ch[HAKR_ROWS_MAX][HAKR_COLS_MAX + 1];
	uint8_t at[HAKR_ROWS_MAX][HAKR_COLS_MAX];
};

/* ---- keys: ASCII for characters, these for the rest ---- */
enum hakr_key {
	HK_NONE = 0,
	HK_UP = 0x101, HK_DOWN, HK_LEFT, HK_RIGHT, HK_ENTER, HK_ESC, HK_BACKSPACE,
};

/* Start the scan task (core 1) and the model. Call once, after the radio library's OS layer is up. */
int hakr_init(void);
/* A front end reports a key. Any task. */
void hakr_key(int key);
/* Fill g (cols and rows set) with the current screen. Returns true when it changed since the last call that
 * returned true for this front end id (0 or 1), so a front end can skip redraws. */
bool hakr_compose(struct hakr_grid *g, int front_end);
/* Take the console for the terminal UI: log text goes to the on-screen log, not the USB console. */
void hakr_grab_console(bool on);
/* The UI asks to leave to the plain "lte>" shell (terminal front end only). True once requested. */
bool hakr_shell_requested(void);
void hakr_shell_clear(void);

#ifdef __cplusplus
}
#endif
#endif /* HAKR_H_ */
