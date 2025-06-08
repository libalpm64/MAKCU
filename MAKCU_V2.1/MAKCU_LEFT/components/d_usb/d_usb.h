#ifndef D_USB_H
#define D_USB_H

#include "parse.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>
#include "Serial.h"
#include "Commands.h"
#include "freertos/FreeRTOS.h"  
#include "freertos/task.h"     


#define EMPTY_STRING_DESC_LENGTH    2
#define EMPTY_STRING_DESC           {0x02, 0x03}
#define TAG "USB_DESCRIPTOR"
#define MAX_BUFFER_SIZE             64
#define ESP_USBD_BASE               0x60080000
#define MAX_DESCRIPTOR_ENTRIES 8
#define MAX_ENDPOINT_DESCRIPTORS 10


extern struct usbd_interface interfaces[MAX_INTERFACES];
extern int endpoint_lookup[MAX_ENDPOINTS][MAX_DESCRIPTOR_ENTRIES];







void initUSB(void);
void initialize_endpoint_lookup();
void handle_device_desc(const uint8_t *data, uint16_t length);
void handle_config_desc(const uint8_t *data, uint16_t length);
void handle_string_0(const uint8_t *data, uint16_t length);
void handle_string_1(const uint8_t *data, uint16_t length);
void handle_string_2(const uint8_t *data, uint16_t length);
void handle_string_3(const uint8_t *data, uint16_t length);
void handle_string_custom1(const uint8_t *data, uint16_t length);
void handle_string_custom2(const uint8_t *data, uint16_t length);
void handle_string_custom3(const uint8_t *data, uint16_t length);
void handle_string_custom4(const uint8_t *data, uint16_t length);
void handle_string_custom5(const uint8_t *data, uint16_t length);
void handle_string_custom6(const uint8_t *data, uint16_t length);
void handle_string_custom7(const uint8_t *data, uint16_t length);
void handle_string_custom8(const uint8_t *data, uint16_t length);
extern uint8_t in_buffer[MAX_BUFFER_SIZE];
extern uint8_t out_buffer[MAX_BUFFER_SIZE];
void consolidate_descriptors(void);
void setup_interfaces(uint8_t endpoint_index, const uint8_t* report_desc, uint16_t report_desc_length);
void configure_endpoints(DeviceInfo* device_info, uint8_t endpoint_index);
void handle_report_desc(DeviceInfo* device_info, const uint8_t* data, uint16_t length);
void generic_out_callback(uint8_t busid, uint8_t ep, uint32_t nbytes);
extern void usbd_event_handler(uint8_t busid, uint8_t event);
extern bool parse_hid_report(EndpointDescriptor* endpoint, const uint8_t* report_desc, uint16_t length);
extern void usb_transfer_complete_callback(uint8_t busid, uint8_t ep, uint32_t status);
extern void log_init(void);

#endif // D_USB_H

