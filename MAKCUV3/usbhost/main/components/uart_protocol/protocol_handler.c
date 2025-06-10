#include "uart_protocol.h"
#include "esp_log.h"

//#define DEBUG
#ifdef DEBUG
const char *TAG = "uart_events";
#endif

void uart_protocol_handle(struct uart_protocol_request *request) {
    g_uart_response.start = UART_START_BYTE;
    g_uart_response.command = request->command;
    g_uart_response.len = 0;

    switch (request->command) {
        case UART_COMMAND_USB_CONNECT:
            handle_usb_connect(&g_uart_response);
            break;
        case UART_COMMAND_USB_SETUP:
            handle_usb_setup(request, &g_uart_response);
            break;
        case UART_COMMAND_HID_READY:
            handle_hid_ready(&g_uart_response);
            break;
        case UART_COMMAND_USB_SET_SERIAL:
            handle_usb_set_serial(request, &g_uart_response);
            break;
        case UART_COMMAND_USB_GET_SERIAL:
            handle_usb_get_serial(&g_uart_response);
            break;
        default:
            handle_default(&g_uart_response);
            break;
    }

#ifdef DEBUG
    ESP_LOGI(TAG, "Processed command 0x%02x, response len=%d", request->command, g_uart_response.len);
#endif

    uart_protocol_send((const uint8_t *)&g_uart_response, g_uart_response.len + 4);
}