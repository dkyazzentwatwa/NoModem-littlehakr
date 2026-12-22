/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* LittleHakr Cardputer ADV front end: the text grid on the 240x135 ST7789 and keys from the TCA8418 keyboard.
 * Pins from M5Stack's Cardputer-Adv pin map: LCD BL G38, RST G33, DC G34, MOSI G35, SCK G36, CS G37;
 * keyboard TCA8418 on I2C SDA G8, SCL G9 (polled, the INT line is not used). Key layout: M5Stack's M5Cardputer
 * library (MIT), re-implemented here. */
#include <string.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/spi_master.h"
#include "hakr_audio.h"
#include "sdkconfig.h"

#include "hakr_font5x7.h"
#include "hakr_lcd.h"
#include "hakr_priv.h"

#define PIN_BL 38
#define PIN_RST 33
#define PIN_DC 34
#define PIN_MOSI 35
#define PIN_SCK 36
#define PIN_CS 37
#define PIN_SDA 8
#define PIN_SCL 9
#define TCA_ADDR 0x34

enum { CELL_W = 6, CELL_H = 8, LCD_W = 240, LCD_H = 135, COLS = LCD_W / CELL_W, ROWS = LCD_H / CELL_H };

static spi_device_handle_t spi;
static i2c_master_dev_handle_t kbd;
static i2c_master_bus_handle_t i2c_bus;
/* one text row of pixels; the waterfall draws through it too */
static uint8_t line[LCD_W * CELL_H * 2];

static void lcd_cmd(uint8_t c, const uint8_t *d, size_t n)
{
	spi_transaction_t t = {.length = 8, .tx_buffer = &c, .user = (void *)0};
	spi_device_polling_transmit(spi, &t);
	if (n) {
		spi_transaction_t u = {.length = n * 8, .tx_buffer = d, .user = (void *)1};
		spi_device_polling_transmit(spi, &u);
	}
}

static void dc_cb(spi_transaction_t *t) { gpio_set_level(PIN_DC, (int)(intptr_t)t->user); }

static void lcd_window(int x0, int y0, int x1, int y1)
{
	const int xo = CONFIG_HAKR_LCD_XOFF, yo = CONFIG_HAKR_LCD_YOFF;
	const uint8_t cx[] = {(uint8_t)((x0 + xo) >> 8), (uint8_t)(x0 + xo), (uint8_t)((x1 + xo) >> 8), (uint8_t)(x1 + xo)};
	const uint8_t ry[] = {(uint8_t)((y0 + yo) >> 8), (uint8_t)(y0 + yo), (uint8_t)((y1 + yo) >> 8), (uint8_t)(y1 + yo)};
	lcd_cmd(0x2A, cx, 4);
	lcd_cmd(0x2B, ry, 4);
	lcd_cmd(0x2C, NULL, 0);
}

