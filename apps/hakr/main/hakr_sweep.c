/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* LittleHakr sweep engine (hakr_sweep.h). One frame: for each 14 MHz step, tune, capture 1 ms of raw I/Q and keep
 * the strongest of a few 256-point FFTs per bin (short Wi-Fi and Bluetooth bursts would be averaged away). */
#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <esp_sdr/esp_sdr.h>

#include "esp_timer.h"

#include "hakr_priv.h"
#include "sdr_os.h"

extern int32_t esp_sdr_fofs_khz; /* esp_sdr_priv.h: kHz on top of the whole-MHz tune */

#define NFFT 256
#define USED (NFFT * SW_STEP_MHZ / 16)	/* 224 bins around the centre */
#define SEGS 8
#define BURST 16380U

const struct sw_band sw_bands[] = {
	{"2.4 GHz Wi-Fi + Bluetooth", 2400, 2484},
	{"phone uplink B2/25", 1850, 1915},
	{"phone uplink B7/41", 2500, 2570},
};
const int sw_nbands = sizeof(sw_bands) / sizeof(sw_bands[0]);

struct work {
	float win[NFFT], tw[NFFT]; /* tw: NFFT/2 (cos, -sin) pairs */
	float x[2 * NFFT], pw[NFFT];
	float col[SW_COLS], sorted[SW_COLS];
};
_Static_assert(sizeof(struct work) <= 8192 && SW_ROWS * SW_COLS / 2 <= 8192, "scan_scratch is 8 KB");

static void fft(struct work *w)
{
	float *x = w->x;
	for (int i = 1, j = 0; i < NFFT; i++) {
		int bit = NFFT >> 1;
		for (; j & bit; bit >>= 1) j ^= bit;
		j ^= bit;
		if (i < j) {
			float t = x[2 * i];
			x[2 * i] = x[2 * j], x[2 * j] = t;
			t = x[2 * i + 1];
			x[2 * i + 1] = x[2 * j + 1], x[2 * j + 1] = t;
		}
	}
	for (int len = 2; len <= NFFT; len <<= 1) {
		const int half = len >> 1, stride = NFFT / len;
		for (int i = 0; i < NFFT; i += len)
			for (int k = 0; k < half; k++) {
				const float c = w->tw[2 * k * stride], s = w->tw[2 * k * stride + 1];
				float *a = &x[2 * (i + k)], *b = &x[2 * (i + k + half)];
				const float re = b[0] * c - b[1] * s, im = b[0] * s + b[1] * c;
				b[0] = a[0] - re, b[1] = a[1] - im;
				a[0] += re, a[1] += im;
			}
	}
}

/* Strongest power per bin over `captures` bursts at mhz, into w->pw. 0 or -1. */
static int step_power(struct work *w, int mhz, int captures)
{
	const int rc = esp_sdr_set_freq((uint32_t)mhz);
	if (rc != 0 && rc != -ERANGE) return -1;
	sdr_sleep_ms(1);
	memset(w->pw, 0, sizeof(w->pw));
	for (int n = 0; n < captures; n++) {
		struct esp_sdr_rx_burst b;
		if (esp_sdr_rx_capture_at(ESP_SDR_RATE_16MSPS, BURST, &b, 0, 0, NULL) != 0) return -1;
		for (int s = 0; s < SEGS; s++) {
			const uint32_t *p = b.words + s * ((BURST - NFFT) / (SEGS - 1));
			float mi = 0, mq = 0;
			for (int i = 0; i < NFFT; i++) mi += esp_sdr_rx_i(p[i]), mq += esp_sdr_rx_q(p[i]);
			mi /= NFFT, mq /= NFFT;
			for (int i = 0; i < NFFT; i++) {
				w->x[2 * i] = ((float)esp_sdr_rx_i(p[i]) - mi) * w->win[i];
				w->x[2 * i + 1] = ((float)esp_sdr_rx_q(p[i]) - mq) * w->win[i];
			}
			fft(w);
			for (int i = 0; i < NFFT; i++) {
				const float v = w->x[2 * i] * w->x[2 * i] + w->x[2 * i + 1] * w->x[2 * i + 1];
				if (v > w->pw[i]) w->pw[i] = v;
			}
		}
	}
	/* The receiver's own leak at the centre frequency: fill it from the neighbours. */
	const float fill = 0.5f * (w->pw[4] + w->pw[NFFT - 4]);
	for (int k = -3; k <= 3; k++) w->pw[(k + NFFT) % NFFT] = fill;
	return 0;
}

static int cmp_f(const void *a, const void *b)
{
	const float d = *(const float *)a - *(const float *)b;
	return d < 0 ? -1 : d > 0 ? 1 : 0;
}

