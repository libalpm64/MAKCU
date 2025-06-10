#ifndef COMMANDS_H
#define COMMANDS_H

#include <stdint.h>
#include "main.h"


#define MAX_DEVICES 10
#define HOST_FW_VERSION_RESPONSE 0x04




// External Variables
extern bool hid_ready;
extern bool device_start;
extern int last_connected_device_index;
extern void *device_ports[MAX_DEVICES];

// Command enum with uint8_t base
enum Command {
    LOG_START       = 0x16,
    HOST_FW_VERSION = 0x18,
    POLL            = 0x20,
    NOT_READY       = 0x60,
    READY           = 0x61,
    QUERY_PORTS     = 0x62,
    DEVICE_DESC     = 0x63,
    CONFIG_DESC     = 0x64,
    STRING_0        = 0x65,
    STRING_1        = 0x66,
    STRING_2        = 0x67,
    STRING_3        = 0x68,
    STRING_4        = 0x69,
    STRING_5        = 0x70,
    STRING_6        = 0x71,
    STRING_CUSTOM1  = 0x72,
    STRING_CUSTOM2  = 0x73,
    STRING_CUSTOM3  = 0x74,
    STRING_CUSTOM4  = 0x75,
    STRING_CUSTOM5  = 0x76,
    STRING_CUSTOM6  = 0x77,
    STRING_CUSTOM7  = 0x78,
    STRING_CUSTOM8  = 0x79,
    REPORT_DESC     = 0x80,
    RESET           = 0x81,
    NORMAL          = 0x82,
    START           = 0x83,
    OUT             = 0x84,
    SET_HOST_LOG    = 0x96

};

// Command Handling Functions
void handleCommand(const uint8_t *data, uint16_t size);
void reset_Device_mcu();
void query_valid_ports();
void EP0_commands(const uint8_t *data, uint16_t size);

// Descriptor Handling Functions
void print_raw_device_descriptor(struct usbh_hubport *hport);
void print_raw_config_descriptor(struct usbh_hubport *hport);
void send_langid_string(struct usbh_hubport *hport);
void send_manufacturer_string(struct usbh_hubport *hport);
void send_product_string(struct usbh_hubport *hport);
void send_serialnumber_string(struct usbh_hubport *hport);
void send_config_string(struct usbh_hubport *hport);
void send_interface_string(struct usbh_hubport *hport);
void send_os_string(struct usbh_hubport *hport);
void send_custom1_string(struct usbh_hubport *hport);
void send_custom2_string(struct usbh_hubport *hport);
void send_custom3_string(struct usbh_hubport *hport);
void send_custom4_string(struct usbh_hubport *hport);
void send_custom5_string(struct usbh_hubport *hport);
void send_custom6_string(struct usbh_hubport *hport);
void send_custom7_string(struct usbh_hubport *hport);
void send_custom8_string(struct usbh_hubport *hport);
void print_hid_report_descriptors(struct usbh_hubport *hport);
void handle_set_host_log(const uint8_t *data, uint16_t size);
extern void usbh_hid_run(struct usbh_hid *hid_class);

void send_device_fw_version();

#endif // COMMANDS_H