static void lcd_init(void)
{
	gpio_config_t io = {.pin_bit_mask = (1ULL << PIN_BL) | (1ULL << PIN_RST) | (1ULL << PIN_DC), .mode = GPIO_MODE_OUTPUT};
	gpio_config(&io);
	spi_bus_config_t bus = {.mosi_io_num = PIN_MOSI, .miso_io_num = -1, .sclk_io_num = PIN_SCK, .quadwp_io_num = -1,
				.quadhd_io_num = -1, .max_transfer_sz = 4096};
	spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
	spi_device_interface_config_t dev = {.clock_speed_hz = 40 * 1000 * 1000, .mode = 0, .spics_io_num = PIN_CS,
					     .queue_size = 2, .pre_cb = dc_cb};
	spi_bus_add_device(SPI2_HOST, &dev, &spi);
	gpio_set_level(PIN_RST, 0);
	vTaskDelay(pdMS_TO_TICKS(20));
	gpio_set_level(PIN_RST, 1);
	vTaskDelay(pdMS_TO_TICKS(120));
	lcd_cmd(0x01, NULL, 0); /* SWRESET */
	vTaskDelay(pdMS_TO_TICKS(150));
	lcd_cmd(0x11, NULL, 0); /* SLPOUT */
	vTaskDelay(pdMS_TO_TICKS(120));
	const uint8_t colmod = 0x55, madctl = (uint8_t)CONFIG_HAKR_LCD_MADCTL;
	lcd_cmd(0x3A, &colmod, 1);
	lcd_cmd(0x36, &madctl, 1);
	lcd_cmd(0x21, NULL, 0); /* INVON: this panel wants it */
	lcd_cmd(0x13, NULL, 0); /* NORON */
	lcd_cmd(0x29, NULL, 0); /* DISPON */
	vTaskDelay(pdMS_TO_TICKS(20));
	/* clear to black */
	static uint8_t black[LCD_W * 2 * 8];
	lcd_window(0, 0, LCD_W - 1, LCD_H - 1);
	for (int i = 0; i < LCD_H / 8 + 1; i++) {
		spi_transaction_t t = {.length = sizeof(black) * 8, .tx_buffer = black, .user = (void *)1};
		spi_device_polling_transmit(spi, &t);
	}
	gpio_set_level(PIN_BL, 1);
}

static uint16_t color(uint8_t at, bool fg)
{
	static const uint16_t pal[] = {0xFFFF, 0x8410, 0x07FF, 0x07E0, 0xFFE0, 0xF800};
	const uint16_t c = pal[(at & 0x7f) <= A_BAD ? (at & 0x7f) : 0];
	return ((at & A_INV) != 0) == fg ? 0x0000 : c; /* inverse: colour is the background, text black */
}

/* One text row (8 pixel lines) into a 240x8 buffer and out. */
static void draw_row(const struct hakr_grid *g, int r)
{
	for (int c = 0; c < COLS && c < g->cols; c++) {
		const uint8_t at = g->at[r][c];
		const uint16_t fg = color(at, true), bg = color(at, false);
		const int ch = g->ch[r][c];
		const uint8_t *gl = ch >= 0x20 && ch < 0x7f ? hakr_font5x7[ch - 0x20] : hakr_font5x7[0];
		for (int y = 0; y < CELL_H; y++)
			for (int x = 0; x < CELL_W; x++) {
				const bool on = x < 5 && y < 7 && ((gl[x] >> y) & 1);
				const uint16_t px = on ? fg : bg;
				const int o = (y * LCD_W + c * CELL_W + x) * 2;
				line[o] = (uint8_t)(px >> 8);
				line[o + 1] = (uint8_t)px;
			}
	}
	lcd_window(0, r * CELL_H + 3, LCD_W - 1, r * CELL_H + 3 + CELL_H - 1);
	spi_transaction_t t = {.length = sizeof(line) * 8, .tx_buffer = line, .user = (void *)1};
	spi_device_polling_transmit(spi, &t);
}

/* ---- Radio Vision: a spectrum (24 px) over a falling waterfall (40 rows x 2 px), below the MHz line ---- */
#define GFX_Y 19
#define SPEC_H 24

static void send_px(int y, int h, size_t n)
{
	lcd_window(0, y, LCD_W - 1, y + h - 1);
	spi_transaction_t t = {.length = n * 8, .tx_buffer = line, .user = (void *)1};
	spi_device_polling_transmit(spi, &t);
}

static void put_px(int x, uint16_t c)
{
	line[2 * x] = (uint8_t)(c >> 8);
	line[2 * x + 1] = (uint8_t)c;
}