void hakr_sweep_run(int gen)
{
	/* No allocations: the idle scanner's two buffers (same task, so no scan can run meanwhile). */
	struct work *w = (struct work *)scan_scratch(0);
	uint8_t *hist = (uint8_t *)scan_scratch(1);
	hakr_lock();
	struct hakr_sweep *sw = &S.sw;
	if (gen != sw->gen || !sw->run) {
		hakr_unlock();
		return;
	}
	memset(hist, 0, SW_ROWS * SW_COLS / 2);
	sw->hist = hist, sw->head = 0, sw->filled = 0;
	S.mode = HM_SWEEP;
	S.rev++;
	hakr_unlock();
	for (int i = 0; i < NFFT; i++) w->win[i] = 0.5f - 0.5f * cosf(2.0f * (float)M_PI * i / NFFT);
	for (int k = 0; k < NFFT / 2; k++) {
		w->tw[2 * k] = cosf(2.0f * (float)M_PI * k / NFFT);
		w->tw[2 * k + 1] = -sinf(2.0f * (float)M_PI * k / NFFT);
	}
	esp_sdr_fofs_khz = 0;
	int gain = -100, band = -1, fails = 0;
	float floor_db = 0;
	bool have_floor = false;
	int64_t drawn = 0;
	while (sw->run && sw->gen == gen && !scan_cancel) {
		if (gain != sw->gain) gain = sw->gain, esp_sdr_rx_set_gain(gain), have_floor = false;
		if (band != sw->band) band = sw->band, have_floor = false;
		const struct sw_band *b = &sw_bands[band];
		const bool lock = sw->lock;
		const int steps = sw_steps(b), bins = steps * USED;
		float peak = -200;
		int peak_mhz = b->lo;
		for (int c = 0; c < SW_COLS; c++) w->col[c] = -200;
		for (int s = 0; s < (lock ? 1 : steps); s++) {
			/* locked: tune 3 MHz low, so the chosen signal is not under the centre leak we blank */
			const int mhz = lock ? sw->lock_mhz - 3 : b->lo + SW_STEP_MHZ / 2 + s * SW_STEP_MHZ;
			if (step_power(w, mhz, lock ? 6 : 1) != 0) {
				fails++;
				continue;
			}
			fails = 0;
			for (int k = 0; k < USED; k++) {
				const int off = k - USED / 2; /* bins from the centre, 62.5 kHz each */
				const float db = 10.0f * log10f(w->pw[(off + NFFT) % NFFT] + 1.0f);
				if (db > peak) peak = db, peak_mhz = mhz + (int)lroundf(off / 16.0f);
				if (!lock) {
					const int c = (s * USED + k) * SW_COLS / bins;
					if (db > w->col[c]) w->col[c] = db;
				} else {
					const int c = k * SW_COLS / USED; /* locked: the one step fills the screen */
					if (db > w->col[c]) w->col[c] = db;
				}
			}
		}
		if (fails > 20) {
			hakr_log("sweep: the radio does not capture");
			break;
		}
		if (!lock) {
			/* Noise floor: the quiet quarter of the band. Kept while locked (one busy channel is all signal). */
			memcpy(w->sorted, w->col, sizeof(w->col));
			qsort(w->sorted, SW_COLS, sizeof(float), cmp_f);
			const float q = w->sorted[SW_COLS / 4];
			floor_db = have_floor ? floor_db * 0.9f + q * 0.1f : q;
			have_floor = true;
		} else if (!have_floor) {
			floor_db = peak - 25.0f, have_floor = true;
		}
		const int meter = (int)fmaxf(0.0f, fminf(100.0f, (peak - floor_db - 8.0f) * 100.0f / 40.0f));
		hakr_lock();
		if (sw->gen == gen) {
			sw->head = (sw->head + 1) % SW_ROWS;
			if (sw->filled < SW_ROWS) sw->filled++;
			uint8_t *row = hist + sw->head * (SW_COLS / 2);
			for (int c = 0; c < SW_COLS; c++) {
				const float v = (w->col[c] - floor_db - 6.0f) * 255.0f / 40.0f;
				sw->line[c] = (uint8_t)fmaxf(0.0f, fminf(255.0f, v));
				const uint8_t n = sw->line[c] >> 4;
				row[c / 2] = c & 1 ? (uint8_t)((row[c / 2] & 0x0f) | n << 4) : n;
			}
			/* fast up, slow down: a burst stays visible */
			sw->meter = meter > sw->meter ? (uint8_t)meter : (uint8_t)((sw->meter * 7 + meter) / 8);
			if (meter > 10) sw->peak_mhz = peak_mhz;
			sw->seq++;
			const int64_t now = esp_timer_get_time();
			if (now - drawn > 150000) drawn = now, S.rev++; /* text front ends: a slower redraw */
		}
		hakr_unlock();
		vTaskDelay(1); /* let the idle task run */
	}
	hakr_lock();
	if (sw->hist == hist) sw->hist = NULL;
	S.mode = HM_IDLE;
	S.rev++;
	hakr_unlock();
}
