/*
 * Copyright (c) 2022, sakumisu
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef USBD_HID_H
#define USBD_HID_H

#include "usb_hid.h"

#ifdef __cplusplus
extern "C" {
#endif

/*---------------------------------------------------------------------------
 * HID Interface Initialization
 *---------------------------------------------------------------------------
 */

/**
 * @brief Initializes the HID interface driver.
 *
 * This function sets up the HID interface with the provided descriptor.
 *
 * @param busid     USB bus identifier.
 * @param intf      Pointer to the USB interface structure.
 * @param desc      Pointer to the HID report descriptor.
 * @param desc_len  Length of the HID report descriptor.
 * @return Pointer to the initialized USB interface structure.
 */
struct usbd_interface *usbd_hid_init_intf(uint8_t busid, struct usbd_interface *intf, const uint8_t *desc, uint32_t desc_len);

/*---------------------------------------------------------------------------
 * Descriptor Registration APIs
 *---------------------------------------------------------------------------
 */

/**
 * @brief Registers a HID descriptor for a specific interface.
 *
 * @param busid    USB bus identifier.
 * @param intf_num Interface number.
 * @param desc     Pointer to the HID descriptor.
 */
void usbd_hid_descriptor_register(uint8_t busid, uint8_t intf_num, const uint8_t *desc);

/**
 * @brief Registers a HID report descriptor for a specific interface.
 *
 * @param busid     USB bus identifier.
 * @param intf_num  Interface number.
 * @param desc      Pointer to the HID report descriptor.
 * @param desc_len  Length of the HID report descriptor.
 */
void usbd_hid_report_descriptor_register(uint8_t busid, uint8_t intf_num, const uint8_t *desc, uint32_t desc_len);

/*---------------------------------------------------------------------------
 * HID Request Handling APIs
 *---------------------------------------------------------------------------
 */

/**
 * @brief Handles the HID Get Report request.
 *
 * Retrieves a report from the HID device.
 *
 * @param busid       USB bus identifier.
 * @param intf        Interface number.
 * @param report_id   Report ID.
 * @param report_type Report type (Input, Output, Feature).
 * @param data        Pointer to the data buffer where the report will be stored.
 * @param len         Pointer to the length of the data buffer.
 */
void usbd_hid_get_report(uint8_t busid, uint8_t intf, uint8_t report_id, uint8_t report_type, uint8_t **data, uint32_t *len);

/**
 * @brief Handles the HID Get Idle request.
 *
 * Retrieves the current idle rate for a specific report.
 *
 * @param busid     USB bus identifier.
 * @param intf      Interface number.
 * @param report_id Report ID.
 * @return Current idle rate.
 */
uint8_t usbd_hid_get_idle(uint8_t busid, uint8_t intf, uint8_t report_id);

/**
 * @brief Handles the HID Get Protocol request.
 *
 * Retrieves the current protocol (Boot or Report) used by the HID device.
 *
 * @param busid USB bus identifier.
 * @param intf  Interface number.
 * @return Current protocol.
 */
uint8_t usbd_hid_get_protocol(uint8_t busid, uint8_t intf);

/**
 * @brief Handles the HID Set Report request.
 *
 * Sends a report to the HID device.
 *
 * @param busid       USB bus identifier.
 * @param intf        Interface number.
 * @param report_id   Report ID.
 * @param report_type Report type (Input, Output, Feature).
 * @param report      Pointer to the report data.
 * @param report_len  Length of the report data.
 */
void usbd_hid_set_report(uint8_t busid, uint8_t intf, uint8_t report_id, uint8_t report_type, uint8_t *report, uint32_t report_len);

/**
 * @brief Handles the HID Set Idle request.
 *
 * Sets the idle rate for a specific report.
 *
 * @param busid     USB bus identifier.
 * @param intf      Interface number.
 * @param report_id Report ID.
 * @param duration  Idle duration.
 */
void usbd_hid_set_idle(uint8_t busid, uint8_t intf, uint8_t report_id, uint8_t duration);

/**
 * @brief Handles the HID Set Protocol request.
 *
 * Sets the protocol (Boot or Report) for the HID device.
 *
 * @param busid    USB bus identifier.
 * @param intf     Interface number.
 * @param protocol Protocol to set.
 */
void usbd_hid_set_protocol(uint8_t busid, uint8_t intf, uint8_t protocol);

#ifdef __cplusplus
}
#endif

#endif /* USBD_HID_H */
