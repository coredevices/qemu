/*
 * Pebble Display
 *
 * Copyright (c) 2026 Core Devices LLC
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_DISPLAY_PEBBLE_DISPLAY_H
#define HW_DISPLAY_PEBBLE_DISPLAY_H

#include "hw/sysbus.h"

#define TYPE_PEBBLE_DISPLAY "pebble-display"

/* Size of the geometry in use, the machine's or the one the firmware set */
void pebble_display_get_size(DeviceState *dev, uint32_t *width,
                             uint32_t *height);

#endif /* HW_DISPLAY_PEBBLE_DISPLAY_H */