static void draw_water(void)
{
	static const uint16_t heat[16] = {0x0000, 0x0008, 0x0010, 0x0018, 0x001F, 0x033F, 0x05FF, 0x07F3,
					  0x07E0, 0x5FE0, 0xAFE0, 0xFFE0, 0xFD00, 0xFB00, 0xF800, 0xFFFF};
	uint8_t newest[SW_COLS], row[SW_COLS / 2];
	hakr_lock();
	memcpy(newest, S.sw.line, sizeof(newest));
	const int head = S.sw.head, filled = S.sw.filled;
	hakr_unlock();
	for (int y = 0; y < SPEC_H; y++) {
		for (int x = 0; x < LCD_W; x++) {
			const int v = newest[x / 2];
			put_px(x, SPEC_H - 1 - y < v * SPEC_H / 256 ? heat[v >> 4] : 0);
		}
		send_px(GFX_Y + y, 1, LCD_W * 2);
	}
	for (int i = 0; i < SW_ROWS; i++) {
		bool have = false;
		hakr_lock();
		if (S.sw.hist && i < filled) {
			memcpy(row, S.sw.hist + ((head - i + SW_ROWS) % SW_ROWS) * (SW_COLS / 2), sizeof(row));
			have = true;
		}
		hakr_unlock();
		for (int x = 0; x < LCD_W; x++) {
			const int c = x / 2;
			put_px(x, have ? heat[c & 1 ? row[c / 2] >> 4 : row[c / 2] & 0x0f] : 0);
		}
		memcpy(line + LCD_W * 2, line, LCD_W * 2);
		send_px(GFX_Y + SPEC_H + i * 2, 2, LCD_W * 4);
	}
}

/* ---- keyboard: TCA8418, 7 rows x 8 columns, polled ---- */
static void tca_write(uint8_t reg, uint8_t v)
{
	const uint8_t b[2] = {reg, v};
	i2c_master_transmit(kbd, b, 2, 50);
}

static int tca_read(uint8_t reg)
{
	uint8_t v;
	return i2c_master_transmit_receive(kbd, &reg, 1, &v, 1, 50) == ESP_OK ? v : -1;
}

static bool kbd_init(void)
{
	i2c_master_bus_config_t bc = {.i2c_port = I2C_NUM_0, .sda_io_num = PIN_SDA, .scl_io_num = PIN_SCL,
				      .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7, .flags.enable_internal_pullup = true};
	i2c_master_bus_handle_t bus;
	if (i2c_new_master_bus(&bc, &bus) != ESP_OK) return false;
	i2c_bus = bus;
	i2c_device_config_t dc = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = TCA_ADDR, .scl_speed_hz = 400000};
	if (i2c_master_bus_add_device(bus, &dc, &kbd) != ESP_OK) return false;
	tca_write(0x1D, 0x7F); /* KP_GPIO1: rows 0-6 are matrix rows */
	tca_write(0x1E, 0xFF); /* KP_GPIO2: columns 0-7 */
	tca_write(0x1F, 0x00);
	while (tca_read(0x04) > 0) { /* flush old events */
	}
	tca_write(0x02, 0xFF);
	return tca_read(0x1D) == 0x7F;
}

/* M5Cardputer's key map (4 rows x 14 columns): normal and Fn layers. */
static const struct { char n, s, f; } kmap[4][14] = {
	{{'`', '~', 0x1b}, {'1', '!', 0}, {'2', '@', 0}, {'3', '#', 0}, {'4', '$', 0}, {'5', '%', 0}, {'6', '^', 0},
	 {'7', '&', 0}, {'8', '*', 0}, {'9', '(', 0}, {'0', ')', 0}, {'-', '_', 0}, {'=', '+', 0}, {0x08, 0x08, 0x7f}},
	{{'\t', '\t', 0}, {'q', 'Q', 0}, {'w', 'W', 0}, {'e', 'E', 0}, {'r', 'R', 0}, {'t', 'T', 0}, {'y', 'Y', 0},
	 {'u', 'U', 0}, {'i', 'I', 0}, {'o', 'O', 0}, {'p', 'P', 0}, {'[', '{', 0}, {']', '}', 0}, {'\\', '|', 0}},
	{{1, 1, 1}, {2, 2, 0}, {'a', 'A', 0}, {'s', 'S', 0}, {'d', 'D', 0}, {'f', 'F', 0}, {'g', 'G', 0}, {'h', 'H', 0},
	 {'j', 'J', 0}, {'k', 'K', 0}, {'l', 'L', 0}, {';', ':', 'U'}, {'\'', '"', 0}, {'\r', '\r', 0}},
	{{3, 3, 0}, {4, 4, 0}, {5, 5, 0}, {'z', 'Z', 0}, {'x', 'X', 0}, {'c', 'C', 0}, {'v', 'V', 0}, {'b', 'B', 0},
	 {'n', 'N', 0}, {'m', 'M', 0}, {',', '<', 'L'}, {'.', '>', 'D'}, {'/', '?', 'R'}, {' ', ' ', 0}},
};
static bool fn_down, shift_down;

