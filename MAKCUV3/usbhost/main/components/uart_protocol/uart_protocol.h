#ifndef UART_PROTOCOL_H
#define UART_PROTOCOL_H

#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "usbh_core.h"
#include "RGB.h"

#define EX_UART_NUM         UART_NUM_1
#define UART_BUF_SIZE       2048
#define UART_START_BYTE     0x5A
#define MAX_SERIAL_LENGTH   20
#define MAX_STRING_LENGTH   64
#define MAX_ENDPOINTS       6

#define UART_STATE_IDLE     0
#define UART_STATE_COMMAND  1
#define UART_STATE_LEN_LOW  2
#define UART_STATE_LEN_HIGH 3
#define UART_STATE_DATA     4

#define UART_COMMAND_USB_CONNECT    0xA0
#define UART_COMMAND_USB_SETUP      0xA1
#define UART_COMMAND_USB_HID_DATA   0xA2
#define UART_COMMAND_HID_READY      0xA3
#define UART_COMMAND_USB_SET_SERIAL 0xA4
#define UART_COMMAND_USB_GET_SERIAL 0x1A
#define UART_COMMAND_USB_CONNECTED     0x20
#define UART_COMMAND_USB_DISCONNECTED  0x21

struct uart_protocol_request {
    uint8_t start;
    uint8_t command;
    uint16_t len;
    uint8_t data[UART_BUF_SIZE];
};

struct uart_protocol_response {
    uint8_t start;
    uint8_t command;
    uint16_t len;
    uint8_t data[UART_BUF_SIZE];
};

typedef struct {
    uint16_t vid;
    uint16_t pid;
    bool vid_pid_parsed;
    bool make_parsed;
    bool model_parsed;
    bool serial_parsed;
    bool change_serial;
    char make[MAX_STRING_LENGTH];
    char model[MAX_STRING_LENGTH];
    char serial[MAX_STRING_LENGTH];
    char changed_serial[MAX_STRING_LENGTH];
} usb_device_info_t;

extern struct uart_protocol_request g_uart_request;
extern struct uart_protocol_response g_uart_response;
extern QueueHandle_t uart1_queue;
extern bool hid_ready;
extern volatile bool usb_setup_ready;
extern uint8_t serial_number_index;
extern uint8_t manufacturer_index;
extern uint8_t product_index;
extern usb_device_info_t g_usb_device_info;

// Function prototypes
void uart_protocol_init(void);
void uart_protocol_send(const uint8_t *data, uint16_t len);
void uart_protocol_handle(struct uart_protocol_request *request);
void usb_setup_monitor_task(void *pvParameters);
bool set_binterval_in_response(uint8_t *data, uint16_t *len, uint8_t new_binterval);
bool set_string_in_response(uint8_t *data, uint16_t *len, const char *new_string);
void reset_usb_device_info(void);
char* get_active_mouse_make_model(void);
void uart_protocol_send_direct(const uint8_t *data, uint16_t len);

// Command handler prototypes
void handle_usb_connect(struct uart_protocol_response *response);
void handle_usb_setup(struct uart_protocol_request *request, struct uart_protocol_response *response);
void handle_hid_ready(struct uart_protocol_response *response);
void handle_usb_set_serial(struct uart_protocol_request *request, struct uart_protocol_response *response);
void handle_usb_get_serial(struct uart_protocol_response *response);
void handle_default(struct uart_protocol_response *response);

int uart_protocol_send_recv(uint8_t command, const uint8_t *txbuf, uint16_t txlen, uint8_t *rxbuf, uint32_t *rxlen);
void uart_protocol_send_direct(const uint8_t *data, uint16_t len);


#endif // UART_PROTOCOL_H