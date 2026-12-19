/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* LittleHakr model shared by the scan and lab images: state, lock, on-screen log, console sink (hakr_priv.h). */
#include <stdio.h>
#include <string.h>

#include "hakr_priv.h"
#include "sdr_os.h"

struct hakr_state S;
static SemaphoreHandle_t mtx;
static portMUX_TYPE log_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool shell_req;

/* Presets for the band menu. kHz; the US names first. lo = 0: every range the radio reaches. */
const struct hakr_preset hakr_presets[] = {
	{"ALL bands (~7 min)", 0, 0},
	{"B2/25 PCS 1930-1990", 1930000, 1990000},
	{"B4/66 AWS 2110-2200", 2110000, 2200000},
	{"B1 2110-2170", 2110000, 2170000},
	{"B3 1840-1880", 1840000, 1880000},
	{"B7/41 2620-2690", 2620000, 2690000},
	{"B30 2350-2360", 2350000, 2360000},
};
const int hakr_npresets = sizeof(hakr_presets) / sizeof(hakr_presets[0]);

void hakr_lock(void) { xSemaphoreTake(mtx, portMAX_DELAY); }
void hakr_unlock(void) { xSemaphoreGive(mtx); }

void hakr_log(const char *fmt, ...)
{
	char line[96];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	portENTER_CRITICAL(&log_mux);
	memmove(S.log[0], S.log[1], sizeof(S.log) - sizeof(S.log[0]));
	strlcpy(S.log[HAKR_LOG_LINES - 1], line, sizeof(S.log[0]));
	S.rev++;
	portEXIT_CRITICAL(&log_mux);
}

/* printf sink: collects text into lines. May run on any task and from the log hook. */
static void sink(const char *buf, size_t len)
{
	static char cur[96];
	static size_t at;
	for (size_t i = 0; i < len; i++) {
		const char c = buf[i];
		if (c == '\r') continue;
		if (c == '\n') {
			cur[at] = 0;
			if (at) hakr_log("%s", cur);
			at = 0;
		} else if (c >= 0x20 && at < sizeof(cur) - 1) {
			cur[at++] = c;
		}
	}
}

void hakr_grab_console(bool on)
{
	hakr_console_grabbed(on);
	sdr_console_set_sink(on ? sink : NULL);
}

bool hakr_shell_requested(void) { return shell_req; }
void hakr_shell_clear(void) { shell_req = false; }
void hakr_request_shell(void) { shell_req = true; }

void hakr_model_init(void)
{
	mtx = xSemaphoreCreateMutex();
}
