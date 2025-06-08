/*
 * Copyright (c) 2024, Till Harbaum
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef USBH_XBOX_H
#define USBH_XBOX_H

#include "usbh_core.h" // Ensure necessary USB host core definitions are included

// Constants for buffer sizes
#define MAX_XBOX_BUFFER_SIZE 256


extern const uint16_t xbox_id_table[][2];

struct usbh_xbox {
    struct usbh_hubport *hport;
    struct usb_endpoint_descriptor *intin;  /* INTR IN endpoint */
    struct usb_endpoint_descriptor *intout; /* INTR OUT endpoint */
    struct usbh_urb intin_urb;              /* INTR IN URB */
    struct usbh_urb intout_urb;             /* INTR OUT URB */

    uint8_t intf;       /* Interface number */
    uint8_t minor;      /* Minor device number */

    USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t g_xbox_buf[MAX_XBOX_BUFFER_SIZE] __attribute__((aligned(4))); // Buffer for incoming data
};



#ifdef __cplusplus
extern "C" {
#endif

extern const struct usbh_class_driver xbox_class_driver;

// Function prototypes
int usbh_xbox_connect(struct usbh_hubport *hport, uint8_t intf);
int usbh_xbox_disconnect(struct usbh_hubport *hport, uint8_t intf);
void usbh_xbox_run(struct usbh_xbox *xbox_class);
void usbh_xbox_stop(struct usbh_xbox *xbox_class);

#ifdef __cplusplus
}
#endif

#endif /* USBH_XBOX_H */
