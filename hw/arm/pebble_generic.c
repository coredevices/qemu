/*
 * Pebble Generic Machine Types
 *
 * Generic ARMv7M-based machine types for new Pebble platforms.
 * Uses simple custom MMIO peripherals instead of MCU-specific emulation.
 *
 * Machine types:
 *   pebble         - Cortex-M4 or Cortex-M33 (-cpu), 512KB RAM (-m),
 *                    no PSRAM (psram-size), 4MB flash
 *   pebble-emery   - Cortex-M33, 512KB RAM, 16MB PSRAM, 4MB flash
 *   pebble-flint   - Cortex-M4, 256KB RAM, 4MB flash
 *   pebble-gabbro  - Cortex-M33, 512KB RAM, 16MB PSRAM, 4MB flash
 *
 * pebble has every peripheral, and leaves the CPU, the memory and the
 * display geometry to the firmware's board: it suits any watch. The others
 * are those of one watch each, for firmware that predates it.
 *
 * Copyright (c) 2026 Core Devices LLC
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/units.h"
#include "qapi/error.h"
#include "qapi/visitor.h"
#include "qemu/error-report.h"
#include "hw/arm/armv7m.h"
#include "hw/arm/boot.h"
#include "hw/boards.h"
#include "hw/qdev-properties.h"
#include "hw/qdev-properties-system.h"
#include "hw/qdev-clock.h"
#include "hw/sysbus.h"
#include "hw/misc/unimp.h"
#include "system/address-spaces.h"
#include "system/system.h"
#include "audio/audio.h"
#include "exec/cpu-common.h"
#include "qom/object.h"
#include "hw/arm/pebble_generic.h"

/* ===== Board configurations ===== */

static const PblGenericBoardConfig board_cfg_pebble = {
    .name          = "pebble",
    .desc          = "Pebble (Cortex-M4 or Cortex-M33)",
    .cpu_types     = { ARM_CPU_TYPE_NAME("cortex-m33"),
                       ARM_CPU_TYPE_NAME("cortex-m4") },
    .board_type    = PBL_BOARD_PEBBLE,
    .board_id      = PBL_BOARD_ID_PEBBLE,
    .flash_size    = 4 * MiB,
    .ram_size      = 512 * KiB,
    .sysclk_frq    = PBL_SYSCLK_FRQ,
    .display_width = 200,
    .display_height = 228,
    .display_bpp   = 8,
    .display_round = false,
    .has_touch     = true,
    .has_audio     = true,
};

static const PblGenericBoardConfig board_cfg_emery = {
    .name          = "pebble-emery",
    .desc          = "Pebble Emery (obelix, Cortex-M33)",
    .cpu_types     = { ARM_CPU_TYPE_NAME("cortex-m33") },
    .board_type    = PBL_BOARD_EMERY,
    .board_id      = PBL_BOARD_ID_EMERY,
    .flash_size    = 4 * MiB,
    .ram_size      = 512 * KiB,
    .psram_size    = 16 * MiB,
    .sysclk_frq    = PBL_SYSCLK_FRQ,
    .display_width = 200,
    .display_height = 228,
    .display_bpp   = 8,
    .display_round = false,
    .has_touch     = true,
    .has_audio     = true,
};

static const PblGenericBoardConfig board_cfg_flint = {
    .name          = "pebble-flint",
    .desc          = "Pebble Flint (asterix, Cortex-M4)",
    .cpu_types     = { ARM_CPU_TYPE_NAME("cortex-m4") },
    .board_type    = PBL_BOARD_FLINT,
    .board_id      = PBL_BOARD_ID_FLINT,
    .flash_size    = 4 * MiB,
    .ram_size      = 256 * KiB,
    .sysclk_frq    = PBL_SYSCLK_FRQ,
    .display_width = 144,
    .display_height = 168,
    .display_bpp   = 1,
    .display_round = false,
    .has_touch     = false,
    .has_audio     = true,
};

static const PblGenericBoardConfig board_cfg_gabbro = {
    .name          = "pebble-gabbro",
    .desc          = "Pebble Gabbro (getafix, Cortex-M33)",
    .cpu_types     = { ARM_CPU_TYPE_NAME("cortex-m33") },
    .board_type    = PBL_BOARD_GABBRO,
    .board_id      = PBL_BOARD_ID_GABBRO,
    .flash_size    = 4 * MiB,
    .ram_size      = 512 * KiB,
    .psram_size    = 16 * MiB,
    .sysclk_frq    = PBL_SYSCLK_FRQ,
    .display_width = 260,
    .display_height = 260,
    .display_bpp   = 8,
    .display_round = true,
    .has_touch     = true,
    .has_audio     = false,
};

/* ===== Machine init ===== */

