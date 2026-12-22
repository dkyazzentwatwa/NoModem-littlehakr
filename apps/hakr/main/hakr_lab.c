/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* LittleHakr lab image (LITTLEHAKR_TX=1): signs in to the lab cell with the SoftSIM and shows how far it gets.
 * THE RADIO TRANSMITS. Cabled, shielded lab, a test cell you are authorized to use, permission to transmit on
 * its frequencies. The cell comes from private/lab_cell/sdkconfig.cell (else the example cell). Same UI model
 * as the scan image; it has no scanner (the any-cell and sign-in decoders cannot share an image). */
#include <stdio.h>
#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "lte_netif.h"

#include "hakr_priv.h"

#define LAB_CORE 0

enum lab_cmd { LC_START, LC_STOP };
static QueueHandle_t q;
static esp_netif_t *netif;
static bool running;

static void on_ip(void *arg, esp_event_base_t base, int32_t id, void *data)
{
	(void)arg;
	(void)base;
	hakr_lock();
	if (id == IP_EVENT_PPP_GOT_IP) {
		const ip_event_got_ip_t *e = data;
		snprintf(S.att.ip, sizeof(S.att.ip), IPSTR, IP2STR(&e->ip_info.ip));
		S.att.st = HA_CONNECTED;
	} else if (id == IP_EVENT_PPP_LOST_IP) {
		S.att.ip[0] = 0;
		S.att.st = HA_SIGNING_IN;
	}
	S.rev++;
	hakr_unlock();
}

static void on_lte(void *arg, esp_event_base_t base, int32_t id, void *data)
{
	(void)arg;
	(void)base;
	hakr_lock();
	switch (id) {
	case LTE_EVENT_STARTED:
		S.att.st = HA_SIGNING_IN;
		snprintf(S.att.note, sizeof(S.att.note), "radio up");
		break;
	case LTE_EVENT_CONNECTING: {
		const struct lte_event_connecting *e = data;
		S.att.attempt = e->attempt;
		S.att.fails = e->fails;
		S.att.st = HA_SIGNING_IN;
		break;
	}
	case LTE_EVENT_CONNECTED: {
		const struct lte_event_connected *e = data;
		snprintf(S.att.ip, sizeof(S.att.ip), IPSTR, IP2STR(&e->ip));
		snprintf(S.att.dns, sizeof(S.att.dns), IPSTR, IP2STR(&e->dns));
		S.att.st = HA_CONNECTED;
		snprintf(S.att.note, sizeof(S.att.note), "online");
		break;
	}
	case LTE_EVENT_DISCONNECTED: {
		const struct lte_event_disconnected *e = data;
		S.att.stage = (int)e->stage;
		snprintf(S.att.note, sizeof(S.att.note), "%s", lte_ue_err_text(e->reason));
		S.att.st = e->retry ? HA_SIGNING_IN : HA_STOPPED;
		break;
	}
	case LTE_EVENT_STOPPED:
		S.att.st = HA_STOPPED;
		running = false;
		break;
	}
	S.rev++;
	hakr_unlock();
}

void hakr_attach_toggle(void)
{
	const enum lab_cmd c = running ? LC_STOP : LC_START;
	if (xQueueSend(q, &c, 0) != pdTRUE) hakr_log("busy");
}

void hakr_stop(void)
{
	const enum lab_cmd c = LC_STOP;
	if (running) (void)xQueueSend(q, &c, 0);
}

static void lab_task(void *arg)
{
	(void)arg;
	for (;;) {
		enum lab_cmd c;
		if (xQueueReceive(q, &c, pdMS_TO_TICKS(500)) == pdTRUE) {
			if (c == LC_START && !running) {
				if (!lte_netif_has_sim()) {
					hakr_log("no SIM: q, softsim load <n>, then ui");
				} else {
					hakr_log("attaching (the radio transmits)");
					const esp_err_t err = lte_netif_start(netif);
					if (err != ESP_OK) hakr_log("start failed: %s", esp_err_to_name(err));
					else running = true;
				}
			} else if (c == LC_STOP && running) {
				lte_netif_stop(netif);
			}
		}
		struct lte_netif_stats st;
		lte_netif_stats(&st);
		hakr_lock();
		S.att.sim = lte_netif_has_sim();
		S.att.ul = st.ul;
		S.att.dl = st.dl;
		S.att.links = st.links;
		S.att.bearers = st.bearers;
		S.rev++;
		hakr_unlock();
	}
}

/* SoftSIM into RAM, for the plain shell's `softsim load`. */
int hakr_lab_sim_install(const char *hex, size_t len) { return lte_netif_set_sim_profile(hex, len) == ESP_OK ? 0 : -1; }
bool hakr_lab_sim_loaded(void) { return lte_netif_has_sim(); }
const char *hakr_lab_sim_clear(void)
{
	return lte_netif_set_sim(NULL) == ESP_OK ? "SoftSIM profile empty" : "SoftSIM busy: the LTE library runs";
}

int hakr_send(enum hakr_cmd_type type, int a, int b)
{
	(void)type, (void)a, (void)b;
	return -1; /* no scanner in the lab image */
}

int hakr_init(void)
{
	hakr_model_init();
	q = xQueueCreate(4, sizeof(enum lab_cmd));
	const struct lte_netif_config config = LTE_NETIF_CONFIG_DEFAULT();
	netif = lte_netif_create(&config);
	if (!q || !netif) return -1;
	ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, on_ip, NULL));
	ESP_ERROR_CHECK(esp_event_handler_register(LTE_EVENT, ESP_EVENT_ANY_ID, on_lte, NULL));
	hakr_lock();
	S.screen = HS_SPLASH;
	S.att.dl_khz = config.tower.dl_khz;
	S.att.pci = config.tower.pci;
	S.att.st = HA_IDLE;
	S.init_done = true;
	hakr_unlock();
	hakr_log("lab image: TRANSMITS when attached");
	if (xTaskCreatePinnedToCore(lab_task, "lab", 6144, NULL, 4, NULL, LAB_CORE) != pdPASS) return -1;
	return 0;
}

void hakr_console_grabbed(bool on) { (void)on; }
