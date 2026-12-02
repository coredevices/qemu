/*
 * Pebble Touch Controller
 *
 * Simple touch input device for Pebble generic machines. Receives mouse
 * events from QemuConsole and provides touch coordinates, in pixels of the
 * geometry the display uses.
 *
 * Registers (0x1000 region):
 *   0x00 STATE   - Bit 0: finger down
 *   0x04 X       - Touch X coordinate (16-bit)
 *   0x08 Y       - Touch Y coordinate (16-bit)
 *   0x0C INTCTRL - Bit 0: touch event IRQ enable
 *   0x10 INTSTAT - Bit 0: touch event occurred (write 1 to clear)
 *
 * Copyright (c) 2026 Core Devices LLC
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "qapi/error.h"
#include "qemu/log.h"
#include "hw/irq.h"
#include "hw/sysbus.h"
#include "hw/qdev-properties.h"
#include "hw/display/pebble_display.h"
#include "ui/console.h"
#include "ui/input.h"

#define TYPE_PEBBLE_TOUCH "pebble-touch"
OBJECT_DECLARE_SIMPLE_TYPE(PblTouch, PEBBLE_TOUCH)

/* Register offsets */
#define TOUCH_STATE    0x00
#define TOUCH_X        0x04
#define TOUCH_Y        0x08
#define TOUCH_INTCTRL  0x0C
#define TOUCH_INTSTAT  0x10

#define INT_TOUCH_EVENT (1 << 0)

struct PblTouch {
    SysBusDevice parent_obj;

    MemoryRegion iomem;
    qemu_irq irq;

    uint32_t state;     /* bit 0: finger down */
    uint32_t x;
    uint32_t y;
    uint32_t intctrl;
    uint32_t intstat;

    DeviceState *display;

    QemuInputHandlerState *input_handler;
};

static void pbl_touch_update_irq(PblTouch *s)
{
    qemu_set_irq(s->irq, (s->intctrl & INT_TOUCH_EVENT) &&
                          (s->intstat & INT_TOUCH_EVENT));
}

static void pbl_touch_input_event(DeviceState *dev, QemuConsole *src,
                                   InputEvent *evt)
{
    PblTouch *s = PEBBLE_TOUCH(dev);

    if (evt->type == INPUT_EVENT_KIND_BTN) {
        InputBtnEvent *btn = evt->u.btn.data;
        if (btn->button == INPUT_BUTTON_LEFT) {
            if (btn->down) {
                s->state = 1;
            } else {
                s->state = 0;
            }
            s->intstat |= INT_TOUCH_EVENT;
            pbl_touch_update_irq(s);
        }
    } else if (evt->type == INPUT_EVENT_KIND_ABS) {
        InputMoveEvent *move = evt->u.abs.data;
        uint32_t width, height;

        pebble_display_get_size(s->display, &width, &height);
        if (move->axis == INPUT_AXIS_X) {
            s->x = move->value * width / INPUT_EVENT_ABS_MAX;
        } else if (move->axis == INPUT_AXIS_Y) {
            s->y = move->value * height / INPUT_EVENT_ABS_MAX;
        }
        if (s->state) {
            s->intstat |= INT_TOUCH_EVENT;
            pbl_touch_update_irq(s);
        }
    }
}

static const QemuInputHandler pbl_touch_input_handler = {
    .name  = "Pebble Touch",
    .mask  = INPUT_EVENT_MASK_BTN | INPUT_EVENT_MASK_ABS,
    .event = pbl_touch_input_event,
};

/* === Register access === */

static uint64_t pbl_touch_read(void *opaque, hwaddr offset, unsigned size)
{
    PblTouch *s = opaque;

    switch (offset) {
    case TOUCH_STATE:
        return s->state;
    case TOUCH_X:
        return s->x;
    case TOUCH_Y:
        return s->y;
    case TOUCH_INTCTRL:
        return s->intctrl;
    case TOUCH_INTSTAT:
        return s->intstat;
    default:
        qemu_log_mask(LOG_GUEST_ERROR,
                      "pebble-touch: bad read offset 0x%" HWADDR_PRIx "\n",
                      offset);
        return 0;
    }
}

static void pbl_touch_write(void *opaque, hwaddr offset,
                             uint64_t value, unsigned size)
{
    PblTouch *s = opaque;

    switch (offset) {
    case TOUCH_INTCTRL:
        s->intctrl = value & INT_TOUCH_EVENT;
        pbl_touch_update_irq(s);
        break;
    case TOUCH_INTSTAT:
        s->intstat &= ~value;
        pbl_touch_update_irq(s);
        break;
    default:
        qemu_log_mask(LOG_GUEST_ERROR,
                      "pebble-touch: bad write offset 0x%" HWADDR_PRIx "\n",
                      offset);
        break;
    }
}

static const MemoryRegionOps pbl_touch_ops = {
    .read = pbl_touch_read,
    .write = pbl_touch_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid.min_access_size = 4,
    .valid.max_access_size = 4,
};

static void pbl_touch_realize(DeviceState *dev, Error **errp)
{
    PblTouch *s = PEBBLE_TOUCH(dev);

    if (!s->display) {
        error_setg(errp, "pebble-touch: no display");
        return;
    }

    s->input_handler = qemu_input_handler_register(dev,
                                                    &pbl_touch_input_handler);
    qemu_input_handler_activate(s->input_handler);
}

static void pbl_touch_init(Object *obj)
{
    PblTouch *s = PEBBLE_TOUCH(obj);

    memory_region_init_io(&s->iomem, obj, &pbl_touch_ops, s,
                          "pebble-touch", 0x1000);
    sysbus_init_mmio(SYS_BUS_DEVICE(obj), &s->iomem);
    sysbus_init_irq(SYS_BUS_DEVICE(obj), &s->irq);
}

static void pbl_touch_reset(DeviceState *dev)
{
    PblTouch *s = PEBBLE_TOUCH(dev);

    s->state = 0;
    s->x = 0;
    s->y = 0;
    s->intctrl = 0;
    s->intstat = 0;
}

static const Property pbl_touch_properties[] = {
    DEFINE_PROP_LINK("display", PblTouch, display, TYPE_PEBBLE_DISPLAY,
                     DeviceState *),
};

static void pbl_touch_class_init(ObjectClass *klass, const void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);

    dc->realize = pbl_touch_realize;
    device_class_set_legacy_reset(dc, pbl_touch_reset);
    device_class_set_props(dc, pbl_touch_properties);
}

static const TypeInfo pbl_touch_info = {
    .name          = TYPE_PEBBLE_TOUCH,
    .parent        = TYPE_SYS_BUS_DEVICE,
    .instance_size = sizeof(PblTouch),
    .instance_init = pbl_touch_init,
    .class_init    = pbl_touch_class_init,
};

static void pbl_touch_register_types(void)
{
    type_register_static(&pbl_touch_info);
}

type_init(pbl_touch_register_types)
