/*
 * Pebble control protocol on the UART of an STM32 Pebble machine
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "qemu/osdep.h"
#include "hw/arm/stm32_common.h"
#include "hw/arm/pebble.h"
#include "pebble_control.h"

PebbleControl *pebble_control_create(Chardev *chr, Stm32Uart *uart)
{
    IOCanReadHandler *can_read;
    IOReadHandler *read;
    IOEventHandler *event;
    PebbleControl *s;

    if (!chr) {
        return NULL;
    }

    /* Save away the receive handlers that the uart installed into chr */
    stm32_uart_get_rcv_handlers(uart, &can_read, &read, &event);
    s = pebble_control_new(chr, uart, can_read, read, event,
                           pebble_set_button_state);
    /* Have the UART send writes to us */
    stm32_uart_set_write_handler(uart, s, pebble_control_write);

    return s;
}
