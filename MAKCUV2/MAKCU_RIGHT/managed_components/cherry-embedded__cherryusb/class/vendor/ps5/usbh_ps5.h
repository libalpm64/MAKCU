/*
 * Copyright (c) 2024, Till Harbaum
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef USBH_PS5_H
#define USBH_PS5_H

#include "usbh_core.h" // Ensure necessary USB host core definitions are included

// Constants for buffer sizes
#define MAX_PS5_BUFFER_SIZE 420

// External declarations for auxiliary functions
extern const uint16_t ps5_id_table[][2]; // Assuming you have a PS5 ID table like the Xbox

// PS5 class structures and management
struct usbh_ps5 {
    struct usbh_hubport *hport;                 /* Host port */
    struct usb_endpoint_descriptor *intin;       /* Interrupt IN endpoint */
    struct usb_endpoint_descriptor *intout;      /* Interrupt OUT endpoint */
    struct usbh_urb intin_urb;                   /* Interrupt IN URB */
    struct usbh_urb intout_urb;                  /* Interrupt OUT URB */

    uint8_t intf;                                /* Interface number */
    uint8_t minor;                               /* Minor device number */

    USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t g_ps5_buf[MAX_PS5_BUFFER_SIZE] __attribute__((aligned(4))); // Buffer for incoming and outgoing data
};

#ifdef __cplusplus
extern "C" {
#endif

// Declaration for the PS5 class driver
extern const struct usbh_class_driver ps5_class_driver;

// Function prototypes
int usbh_ps5_connect(struct usbh_hubport *hport, uint8_t intf);
int usbh_ps5_disconnect(struct usbh_hubport *hport, uint8_t intf);
void usbh_ps5_run(struct usbh_ps5 *ps5_class);
void usbh_ps5_stop(struct usbh_ps5 *ps5_class);

#ifdef __cplusplus
}
#endif

#endif /* USBH_PS5_H */
