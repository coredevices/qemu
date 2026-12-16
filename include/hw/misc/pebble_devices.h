/*
 * Pebble generic machine: memories and peripherals
 *
 * Simple custom MMIO peripherals rather than those of a specific MCU, on
 * whatever CPU and interrupt controller the machine has.
 *
 * Copyright (c) 2026 Core Devices LLC
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_MISC_PEBBLE_DEVICES_H
#define HW_MISC_PEBBLE_DEVICES_H

#include "hw/boards.h"
#include "hw/irq.h"
#include "hw/qdev-clock.h"
#include "system/memory.h"

/* ===== Board IDs ===== */
#define PBL_BOARD_ID_FLINT   1
#define PBL_BOARD_ID_EMERY   2
#define PBL_BOARD_ID_GABBRO  3
#define PBL_BOARD_ID_PEBBLE  4

/* ===== Peripheral type names ===== */
#define TYPE_PEBBLE_SIMPLE_UART   "pebble-simple-uart"
#define TYPE_PEBBLE_SYSCTRL       "pebble-sysctrl"
#define TYPE_PEBBLE_GENERIC_RTC   "pebble-rtc"
#define TYPE_PEBBLE_GENERIC_TIMER "pebble-timer"
#define TYPE_PEBBLE_EXTFLASH      "pebble-extflash"
#define TYPE_PEBBLE_GPIO          "pebble-gpio"
#define TYPE_PEBBLE_TOUCH         "pebble-touch"
#define TYPE_PEBBLE_AUDIO         "pebble-audio"

/* ===== Memory map ===== */
#define PBL_FLASH_BASE          0x00000000
#define PBL_EXTFLASH_BASE       0x10000000
#define PBL_SRAM_BASE           0x20000000
#define PBL_PSRAM_BASE          0x60000000

/* Up to the peripherals, and to the end of the external RAM region */
#define PBL_SRAM_MAX_SIZE       (PBL_UART0_BASE - PBL_SRAM_BASE)
#define PBL_PSRAM_MAX_SIZE      (0xA0000000ULL - PBL_PSRAM_BASE)

#define PBL_UART0_BASE          0x40000000
#define PBL_UART1_BASE          0x40001000
#define PBL_UART2_BASE          0x40002000
#define PBL_TIMER0_BASE         0x40003000
#define PBL_TIMER1_BASE         0x40004000
#define PBL_RTC_BASE            0x40005000
#define PBL_GPIO_BASE           0x40006000
#define PBL_SYSCTRL_BASE        0x40007000
#define PBL_DISPLAY_BASE        0x40008000
#define PBL_DISPLAY_FB_BASE     0x50000000
#define PBL_DISPLAY_FB_MAX      (4 * 1024 * 1024) /* 4M framebuffer region */
#define PBL_EXTFLASH_CTRL_BASE  0x40010000
#define PBL_EXTFLASH_SIZE       (32 * 1024 * 1024)  /* 32 MB */
#define PBL_TOUCH_BASE          0x40011000
#define PBL_AUDIO_BASE          0x40012000
#define PBL_WDOG_BASE           0x40013000
#define PBL_UART3_BASE          0x40014000

/* ===== IRQ numbers (NVIC external interrupts) ===== */
#define PBL_IRQ_UART0     0
#define PBL_IRQ_UART1     1
#define PBL_IRQ_UART2     2
#define PBL_IRQ_TIMER0    3
#define PBL_IRQ_TIMER1    4
#define PBL_IRQ_RTC       5
#define PBL_IRQ_GPIO      6
#define PBL_IRQ_DISPLAY   7
#define PBL_IRQ_TOUCH     9
#define PBL_IRQ_AUDIO     10
#define PBL_IRQ_UART3     12

#define PBL_NUM_IRQS      32

/* ===== Clock frequencies ===== */
#define PBL_SYSCLK_FRQ    64000000   /* 64 MHz */
#define PBL_REFCLK_FRQ    1000000    /* 1 MHz (systick ref) */

/* ===== Board configuration ===== */
typedef enum {
    PBL_BOARD_FLINT,
    PBL_BOARD_EMERY,
    PBL_BOARD_GABBRO,
    PBL_BOARD_PEBBLE,
} PblBoardType;

typedef struct {
    const char *name;
    const char *desc;
    const char *cpu_types[3]; /* the first is the default */
    PblBoardType board_type;
    uint32_t board_id;
    uint32_t flash_size;      /* bytes */
    uint32_t ram_size;        /* bytes */
    uint32_t psram_size;      /* bytes */
    uint32_t sysclk_frq;     /* Hz */
    /* Display (for Phase 2) */
    uint16_t display_width;
    uint16_t display_height;
    uint8_t  display_bpp;
    bool     display_round;
    /* Feature flags */
    bool has_touch;
    bool has_audio;
} PblGenericBoardConfig;

/* ===== Memories, clocks and peripherals ===== */
typedef struct PblDevices {
    MemoryRegion flash;
    MemoryRegion psram;
    uint64_t psram_size;

    Clock *sysclk;
    Clock *refclk;
} PblDevices;

/* The psram-size property, of the PblDevices at @offset in the machine */
void pbl_devices_class_init(ObjectClass *oc, size_t offset);

/* The clocks and the memories: what the CPU needs to be there */
void pbl_devices_init_memory(PblDevices *s, MachineState *machine,
                             const PblGenericBoardConfig *cfg);

/* The peripherals, on the PBL_NUM_IRQS lines of @irqs */
void pbl_devices_init(PblDevices *s, MachineState *machine,
                      const PblGenericBoardConfig *cfg, qemu_irq *irqs);

#endif /* HW_MISC_PEBBLE_DEVICES_H */
