/*
 * Pebble Generic Machine Types
 *
 * Generic ARMv7M-based machine types for Pebble smartwatches.
 * These use simple custom MMIO peripherals rather than emulating
 * specific MCU register sets (NRF52840, SF32LB52, etc.).
 *
 * Copyright (c) 2026 Core Devices LLC
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_ARM_PEBBLE_GENERIC_H
#define HW_ARM_PEBBLE_GENERIC_H

#include "hw/arm/armv7m.h"
#include "hw/boards.h"
#include "hw/misc/pebble_devices.h"
#include "qom/object.h"

/* ===== Machine state ===== */
struct PblGenericMachineClass {
    MachineClass parent;
    const PblGenericBoardConfig *board_cfg;
};

struct PblGenericMachineState {
    MachineState parent;

    ARMv7MState armv7m;
    PblDevices devices;
};

#define TYPE_PBL_GENERIC_MACHINE "pebble-generic"
OBJECT_DECLARE_TYPE(PblGenericMachineState, PblGenericMachineClass,
                    PBL_GENERIC_MACHINE)

#endif /* HW_ARM_PEBBLE_GENERIC_H */