static void kbd_poll(void)
{
	int count = tca_read(0x03);
	while (count > 0 && (count & 0x0f) > 0) {
		const int raw = tca_read(0x04);
		if (raw <= 0) break;
		const bool press = raw & 0x80;
		const int n = (raw & 0x7f) - 1, row0 = n / 10, col0 = n % 10;
		int x = row0 * 2 + (col0 > 3 ? 1 : 0), y = col0 % 4;
		if (x > 13 || y > 3) {
			count = tca_read(0x03);
			continue;
		}
		const char nk = kmap[y][x].n;
		if (nk == 1) fn_down = press;
		else if (nk == 2) shift_down = press;
		else if (press && nk > 5) {
			const char f = kmap[y][x].f;
			int k = 0;
			if (fn_down && f) k = f == 'U' ? HK_UP : f == 'D' ? HK_DOWN : f == 'L' ? HK_LEFT : f == 'R' ? HK_RIGHT
			    : f == 0x1b ? HK_ESC : f == 0x7f ? HK_BACKSPACE : 0;
			else if (nk == '\r') k = HK_ENTER;
			else if (nk == 0x08) k = HK_BACKSPACE;
			else k = shift_down ? kmap[y][x].s : nk;
			if (k) hakr_key(k);
		}
		count = tca_read(0x03);
	}
	tca_write(0x02, 0xFF);
}

static void lcd_task(void *arg)
{
	(void)arg;
	static struct hakr_grid g, shown;
	lcd_init();
	const bool have_kbd = kbd_init();
	if (!have_kbd) hakr_log("keyboard not found (TCA8418)");
	g.cols = COLS;
	g.rows = ROWS;
	memset(&shown, 0xff, sizeof(shown));
	bool was_water = false;
	uint32_t drawn_seq = 0;
	for (;;) {
		if (have_kbd) kbd_poll();
		hakr_lock();
		const enum hakr_screen_id screen = S.screen;
		const uint32_t seq = S.sw.seq;
		hakr_unlock();
		if (was_water && screen != HS_WATER) memset(&shown, 0xff, sizeof(shown)); /* wipe the pixels */
		was_water = screen == HS_WATER;
		hakr_beep_set(screen == HS_FIND, i2c_bus);
		if (hakr_compose(&g, 0) || shown.ch[0][0] == (char)0xff) {
			for (int r = 0; r < ROWS; r++)
				if (memcmp(g.ch[r], shown.ch[r], COLS) || memcmp(g.at[r], shown.at[r], COLS)) {
					draw_row(&g, r);
					memcpy(shown.ch[r], g.ch[r], COLS);
					memcpy(shown.at[r], g.at[r], COLS);
				}
			shown.ch[0][0] = g.ch[0][0];
		}
		if (screen == HS_WATER && seq != drawn_seq) drawn_seq = seq, draw_water();
		vTaskDelay(pdMS_TO_TICKS(25));
	}
}

void hakr_lcd_start(void) { xTaskCreatePinnedToCore(lcd_task, "lcd", 4608, NULL, 3, NULL, 0); }
