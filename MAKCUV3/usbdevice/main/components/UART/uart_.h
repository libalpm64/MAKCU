#ifndef MERGED_UART_SERIAL_H
#define MERGED_UART_SERIAL_H

// ==================================================
// Common Includes
// ==================================================
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "driver/uart.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "sdkconfig.h"

// ==================================================
// Additional Dependencies for USB/HID & Other Modules
// ==================================================
#include "usbd_core.h"
#include "usbd_hid.h"
#include "parse.h"
#include "ring.h"
#include "storage.h"
#include "RGB.h"
#include "Mouse_Commit.h"

// ==================================================
// Section 1: UART Protocol (UART1 / USB) Definitions
// ==================================================

// UART configuration for protocol (typically UART1)
#define EX_UART_NUM            UART_NUM_1
#define UART_BUF_SIZE          (2048)
#define UART_RD_BUF_SIZE       (2048)
#define UART_TX_BUF_SIZE       (2048)

#define UART_STATE_IDLE        0
#define UART_STATE_COMMAND     1
#define UART_STATE_LEN_LOW     2
#define UART_STATE_LEN_HIGH    3
#define UART_STATE_DATA        4
#define MIN_FULL_CONFIG_DESC_LENGTH 10 

#define UART_COMMAND_USB_CONNECT       0xA0
#define UART_COMMAND_USB_SETUP         0xA1
#define UART_COMMAND_USB_HID_DATA      0xA2
#define UART_COMMAND_HID_READY         0xA3
#define UART_COMMAND_USB_SET_SERIAL    0xA4
#define UART_COMMAND_USB_GET_SERIAL    0x1A
#define UART_COMMAND_USB_CONNECTED     0x20
#define UART_COMMAND_USB_DISCONNECTED  0x21


// Protocol Request/Response Structures
typedef struct {
    uint8_t start;
    uint8_t command;
    uint16_t len;
    uint8_t data[UART_RD_BUF_SIZE];
} uart_protocol_request_t;

typedef struct {
    uint8_t start;
    uint8_t command;
    uint16_t len;
    uint8_t data[UART_TX_BUF_SIZE];
} uart_protocol_response_t;

// HID parsing message structure
typedef struct {
    EndpointDescriptor *endpoint;
    const uint8_t *data;
    size_t length;
} HidParseMessage;

extern USB_MEM_ALIGNX uart_protocol_response_t g_uart_response;

// Function Prototypes for UART Protocol (UART1)
void uart1_protocol_init(void);
int uart_protocol_send_recv(uint8_t command, uint8_t *txbuf, size_t txlen, uint8_t *rxbuf, uint32_t *rxlen);
int uart_protocol_send_recv_usb_req(struct usb_setup_packet *setup, uint8_t* txbuf, size_t txlen, uint8_t *rxbuf, uint32_t *rxlen);
void handle_report_desc(DeviceInfo* device_info, EndpointDescriptor* endpoint, const uint8_t* data, size_t length);
void send_hid_ready_signal(void);
int uart_set_usb_serial(const char *serial_number);
int uart_get_usb_serial(uint8_t *buf, size_t buf_len, size_t *outlen);
extern void initialize_mouse_commit_task(void);
void initialize_all_commit_tasks(void);

extern void initialize_keyboard_commit_task();

extern const struct usb_descriptor usb_descriptor;

// ==================================================
// Section 2: Serial (UART0) Definitions
// ==================================================

// Serial (UART0) Frame & Communication Constants
#define MAX_FRAME_SIZE       600  
#define FRAME_HEADER_SIZE    2
#define KM_HEADER_SIZE       3 
#define KM_FOOTER_SIZE       6 
#define LENGTH_SIZE          2      
#define HEADER_SIZE          (FRAME_HEADER_SIZE + LENGTH_SIZE) 

#define RX_BUFFER_SIZE       2048
#define FRAME_QUEUE_LENGTH   50 // Increased from 10 to 50

#define BUTTON_GPIO          GPIO_NUM_0
#define DEBOUNCE_TIME        200
#define PRESS_WINDOW_MS      2000
#define REQUIRED_PRESSES     3 

// Extern constant definitions (define these in one source file)
extern const uint8_t STANDARD_HEADER[FRAME_HEADER_SIZE];
extern const uint8_t LEGACY_HEADER[FRAME_HEADER_SIZE];
extern const uint8_t EP0_HEADER[FRAME_HEADER_SIZE];
extern const uint8_t KM_HEADER[KM_HEADER_SIZE];
extern const uint8_t KM_FOOTER[KM_FOOTER_SIZE];
extern const uint8_t TERMINATOR_BYTES[];
extern const size_t NUM_TERMINATOR_BYTES;

// Global extern declarations for UART0 control
extern SemaphoreHandle_t serial0_semaphore;
extern bool is_115k;

// UART0 Data Types
#define MAX_FRAME_LENGTH (FRAME_HEADER_SIZE + 2 + MAX_FRAME_SIZE + KM_FOOTER_SIZE)

typedef struct {
    uint8_t frame[MAX_FRAME_LENGTH];
    size_t frame_length;
} uart0_fixed_message_t;

typedef struct {
    uint8_t *data;
    size_t length;
    uint8_t pool_index;
} uart0_frame_t;

typedef struct {
    uint8_t *data;
    int len;
} uart_data_t;

// Function Prototypes for Serial (UART0)
void Serial0_RX(const uint8_t *data, size_t size);
void triggerFlash(void);
void controlLedTask(void *pvParameters);
void buttonIsrHandler(void *arg);
void setupButtonISR(void);
void uart0_Send(void *pvParameters);
void uart0_in(void *pvParameters);
void flushSendQueue_UART0(void);
void flushSendQueue(void);
void setupUart0(void);
void Change_Serial0(uint32_t baud_rate);
void sendMessage0(const uint8_t *data, size_t length, bool use_header);


#endif // MERGED_UART_SERIAL_H