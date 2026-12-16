/*
 * Pebble generic machine: memories and peripherals
 *
 * Copyright (c) 2026 Core Devices LLC
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qemu/units.h"
#include "qapi/error.h"
#include "qapi/visitor.h"
#include "qemu/error-report.h"
#include "hw/boards.h"
#include "hw/qdev-properties.h"
#include "hw/qdev-properties-system.h"
#include "hw/qdev-clock.h"
#include "hw/sysbus.h"
#include "hw/watchdog/cmsdk-apb-watchdog.h"
#include "chardev/char-fe.h"
#include "system/address-spaces.h"
#include "system/system.h"
#include "system/blockdev.h"
#include "exec/cpu-common.h"
#include "qom/object.h"
#include "hw/misc/pebble_devices.h"
#include "hw/misc/pebble_control.h"
#include "hw/misc/pebble_null_input.h"
#include "hw/display/pebble_display.h"
#include "hw/arm/pebble_simple_uart.h"
#include "hw/arm/pebble_gpio.h"

static PblDevices *pbl_devices_of(Object *obj, void *opaque)
{
    return (PblDevices *)((char *)obj + (uintptr_t)opaque);
}

static void pbl_devices_get_psram_size(Object *obj, Visitor *v,
                                       const char *name, void *opaque,
                                       Error **errp)
{
    visit_type_size(v, name, &pbl_devices_of(obj, opaque)->psram_size, errp);
}

static void pbl_devices_set_psram_size(Object *obj, Visitor *v,
                                       const char *name, void *opaque,
                                       Error **errp)
{
    visit_type_size(v, name, &pbl_devices_of(obj, opaque)->psram_size, errp);
}

void pbl_devices_class_init(ObjectClass *oc, size_t offset)
{
    object_class_property_add(oc, "psram-size", "size",
                              pbl_devices_get_psram_size,
                              pbl_devices_set_psram_size, NULL,
                              (void *)(uintptr_t)offset);
    object_class_property_set_description(oc, "psram-size",
                                          "Size of the PSRAM, 0 for none");
}

void pbl_devices_init_memory(PblDevices *s, MachineState *machine,
                             const PblGenericBoardConfig *cfg)
{
    MemoryRegion *system_memory = get_system_memory();

    /* Clocks */
    s->sysclk = clock_new(OBJECT(machine), "SYSCLK");
    clock_set_hz(s->sysclk, cfg->sysclk_frq);

    s->refclk = clock_new(OBJECT(machine), "REFCLK");
    clock_set_hz(s->refclk, PBL_REFCLK_FRQ);

    /* Flash (code memory) */
    memory_region_init_ram(&s->flash, NULL, "pebble.flash",
                           cfg->flash_size, &error_fatal);
    memory_region_set_readonly(&s->flash, true);
    memory_region_add_subregion(system_memory, PBL_FLASH_BASE, &s->flash);

    /* SRAM, sized with -m */
    if (machine->ram_size > PBL_SRAM_MAX_SIZE) {
        error_report("pebble: SRAM of %" PRIu64 " bytes does not fit; "
                     "the maximum is %" PRIu64, (uint64_t)machine->ram_size,
                     (uint64_t)PBL_SRAM_MAX_SIZE);
        exit(1);
    }
    memory_region_add_subregion(system_memory, PBL_SRAM_BASE, machine->ram);

    /* PSRAM, sized with the psram-size property */
    if (s->psram_size > PBL_PSRAM_MAX_SIZE) {
        error_report("pebble: PSRAM of %" PRIu64 " bytes does not fit; "
                     "the maximum is %" PRIu64, s->psram_size,
                     (uint64_t)PBL_PSRAM_MAX_SIZE);
        exit(1);
    }
    if (s->psram_size) {
        memory_region_init_ram(&s->psram, NULL, "pebble.psram",
                               s->psram_size, &error_fatal);
        memory_region_add_subregion(system_memory, PBL_PSRAM_BASE, &s->psram);
    }
}

