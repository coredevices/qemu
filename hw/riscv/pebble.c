/*
 * Pebble generic machine, on a RISC-V core
 *
 * The memories and peripherals of the Arm pebble machine, at the same
 * addresses, with an RV32 hart in machine mode, a CLINT for its timer and
 * software interrupts, and a PLIC whose source n + 1 is line n of the
 * peripherals. The hart starts at the entry of the firmware.
 *
 * Copyright (c) 2026 Core Devices LLC
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/units.h"
#include "qapi/error.h"
#include "qemu/error-report.h"
#include "hw/boards.h"
#include "hw/loader.h"
#include "hw/sysbus.h"
#include "hw/intc/riscv_aclint.h"
#include "hw/intc/sifive_plic.h"
#include "hw/misc/pebble_devices.h"
#include "hw/riscv/riscv_hart.h"
#include "target/riscv/cpu.h"
#include "elf.h"
#include "qom/object.h"

/* Clear of the memories and the peripherals */
#define PBL_RISCV_CLINT_BASE    0x02000000
#define PBL_RISCV_PLIC_BASE     0x0c000000
#define PBL_RISCV_PLIC_SIZE     0x00400000

#define PBL_RISCV_PLIC_PRIORITIES       7
#define PBL_RISCV_PLIC_PRIORITY_BASE    0x0
#define PBL_RISCV_PLIC_PENDING_BASE     0x1000
#define PBL_RISCV_PLIC_ENABLE_BASE      0x2000
#define PBL_RISCV_PLIC_ENABLE_STRIDE    0x80
#define PBL_RISCV_PLIC_CONTEXT_BASE     0x200000
#define PBL_RISCV_PLIC_CONTEXT_STRIDE   0x1000

struct PblRiscvMachineState {
    MachineState parent;

    RISCVHartArrayState cpus;
    PblDevices devices;
};

#define TYPE_PBL_RISCV_MACHINE MACHINE_TYPE_NAME("pebble")
OBJECT_DECLARE_SIMPLE_TYPE(PblRiscvMachineState, PBL_RISCV_MACHINE)

static const PblGenericBoardConfig board_cfg_pebble = {
    .name          = "pebble",
    .desc          = "Pebble (RV32)",
    .cpu_types     = { TYPE_RISCV_CPU_BASE32 },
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

static void pbl_riscv_init(MachineState *machine)
{
    PblRiscvMachineState *s = PBL_RISCV_MACHINE(machine);
    const PblGenericBoardConfig *cfg = &board_cfg_pebble;
    qemu_irq irqs[PBL_NUM_IRQS];
    uint64_t entry = PBL_FLASH_BASE;
    DeviceState *plic;

    pbl_devices_init_memory(&s->devices, machine, cfg);

    /* The firmware, which the hart starts at the entry of */
    if (machine->kernel_filename &&
        load_elf(machine->kernel_filename, NULL, NULL, NULL, &entry, NULL,
                 NULL, NULL, ELFDATA2LSB, EM_RISCV, 1, 0) < 0) {
        error_report("pebble: could not load '%s'", machine->kernel_filename);
        exit(1);
    }

    object_initialize_child(OBJECT(s), "cpus", &s->cpus,
                            TYPE_RISCV_HART_ARRAY);
    object_property_set_str(OBJECT(&s->cpus), "cpu-type", machine->cpu_type,
                            &error_abort);
    object_property_set_int(OBJECT(&s->cpus), "num-harts", 1, &error_abort);
    object_property_set_int(OBJECT(&s->cpus), "resetvec", entry,
                            &error_abort);
    sysbus_realize(SYS_BUS_DEVICE(&s->cpus), &error_fatal);

    riscv_aclint_swi_create(PBL_RISCV_CLINT_BASE, 0, 1, false);
    riscv_aclint_mtimer_create(PBL_RISCV_CLINT_BASE + RISCV_ACLINT_SWI_SIZE,
                               RISCV_ACLINT_DEFAULT_MTIMER_SIZE, 0, 1,
                               RISCV_ACLINT_DEFAULT_MTIMECMP,
                               RISCV_ACLINT_DEFAULT_MTIME,
                               RISCV_ACLINT_DEFAULT_TIMEBASE_FREQ, false);

    /* Source 0 is no interrupt */
    plic = sifive_plic_create(PBL_RISCV_PLIC_BASE, (char *)"M", 1, 0,
                              PBL_NUM_IRQS + 1, PBL_RISCV_PLIC_PRIORITIES,
                              PBL_RISCV_PLIC_PRIORITY_BASE,
                              PBL_RISCV_PLIC_PENDING_BASE,
                              PBL_RISCV_PLIC_ENABLE_BASE,
                              PBL_RISCV_PLIC_ENABLE_STRIDE,
                              PBL_RISCV_PLIC_CONTEXT_BASE,
                              PBL_RISCV_PLIC_CONTEXT_STRIDE,
                              PBL_RISCV_PLIC_SIZE);
    for (int i = 0; i < PBL_NUM_IRQS; i++) {
        irqs[i] = qdev_get_gpio_in(plic, i + 1);
    }

    pbl_devices_init(&s->devices, machine, cfg, irqs);
}

static void pbl_riscv_instance_init(Object *obj)
{
    PblRiscvMachineState *s = PBL_RISCV_MACHINE(obj);

    s->devices.psram_size = board_cfg_pebble.psram_size;
}

static void pbl_riscv_class_init(ObjectClass *oc, const void *data)
{
    MachineClass *mc = MACHINE_CLASS(oc);

    mc->desc = board_cfg_pebble.desc;
    mc->init = pbl_riscv_init;
    mc->max_cpus = 1;
    mc->default_cpu_type = board_cfg_pebble.cpu_types[0];
    mc->valid_cpu_types = board_cfg_pebble.cpu_types;
    mc->default_ram_size = board_cfg_pebble.ram_size;
    mc->default_ram_id = "pebble.sram";
    machine_add_audiodev_property(mc);

    pbl_devices_class_init(oc, offsetof(PblRiscvMachineState, devices));
}

static const TypeInfo pbl_riscv_machine_info = {
    .name          = TYPE_PBL_RISCV_MACHINE,
    .parent        = TYPE_MACHINE,
    .instance_size = sizeof(PblRiscvMachineState),
    .instance_init = pbl_riscv_instance_init,
    .class_init    = pbl_riscv_class_init,
};

static void pbl_riscv_machine_init(void)
{
    type_register_static(&pbl_riscv_machine_info);
}

type_init(pbl_riscv_machine_init)
