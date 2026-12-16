/*
 * Pebble "remote control" module
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef HW_MISC_PEBBLE_CONTROL_H
#define HW_MISC_PEBBLE_CONTROL_H

#include "qemu/typedefs.h"
#include "chardev/char-fe.h"

typedef struct PebbleControl PebbleControl;

typedef void (*PebbleControlButtons)(uint32_t button_state);

/* Create a pebble_control that sits between a Chardev and a UART of the
 * emulated Pebble, which must then send what it writes to
 * pebble_control_write().
 * chr: the chardev connected to the host (e.g. serial_hd(1))
 * uart: the UART, as its receive handlers take it
 * uart_can_read, uart_read, uart_event: the receive handlers of the UART
 * buttons: what takes the state of the buttons the host sets
 */
PebbleControl *pebble_control_new(Chardev *chr, void *uart,
                                  IOCanReadHandler *uart_can_read,
                                  IOReadHandler *uart_read,
                                  IOEventHandler *uart_event,
                                  PebbleControlButtons buttons);

/* Write handler of the UART, with the PebbleControl as opaque */
int pebble_control_write(void *opaque, const uint8_t *buf, int len);

void pebble_control_send_vibe_notification(PebbleControl *s, bool on);

#endif /* HW_MISC_PEBBLE_CONTROL_H */
