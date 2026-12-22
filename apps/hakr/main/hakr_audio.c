/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Cardputer ADV speaker: ES8311 codec on the keyboard's I2C bus, I2S BCLK G41, LRCK G43, data G42 (M5Stack's
 * pin map). Codec register values as M5Unified (MIT) sets them for this board. Beeps come faster and higher as
 * the signal gets stronger; the I2S driver exists only while the finder screen is open. */
#include <stdint.h>

#include "driver/i2s_std.h"

#include "hakr_audio.h"
#include "hakr_priv.h"

#define ES8311_ADDR 0x18
#define RATE 16000
#define CHUNK 160 /* 10 ms */

static volatile bool want;
static volatile bool running;

static void beep_task(void *arg)
{
	i2s_chan_handle_t tx = arg;
	static int16_t buf[CHUNK * 2];
	int left = 0, gap = 0, phase = 0, hz = 0;
	while (want) {
		const int m = S.sw.mute ? 0 : S.sw.meter;
		if (left == 0 && gap <= 0 && m > 4) {
			left = 4;			 /* 40 ms tone */
			hz = 500 + m * 18;
			gap = 4 + (100 - m) * 60 / 100;	 /* 40..640 ms apart */
		}
		for (int i = 0; i < CHUNK; i++) {
			int16_t v = 0;
			if (left > 0) {
				phase = (phase + hz) % RATE;
				v = phase < RATE / 2 ? 6000 : -6000;
			}
			buf[2 * i] = buf[2 * i + 1] = v;
		}
		if (left > 0) left--;
		else gap--;
		size_t done;
		i2s_channel_write(tx, buf, sizeof(buf), &done, pdMS_TO_TICKS(100));
	}
	i2s_channel_disable(tx);
	i2s_del_channel(tx);
	running = false;
	vTaskDelete(NULL);
}

static bool codec_init(i2c_master_bus_handle_t bus)
{
	static i2c_master_dev_handle_t dev;
	if (!dev) {
		const i2c_device_config_t dc = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = ES8311_ADDR,
						.scl_speed_hz = 100000};
		if (i2c_master_bus_add_device(bus, &dc, &dev) != ESP_OK) return false;
	}
	static const uint8_t init[][2] = {{0x00, 0x80}, {0x01, 0xB5}, {0x02, 0x18}, {0x0D, 0x01},
					  {0x12, 0x00}, {0x13, 0x10}, {0x32, 0xBF}, {0x37, 0x08}};
	for (int i = 0; i < (int)(sizeof(init) / sizeof(init[0])); i++)
		if (i2c_master_transmit(dev, init[i], 2, 50) != ESP_OK) return false;
	return true;
}

void hakr_beep_set(bool on, i2c_master_bus_handle_t bus)
{
	static bool failed;
	if (!on) {
		want = false;
		failed = false;
		return;
	}
	if (running || failed || !bus) {
		want = on;
		return;
	}
	i2s_chan_handle_t tx = NULL;
	i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
	cc.dma_desc_num = 3;
	cc.dma_frame_num = CHUNK;
	cc.auto_clear = true;
	const i2s_std_config_t std = {
		.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(RATE),
		.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
		.gpio_cfg = {.mclk = I2S_GPIO_UNUSED, .bclk = 41, .ws = 43, .dout = 42, .din = I2S_GPIO_UNUSED},
	};
	bool ok = i2s_new_channel(&cc, &tx, NULL) == ESP_OK;
	ok = ok && i2s_channel_init_std_mode(tx, &std) == ESP_OK && i2s_channel_enable(tx) == ESP_OK;
	ok = ok && codec_init(bus);
	if (ok) {
		want = running = true;
		ok = xTaskCreatePinnedToCore(beep_task, "beep", 2560, tx, 3, NULL, 0) == pdPASS;
		if (!ok) want = running = false;
	}
	if (!ok) {
		failed = true; /* say so once per visit, not every frame */
		if (tx) i2s_channel_disable(tx), i2s_del_channel(tx);
		hakr_log("speaker did not start");
	}
}
