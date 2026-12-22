/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* LittleHakr internals shared by hakr_core.c and hakr_screen.c. */
#ifndef HAKR_PRIV_H_
#define HAKR_PRIV_H_

#include <stdarg.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "hakr.h"
#include "hakr_sweep.h"

#define HAKR_LOG_LINES 6
#define HAKR_HIST 40

enum hakr_screen_id { HS_SPLASH, HS_HOME, HS_LIST, HS_MENU, HS_LOCK, HS_HELP, HS_ATTACH, HS_WATER, HS_FIND };
enum hakr_mode { HM_IDLE, HM_SCAN, HM_LOCK, HM_BUSY, HM_SWEEP };
enum hakr_cmd_type { HC_SCAN, HC_LOCK, HC_SELFTEST, HC_XTAL, HC_SAVE, HC_SWEEP };

struct hakr_cmd {
	enum hakr_cmd_type type;
	int a, b;
};

struct hakr_preset {
	const char *name;
	int32_t lo, hi;
};
extern const struct hakr_preset hakr_presets[];
extern const int hakr_npresets;

/* The lab link (LITTLEHAKR_TX build), as the library's events report it. */
enum hakr_att { HA_IDLE, HA_STARTING, HA_SIGNING_IN, HA_CONNECTED, HA_STOPPED };
struct hakr_attach {
	enum hakr_att st;
	bool sim;
	int attempt, fails, stage;
	char ip[16], dns[16], note[64];
	uint32_t ul, dl, links, bearers;
	int dl_khz, pci;
};

struct hakr_state {
	uint32_t rev;				/* bumped on every change: front ends redraw when it moves */
	enum hakr_screen_id screen;
	enum hakr_mode mode;
	volatile bool init_done;		/* the radio start-up finished (ok or not) */
	bool ready, hide_ids, xtal_known, lock_have;
	int preset, menu_sel, home_sel;
	int64_t splash_t0;			/* us, set at the first draw */
	int32_t scan_lo, scan_hi, cur_khz, lock_khz;
	int points, ncells_live, lock_t;
	int32_t xtal_ppb;
	struct cell cells[SCAN_CELLS_MAX];
	int ncells, sel;
	struct cell lock;
	uint8_t hist[HAKR_HIST];		/* lock SNR history, 0..20 */
	char log[HAKR_LOG_LINES][96];
	struct hakr_attach att;
	struct hakr_sweep sw;
};
extern struct hakr_state S;

void hakr_lock(void);
void hakr_unlock(void);
void hakr_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int hakr_send(enum hakr_cmd_type type, int a, int b);
void hakr_request_shell(void);
void hakr_model_init(void);
/* Write data to the next free /hakr/scanNNN.csv on the SD card. 0, or -ENODEV (no card) / -EIO. name gets the file name. */
int hakr_sd_save(const char *data, size_t len, char *name, size_t name_len);
/* Scan image: end the running scan or lock. Lab image: end the link. */
void hakr_stop(void);
/* Lab image: sign in to / leave the lab cell. Scan image: nothing. */
void hakr_attach_toggle(void);
/* A full-screen UI owns the console: the scan must not read keys itself (scan image). */
void hakr_console_grabbed(bool on);

#endif
