/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* LittleHakr: receive-only LTE cell scanner with a full-screen UI. The scan is apps/cell_scan's; the UI is one model
 * (hakr_core.c, hakr_screen.c) drawn by the ANSI terminal front end (hakr_term.c, any USB serial terminal app) and,
 * on the Cardputer, the LCD front end. The terminal UI hands the console back to the plain "lte>" shell with `q`;
 * the shell's `ui` command returns to it. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "esp_idf_version.h"
#include "esp_system.h"

#include <esp_sdr/esp_sdr.h>

#include "board_xtal.h"
#include "hakr_lcd.h"
#include "hakr_priv.h"
#include "hakr_term.h"
#include "lab_shell.h"
#include "sdr_os.h"

#define P sdr_console_printf
#define UI_CORE 0

static const char build_stamp[] = LTE_BUILD_STAMP;
static volatile bool leave_shell;

#ifndef CONFIG_HAKR_TX
static int32_t mhz_to_khz(const char *s) { return (int32_t)lroundf(strtof(s, NULL) * 10.0f) * 100; }
#endif

/* Plain shell commands (the same as apps/cell_scan, through the UI's scan task) plus `ui`. */
static bool run(char **w, int n)
{
	if (!strcmp(w[0], "ui")) {
		hakr_shell_clear();
		leave_shell = true;
#ifndef CONFIG_HAKR_TX
	} else if (!strcmp(w[0], "scan") && n <= 2) {
		const int p = n == 2 ? atoi(w[1]) : 0; /* the UI band menu number minus 1; 0: all */
		P("scan: %s\n", hakr_send(HC_SCAN, p, 0) == 0 ? "started (`scan N`: band menu entry N-1; `ui` shows progress)" : "busy");
	} else if (!strcmp(w[0], "lock") && n >= 2) {
		P("lock: %s\n", hakr_send(HC_LOCK, (int)mhz_to_khz(w[1]), n == 3 ? atoi(w[2]) : -1) == 0 ? "started" : "busy");
	} else if (!strcmp(w[0], "stop")) {
		scan_cancel = true;
	} else if (!strcmp(w[0], "selftest")) {
		hakr_send(HC_SELFTEST, 0, 0);
	} else if (!strcmp(w[0], "gain") && n == 2) {
		P("gain %s: %d\n", w[1], esp_sdr_rx_set_gain(atoi(w[1])));
	} else if (!strcmp(w[0], "ppb") && n == 2) {
		P("ppb %s: %d\n", w[1], esp_sdr_set_freq_corr_ppb(atoi(w[1])));
#else
	} else if (!strcmp(w[0], "attach")) {
		hakr_attach_toggle();
	} else if (!strcmp(w[0], "detach") || !strcmp(w[0], "stop")) {
		hakr_stop();
#endif
	} else if (!strcmp(w[0], "heap")) {
		P("heap int_free=%u int_min=%u\n", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
		  (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
	} else {
		return false;
	}
	return true;
}

#ifdef CONFIG_HAKR_TX
int hakr_lab_sim_install(const char *hex, size_t len);
bool hakr_lab_sim_loaded(void);
const char *hakr_lab_sim_clear(void);
#define SIM_INSTALL hakr_lab_sim_install
#define SIM_LOADED hakr_lab_sim_loaded
#define SIM_CLEAR hakr_lab_sim_clear
#else
static int no_sim(const char *hex, size_t len) { (void)hex; (void)len; return -1; }
static bool sim_none(void) { return false; }
static const char *sim_clear(void) { return "no SIM in this firmware"; }
#define SIM_INSTALL no_sim
#define SIM_LOADED sim_none
#define SIM_CLEAR sim_clear
#endif

static void ui_task(void *arg)
{
	(void)arg;
	static const struct lab_shell shell = {build_stamp, SIM_INSTALL, SIM_LOADED, SIM_CLEAR, run};
	for (;;) {
		hakr_term_run(); /* until `q` */
		P("littlehakr %s idf %s: plain shell, `ui` returns to the full-screen UI\n", build_stamp, IDF_VER);
		leave_shell = false;
		lab_shell_loop(&shell, &leave_shell);
	}
}

void app_main(void)
{
	sdr_os_init();
	esp_log_set_vprintf(sdr_console_vprintf);
	if (hakr_init() != 0) {
		P("littlehakr: could not start (%s)\n", build_stamp);
		return;
	}
	/* The radio and the scanner take their memory first: the UI tasks and drivers get what is left. */
	for (int i = 0; i < 200 && !S.init_done; i++) vTaskDelay(pdMS_TO_TICKS(50));
#ifdef CONFIG_HAKR_CARDPUTER_ADV
	hakr_lcd_start();
#endif
	if (xTaskCreatePinnedToCore(ui_task, "ui", 5120, NULL, 4, NULL, UI_CORE) != pdPASS)
		P("littlehakr: no memory for the UI task\n");
}
