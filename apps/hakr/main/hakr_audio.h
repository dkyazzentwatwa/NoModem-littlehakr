/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Cardputer ADV speaker (ES8311): Signal Finder's beeps. */
#pragma once
#include <stdbool.h>

#include "driver/i2c_master.h"

/* Start or stop the beeper; it follows S.sw.meter. Call from the task that owns the I2C bus. */
void hakr_beep_set(bool on, i2c_master_bus_handle_t bus);
