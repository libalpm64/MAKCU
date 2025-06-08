/*
 * Copyright (c) 2022, sakumisu
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef USBH_HID_H
#define USBH_HID_H

#include "usb_hid.h"

/* Debug Tag Configuration */
#undef USB_DBG_TAG
#define USB_DBG_TAG "usbh_hid"

/* Device Naming Format */
#define DEV_FORMAT "/dev/input%d"

/* Descriptor Field Offsets */
#define DESC_bLength         0
#define DESC_bDescriptorType 1

/* Interface Descriptor Field Offsets */
#define INTF_DESC_bInterfaceNumber  2
#define INTF_DESC_bAlternateSetting 3




struct usbh_hid {
    struct usbh_hubport *hport;
    struct usb_endpoint_descriptor *intin;  /* INTR IN endpoint */
    struct usb_endpoint_descriptor *intout; /* INTR OUT endpoint */
    struct usbh_urb intin_urb;              /* INTR IN urb */
    struct usbh_urb intout_urb;             /* INTR OUT urb */

    uint8_t report_desc[512];               // HID report descriptor
    uint16_t report_size;                   // Size of the report descriptor

    uint8_t protocol;
    uint8_t intf;                           // Interface number
    uint8_t minor;

    void *user_data;

    // Fields to store parsed report data
    uint8_t buttons[16];                    // 16 bytes for up to 128 buttons (1 bit per button)
    
    int16_t x_disp;                         // X displacement (up to 16 bits)
    int16_t y_disp;                         // Y displacement (up to 16 bits)
    int16_t wheel_disp;                     // Wheel displacement (up to 16 bits)

    // Index and size for each field
    uint8_t buttons_index;                  // Start index for buttons in the report
    uint8_t x_index;                        // Start index for X displacement in the report
    uint8_t y_index;                        // Start index for Y displacement in the report
    uint8_t wheel_index;                    // Start index for Wheel displacement in the report

    uint8_t x_size;                         // Size of X displacement in bits (8, 12, or 16)
    uint8_t y_size;                         // Size of Y displacement in bits (8, 12, or 16)
    uint8_t wheel_size;                     // Size of Wheel displacement in bits (8, 12, or 16)
};



#ifdef __cplusplus
extern "C" {
#endif

int usbh_hid_set_idle(struct usbh_hid *hid_class, uint8_t report_id, uint8_t duration);
int usbh_hid_get_idle(struct usbh_hid *hid_class, uint8_t *buffer);
int usbh_hid_set_report(struct usbh_hid *hid_class, uint8_t report_type, uint8_t report_id, uint8_t *buffer, uint32_t buflen);
int usbh_hid_get_report(struct usbh_hid *hid_class, uint8_t report_type, uint8_t report_id, uint8_t *buffer, uint32_t buflen);

void usbh_hid_run(struct usbh_hid *hid_class);
void usbh_hid_stop(struct usbh_hid *hid_class);
extern struct usbh_hid g_hid_class[CONFIG_USBHOST_MAX_HID_CLASS];


#ifdef __cplusplus
}
#endif

#endif /* USBH_HID_H */

