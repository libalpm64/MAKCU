#include "uart_protocol.h"
#include "hal/uart_ll.h"

//#define DEBUG
#ifdef DEBUG
const char *UART_TAG = "uart_events";
#endif

USB_MEM_ALIGNX struct uart_protocol_request g_uart_request;
USB_MEM_ALIGNX struct uart_protocol_response g_uart_response;
QueueHandle_t uart1_queue;

// makcu devkit
int UART_TX_PIN = 1;
int UART_RX_PIN = 2;

// esp ETH
//int UART_TX_PIN = 6;
//int UART_RX_PIN = 5;

static void uart_event_task(void *pvParameters) {
    uart_event_t event;
    uint16_t state = UART_STATE_IDLE;
    uint16_t len = 0, offset = 0;
    uint8_t data;

    for (;;) {
        if (xQueueReceive(uart1_queue, &event, portMAX_DELAY)) {
            switch (event.type) {
                case UART_DATA:
                    while (event.size--) {
                        uart_read_bytes(EX_UART_NUM, &data, 1, portMAX_DELAY);
                        switch (state) {
                            case UART_STATE_IDLE:
                                if (data == UART_START_BYTE) {
                                    g_uart_request.start = data;
                                    state = UART_STATE_COMMAND;
                                }
                                break;
                            case UART_STATE_COMMAND:
                                g_uart_request.command = data;
                                state = UART_STATE_LEN_LOW;
                                break;
                            case UART_STATE_LEN_LOW:
                                len = data;
                                state = UART_STATE_LEN_HIGH;
                                break;
                            case UART_STATE_LEN_HIGH:
                                len |= (data << 8);
                                g_uart_request.len = len;
                                offset = 0;
                                state = (len == 0) ? UART_STATE_IDLE : UART_STATE_DATA;
                                if (len == 0) uart_protocol_handle(&g_uart_request);
                                break;
                            case UART_STATE_DATA:
                                g_uart_request.data[offset++] = data;
                                if (offset == len) {
                                    state = UART_STATE_IDLE;
                                    uart_protocol_handle(&g_uart_request);
                                }
                                break;
                        }
                    }
                    break;
                case UART_FIFO_OVF:
                case UART_BUFFER_FULL:
                    uart_flush_input(EX_UART_NUM);
                    xQueueReset(uart1_queue);
                    break;
                default:
                    break;
            }
        }
    }
}

void uart_protocol_init(void) {
#ifdef DEBUG
    esp_log_level_set(UART_TAG, ESP_LOG_INFO);
#endif
    uart_config_t uart_config = {
        .baud_rate = 5000000,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    uart_driver_install(EX_UART_NUM, UART_BUF_SIZE * 2, UART_BUF_SIZE * 2, 20, &uart1_queue, 0);
    uart_param_config(EX_UART_NUM, &uart_config);
    uart_set_pin(EX_UART_NUM, UART_TX_PIN, UART_RX_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);

    xTaskCreate(uart_event_task, "uart_event_task", 4096, NULL, 4, NULL);
    xTaskCreate(usb_setup_monitor_task, "usb_setup_monitor", 4096, NULL, 3, NULL);
}

void uart_protocol_send(const uint8_t *data, uint16_t len) {
#ifdef DEBUG
    ESP_LOG_BUFFER_HEX(UART_TAG, data, len);
#endif
    uart_write_bytes(EX_UART_NUM, (const char *)data, len);
    trigger_flash(LED_TYPE_BOTH, 1, 40, false);
}

void uart_protocol_send_direct(const uint8_t *data, uint16_t len) {
    uart_dev_t *uart = &UART1;
    size_t fifo_len = uart_ll_get_txfifo_len(uart);
    if (fifo_len >= len) {
        uart_ll_write_txfifo(uart, data, len);
    } else {
#ifdef DEBUG
        ESP_LOGE(UART_TAG, "FIFO full, dropping %d bytes (available: %d)", len, fifo_len);
#endif
    }
}