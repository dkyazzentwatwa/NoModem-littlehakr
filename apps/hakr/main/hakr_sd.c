/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* LittleHakr: save a scan session to the Cardputer's SD card. The card is mounted for the write only, so the
 * FAT driver's memory is not held while the radio runs (the S3 has no PSRAM). */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"

#include "hakr_priv.h"

#define SD_HOST SPI3_HOST
#define SD_MOUNT "/sdcard"
#define SD_DIR SD_MOUNT "/hakr"
/* Cardputer ADV: SD on its own SPI pins. */
#define PIN_SD_CS 12
#define PIN_SD_MOSI 14
#define PIN_SD_CLK 40
#define PIN_SD_MISO 39

int hakr_sd_save(const char *data, size_t len, char *name, size_t name_len)
{
	const spi_bus_config_t bus = {.mosi_io_num = PIN_SD_MOSI, .miso_io_num = PIN_SD_MISO, .sclk_io_num = PIN_SD_CLK,
				      .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = 4096};
	if (spi_bus_initialize(SD_HOST, &bus, SDSPI_DEFAULT_DMA) != ESP_OK) return -EIO;
	sdmmc_host_t host = SDSPI_HOST_DEFAULT();
	host.slot = SD_HOST;
	host.max_freq_khz = 10000;
	sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
	slot.gpio_cs = PIN_SD_CS;
	slot.host_id = SD_HOST;
	const esp_vfs_fat_mount_config_t mc = {.format_if_mount_failed = false, .max_files = 2, .allocation_unit_size = 16 * 1024};
	sdmmc_card_t *card = NULL;
	int rc = 0;
	if (esp_vfs_fat_sdspi_mount(SD_MOUNT, &host, &slot, &mc, &card) != ESP_OK) {
		spi_bus_free(SD_HOST);
		return -ENODEV; /* no card, or not FAT */
	}
	(void)mkdir(SD_DIR, 0777);
	char path[48];
	int n = 1;
	for (; n < 1000; n++) {
		struct stat st;
		snprintf(path, sizeof(path), SD_DIR "/scan%03d.csv", n);
		if (stat(path, &st) != 0) break;
	}
	FILE *f = n < 1000 ? fopen(path, "w") : NULL;
	if (!f) {
		rc = -EIO;
	} else {
		if (fwrite(data, 1, len, f) != len) rc = -EIO;
		if (fclose(f) != 0) rc = -EIO;
		snprintf(name, name_len, "scan%03d.csv", n);
	}
	esp_vfs_fat_sdcard_unmount(SD_MOUNT, card);
	spi_bus_free(SD_HOST);
	return rc;
}
