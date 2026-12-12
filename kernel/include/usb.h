/*
 * usb.h — The USB keyboard (kernel/usb.c): an xHCI controller found on PCI.
 */
#ifndef USB_H
#define USB_H

void usb_init(void);    /* Finds the controller and a keyboard; says what it found */
void usb_poll(void);    /* On every timer tick: hands new key presses to the tty */

#endif