void pbl_devices_init(PblDevices *s, MachineState *machine,
                      const PblGenericBoardConfig *cfg, qemu_irq *irqs)
{
    /* === UARTs === */
    DeviceState *uart1_dev = NULL;
    for (int i = 0; i < 4; i++) {
        static const hwaddr uart_base[] = {
            PBL_UART0_BASE, PBL_UART1_BASE, PBL_UART2_BASE, PBL_UART3_BASE
        };
        static const int uart_irq[] = {
            PBL_IRQ_UART0, PBL_IRQ_UART1, PBL_IRQ_UART2, PBL_IRQ_UART3
        };

        DeviceState *dev = qdev_new(TYPE_PEBBLE_SIMPLE_UART);
        SysBusDevice *sbd = SYS_BUS_DEVICE(dev);

        /* UART1 gets no chardev — pebble_control manages its CharBackend */
        if (i != 1) {
            qdev_prop_set_chr(dev, "chardev", serial_hd(i));
        }
        sysbus_realize_and_unref(sbd, &error_fatal);
        sysbus_mmio_map(sbd, 0, uart_base[i]);
        sysbus_connect_irq(sbd, 0, irqs[uart_irq[i]]);

        if (i == 1) {
            uart1_dev = dev;
        }
    }

    /* === Pebble Control Protocol on UART1 === */
    {
        Chardev *chr = serial_hd(1);
        if (chr && uart1_dev) {
            IOCanReadHandler *can_read;
            IOReadHandler *read;
            IOEventHandler *event;
            PebbleControl *control;

            pbl_uart_get_rcv_handlers(uart1_dev, &can_read, &read, &event);
            control = pebble_control_new(chr, uart1_dev, can_read, read,
                                         event, pbl_gpio_set_button_state);
            pbl_uart_set_write_handler(uart1_dev, control,
                                       pebble_control_write);
        }
    }

    /* === Timers === */
    for (int i = 0; i < 2; i++) {
        static const hwaddr timer_base[] = {
            PBL_TIMER0_BASE, PBL_TIMER1_BASE
        };
        static const int timer_irq[] = {
            PBL_IRQ_TIMER0, PBL_IRQ_TIMER1
        };

        DeviceState *dev = qdev_new(TYPE_PEBBLE_GENERIC_TIMER);
        SysBusDevice *sbd = SYS_BUS_DEVICE(dev);

        qdev_connect_clock_in(dev, "clk", s->sysclk);
        sysbus_realize_and_unref(sbd, &error_fatal);
        sysbus_mmio_map(sbd, 0, timer_base[i]);
        sysbus_connect_irq(sbd, 0, irqs[timer_irq[i]]);
    }

    /* === RTC === */
    {
        DeviceState *dev = qdev_new(TYPE_PEBBLE_GENERIC_RTC);
        SysBusDevice *sbd = SYS_BUS_DEVICE(dev);

        sysbus_realize_and_unref(sbd, &error_fatal);
        sysbus_mmio_map(sbd, 0, PBL_RTC_BASE);
        sysbus_connect_irq(sbd, 0, irqs[PBL_IRQ_RTC]);
    }

    /* === System Control === */
    DeviceState *sysctrl;
    {
        DeviceState *dev = qdev_new(TYPE_PEBBLE_SYSCTRL);
        SysBusDevice *sbd = SYS_BUS_DEVICE(dev);
        uint32_t features = 0;

        if (cfg->has_touch) features |= (1 << 0);
        if (cfg->has_audio) features |= (1 << 1);
        if (cfg->display_round) features |= (1 << 2);

        qdev_prop_set_uint32(dev, "board-id", cfg->board_id);
        qdev_prop_set_uint32(dev, "features", features);
        qdev_prop_set_uint32(dev, "display-width", cfg->display_width);
        qdev_prop_set_uint32(dev, "display-height", cfg->display_height);
        qdev_prop_set_uint32(dev, "display-format", cfg->display_bpp);

        sysbus_realize_and_unref(sbd, &error_fatal);
        sysbus_mmio_map(sbd, 0, PBL_SYSCTRL_BASE);
        sysctrl = dev;
    }

    /* === Watchdog === */
    /* Stock CMSDK APB watchdog clocked from REFCLK. Its timeout line feeds
     * the sysctrl reset-reason latch; the second expiry resets the machine. */
    {
        DeviceState *dev = qdev_new(TYPE_CMSDK_APB_WATCHDOG);
        SysBusDevice *sbd = SYS_BUS_DEVICE(dev);

        qdev_connect_clock_in(dev, "WDOGCLK", s->refclk);
        sysbus_realize_and_unref(sbd, &error_fatal);
        sysbus_mmio_map(sbd, 0, PBL_WDOG_BASE);
        sysbus_connect_irq(sbd, 0, qdev_get_gpio_in_named(sysctrl, "wdog", 0));
    }

    /* === Display === */
    DeviceState *display;
    {
        DeviceState *dev = qdev_new(TYPE_PEBBLE_DISPLAY);
        SysBusDevice *sbd = SYS_BUS_DEVICE(dev);

        qdev_prop_set_uint32(dev, "width", cfg->display_width);
        qdev_prop_set_uint32(dev, "height", cfg->display_height);
        qdev_prop_set_uint32(dev, "format", cfg->display_bpp);

        sysbus_realize_and_unref(sbd, &error_fatal);
        sysbus_mmio_map(sbd, 0, PBL_DISPLAY_BASE);     /* registers */
        sysbus_mmio_map(sbd, 1, PBL_DISPLAY_FB_BASE);   /* framebuffer */
        sysbus_connect_irq(sbd, 0, irqs[PBL_IRQ_DISPLAY]);
        display = dev;
    }

    /* === External Flash (XIP) === */
    {
        DeviceState *dev = qdev_new(TYPE_PEBBLE_EXTFLASH);
        SysBusDevice *sbd = SYS_BUS_DEVICE(dev);

        qdev_prop_set_uint32(dev, "size", PBL_EXTFLASH_SIZE);

        /* Attach block device if user provided -drive if=mtd */
        DriveInfo *dinfo = drive_get(IF_MTD, 0, 0);
        if (dinfo) {
            qdev_prop_set_drive(dev, "drive", blk_by_legacy_dinfo(dinfo));
        }

        sysbus_realize_and_unref(sbd, &error_fatal);
        sysbus_mmio_map(sbd, 0, PBL_EXTFLASH_CTRL_BASE);  /* registers */
        sysbus_mmio_map(sbd, 1, PBL_EXTFLASH_BASE);        /* XIP memory */
    }

    /* === GPIO (Buttons) === */
    {
        DeviceState *dev = qdev_new(TYPE_PEBBLE_GPIO);
        SysBusDevice *sbd = SYS_BUS_DEVICE(dev);

        sysbus_realize_and_unref(sbd, &error_fatal);
        sysbus_mmio_map(sbd, 0, PBL_GPIO_BASE);
        sysbus_connect_irq(sbd, 0, irqs[PBL_IRQ_GPIO]);
    }

    /* === Touch Controller === */
    if (cfg->has_touch) {
        DeviceState *dev = qdev_new(TYPE_PEBBLE_TOUCH);
        SysBusDevice *sbd = SYS_BUS_DEVICE(dev);

        object_property_set_link(OBJECT(dev), "display", OBJECT(display),
                                 &error_fatal);

        sysbus_realize_and_unref(sbd, &error_fatal);
        sysbus_mmio_map(sbd, 0, PBL_TOUCH_BASE);
        sysbus_connect_irq(sbd, 0, irqs[PBL_IRQ_TOUCH]);
    } else {
        /* Non-touch boards: install a no-op absolute-pointer handler so the
         * UI does not grab the host cursor on click. */
        DeviceState *dev = qdev_new(TYPE_PEBBLE_NULL_INPUT);
        qdev_realize_and_unref(dev, NULL, &error_fatal);
    }

    /* === Audio DAC === */
    if (cfg->has_audio) {
        DeviceState *dev = qdev_new(TYPE_PEBBLE_AUDIO);
        SysBusDevice *sbd = SYS_BUS_DEVICE(dev);

        if (machine->audiodev) {
            qdev_prop_set_string(dev, "audiodev", machine->audiodev);
        }
        sysbus_realize_and_unref(sbd, &error_fatal);
        sysbus_mmio_map(sbd, 0, PBL_AUDIO_BASE);
        sysbus_connect_irq(sbd, 0, irqs[PBL_IRQ_AUDIO]);
    }

    /* === QEMU Settings (RTC backup register 0) === */
    /* Firmware reads these flags to detect QEMU mode and configure behavior.
     * Written directly to the RTC MMIO region (backup reg 0 = offset 0x40). */
    {
#define QEMU_SETTING_FIRST_BOOT_LOGIC  0x00000001
#define QEMU_SETTING_START_CONNECTED   0x00000002
#define QEMU_SETTING_START_PLUGGED_IN  0x00000004
        uint32_t qemu_flags = QEMU_SETTING_START_CONNECTED;

        const char *env;
        env = getenv("PEBBLE_QEMU_FIRST_BOOT_LOGIC_ENABLE");
        if (env && atoi(env)) {
            qemu_flags |= QEMU_SETTING_FIRST_BOOT_LOGIC;
        }
        env = getenv("PEBBLE_QEMU_START_CONNECTED");
        if (env && !atoi(env)) {
            qemu_flags &= ~QEMU_SETTING_START_CONNECTED;
        }
        env = getenv("PEBBLE_QEMU_START_PLUGGED_IN");
        if (env && atoi(env)) {
            qemu_flags |= QEMU_SETTING_START_PLUGGED_IN;
        }

        /* Write to RTC backup register 0 via physical memory write */
        uint32_t flags_le = cpu_to_le32(qemu_flags);
        cpu_physical_memory_write(PBL_RTC_BASE + 0x40,
                                  &flags_le, sizeof(flags_le));
    }
}
