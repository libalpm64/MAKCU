#ifndef COMMAND1_H
#define COMMAND1_H

#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "usbd_core.h"
#include "usbd_hid.h"
#include "parse.h"
#include "d_usb.h"
#include "RGB.h"
#include "log1.h"
#include "storage.h"






typedef enum {
    X_MOVE          = 0x01,
    Y_MOVE          = 0x02,
    Z_MOVE          = 0x03,
    P_MOVE          = 0x04,
    T_MOVE          = 0x05,
    BUTTON_DOWN     = 0x06,
    BUTTON_UP       = 0x07,
    BUTTON_CLICK    = 0x08,
    LOCKS           = 0x09,
    REPORT          = 0x10,
    COMMAND_SIZE    = 0x11,
    MCU_VERSION     = 0x12,

    LOG_START       = 0x16,
    DEV_FW_VERSION  = 0x17,
    HOST_FW_VERSION = 0x18,
    HOST_FW_VERSION_RESPONSE = 0x19,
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
    MOUSE           = 0x74,
    FIRMWARE_UP     = 0x76,
    KM_COMMAND      = 0x2E,

    LOG_NONE        = 0x90,
    LOG_INFO        = 0x91,
    LOG_WARN        = 0x92,
    LOG_DEBUG       = 0x93,
    LOG_RAW         = 0x94,
    LOG_ERROR       = 0x95,

    LOG_HOST_TOGGLE = 0x96,
    

    // Host return log
    LOG_HOST_RETURN     = 0xA3,
    GET_BAUD_RATE       = 0xA4,
    SET_BAUD_RATE       = 0xA5,
    GET_DEV_LOG         = 0xA6,
    SET_DEV_LOG         = 0xA7,
    AIO_CONNECTED       = 0xA8,
    REQUEST_DEVICE_MAKE = 0xA9,
    REQUEST_DEVICE_MODEL= 0xAA
    
} Command;

extern TaskHandle_t readyTaskHandle;

void MCU_Commands(const uint8_t *data, uint16_t size);
void EP0_commands(const uint8_t *data, uint16_t size);
void handle_operation_commands(const uint8_t *data, uint16_t size);
void command_task(void *pvParameters);
void usbd_event_handler(uint8_t busid, uint8_t event);
void handle_device_desc(const uint8_t *data, uint16_t length);
void handle_config_desc(const uint8_t *data, uint16_t length);
void handle_string_0(const uint8_t *data, uint16_t length);
void handle_string_1(const uint8_t *data, uint16_t length);
void handle_string_2(const uint8_t *data, uint16_t length);
void handle_string_3(const uint8_t *data, uint16_t length);
void handle_string_4(const uint8_t *data, uint16_t length);
void handle_string_5(const uint8_t *data, uint16_t length);
void handle_string_6(const uint8_t *data, uint16_t length);
void handle_endpoint_transfer(const uint8_t* data, uint16_t length);
void consolidate_descriptors();
void generic_out_callback(uint8_t busid, uint8_t ep, uint32_t nbytes);
void initUSB();
void init_usb_queue();
void create_command_task(TaskHandle_t *taskHandle);
void reset_Device_mcu();
extern void KM_Command(const uint8_t *frame_data, size_t frameSize);
extern void initialize_Queue();
extern void rgb_led_flash();

void handle_device_model_response();
void handle_device_make_response();

void reset_Host_mcu();
void reset_Device_mcu();
//log1
extern void toggle_host_logging(const uint8_t *response, uint16_t response_size);
extern void handle_host_log(const uint8_t *payload, uint16_t payload_size);

#endif // COMMAND1_H