static void pbl_generic_init(MachineState *machine)
{
    PblGenericMachineState *s = PBL_GENERIC_MACHINE(machine);
    PblGenericMachineClass *mc = PBL_GENERIC_MACHINE_GET_CLASS(machine);
    const PblGenericBoardConfig *cfg = mc->board_cfg;
    MemoryRegion *system_memory = get_system_memory();
    PblDevices *devices = &s->devices;
    qemu_irq irqs[PBL_NUM_IRQS];
    DeviceState *armv7m;

    pbl_devices_init_memory(devices, machine, cfg);

    /* ARMv7M CPU + NVIC */
    object_initialize_child(OBJECT(s), "armv7m", &s->armv7m, TYPE_ARMV7M);
    armv7m = DEVICE(&s->armv7m);
    qdev_prop_set_uint32(armv7m, "num-irq", PBL_NUM_IRQS);
    /* Pebble firmware assumes 3 priority bits (__NVIC_PRIO_BITS=3), matching
     * the nRF52/STM32F4 watches. QEMU defaults to 8 for ARMv7+, which means
     * CMSIS-shifted IRQ priorities like 0xA0 are numerically less than
     * BASEPRI=0xBF and would preempt critical sections — leaking
     * uxCriticalNesting via portCLEAR_INTERRUPT_MASK_FROM_ISR.
     */
    qdev_prop_set_uint8(armv7m, "num-prio-bits", 3);
    qdev_prop_set_string(armv7m, "cpu-type", machine->cpu_type);
    qdev_connect_clock_in(armv7m, "cpuclk", devices->sysclk);
    qdev_connect_clock_in(armv7m, "refclk", devices->refclk);
    qdev_prop_set_bit(armv7m, "enable-bitband", true);
    object_property_set_link(OBJECT(&s->armv7m), "memory",
                             OBJECT(system_memory), &error_abort);
    sysbus_realize(SYS_BUS_DEVICE(&s->armv7m), &error_fatal);

    for (int i = 0; i < PBL_NUM_IRQS; i++) {
        irqs[i] = qdev_get_gpio_in(armv7m, i);
    }
    pbl_devices_init(devices, machine, cfg, irqs);

    /* Load firmware */
    armv7m_load_kernel(s->armv7m.cpu, machine->kernel_filename,
                       0, cfg->flash_size);
}

/* ===== Machine class hierarchy ===== */

static void pbl_generic_instance_init(Object *obj)
{
    PblGenericMachineState *s = PBL_GENERIC_MACHINE(obj);

    s->devices.psram_size =
        PBL_GENERIC_MACHINE_GET_CLASS(obj)->board_cfg->psram_size;
}

static void pbl_generic_class_init(ObjectClass *oc, const void *data)
{
    MachineClass *mc = MACHINE_CLASS(oc);

    mc->init = pbl_generic_init;
    mc->max_cpus = 1;
    mc->ignore_memory_transaction_failures = true;
    mc->default_ram_id = "pebble.sram";

    pbl_devices_class_init(oc, offsetof(PblGenericMachineState, devices));
}

static void pbl_machine_class_init(ObjectClass *oc, const void *data)
{
    MachineClass *mc = MACHINE_CLASS(oc);
    PblGenericMachineClass *pmc = PBL_GENERIC_MACHINE_CLASS(oc);
    const PblGenericBoardConfig *cfg = data;

    mc->desc = cfg->desc;
    mc->default_cpu_type = cfg->cpu_types[0];
    mc->valid_cpu_types = cfg->cpu_types;
    mc->default_ram_size = cfg->ram_size;
    pmc->board_cfg = cfg;
    if (cfg->has_audio) {
        machine_add_audiodev_property(mc);
    }
}

/* ===== Type registration ===== */

static const TypeInfo pbl_generic_info = {
    .name          = TYPE_PBL_GENERIC_MACHINE,
    .parent        = TYPE_MACHINE,
    .abstract      = true,
    .instance_size = sizeof(PblGenericMachineState),
    .class_size    = sizeof(PblGenericMachineClass),
    .instance_init = pbl_generic_instance_init,
    .class_init    = pbl_generic_class_init,
};

static const TypeInfo pbl_machine_infos[] = {
    {
        .name          = MACHINE_TYPE_NAME("pebble"),
        .parent        = TYPE_PBL_GENERIC_MACHINE,
        .class_init    = pbl_machine_class_init,
        .class_data    = &board_cfg_pebble,
    },
    {
        .name          = MACHINE_TYPE_NAME("pebble-emery"),
        .parent        = TYPE_PBL_GENERIC_MACHINE,
        .class_init    = pbl_machine_class_init,
        .class_data    = &board_cfg_emery,
    },
    {
        .name          = MACHINE_TYPE_NAME("pebble-flint"),
        .parent        = TYPE_PBL_GENERIC_MACHINE,
        .class_init    = pbl_machine_class_init,
        .class_data    = &board_cfg_flint,
    },
    {
        .name          = MACHINE_TYPE_NAME("pebble-gabbro"),
        .parent        = TYPE_PBL_GENERIC_MACHINE,
        .class_init    = pbl_machine_class_init,
        .class_data    = &board_cfg_gabbro,
    },
};

static void pbl_generic_machine_init(void)
{
    type_register_static(&pbl_generic_info);
    type_register_static_array(pbl_machine_infos,
                               ARRAY_SIZE(pbl_machine_infos));
}

type_init(pbl_generic_machine_init)
