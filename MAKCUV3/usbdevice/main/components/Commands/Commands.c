#include "Commands.h"
#include "makcu_api.h" // Add this to include Command_8bit

#include "freertos/task.h"
#include "esp_log.h"
#include "esp_system.h"
#include "e_fuse.h"
#include "driver/gpio.h"
#include <stdint.h>
#include <string.h>
#include "parse.h"
#include "queue.h"

//#define DEBUG
// Define a tag for logging
#define KM_TAG "uart_command"

void Serial0_RX(const uint8_t *data, size_t size) {
    // Process the received data
    uart0_commands(data, size);
}

//----------------------------------------------
// Main operation command handler
//----------------------------------------------
void uart0_commands(const uint8_t *data, size_t size) {
    if (size < 1) {
        return;
    }

    Command response = (Command)data[0];
    const uint8_t *payload = data + 1;
    size_t payload_size = size - 1;

    // Dispatch command to appropriate handler
    switch (response) {
        case HELLO_MAKCU:
#ifdef DEBUG
            ESP_LOGD(KM_TAG, "Received HELLO_MAKCU command");
#endif
            return_hello();
            break;

        case KM_COMMAND:
#ifdef DEBUG
            ESP_LOGD(KM_TAG, "Received KM_COMMAND, payload size: %d", payload_size);
#endif
            KM_Command(payload, payload_size);
            break;

        case GET_BAUD_RATE:
#ifdef DEBUG
            ESP_LOGD(KM_TAG, "Received GET_BAUD_RATE command, payload size: %d", payload_size);
#endif
            handle_get_baud_rate(payload, payload_size);
            break;

        case SET_BAUD_RATE:
#ifdef DEBUG
            ESP_LOGD(KM_TAG, "Received SET_BAUD_RATE command, payload size: %d", payload_size);
#endif
            handle_set_baud_rate(payload, payload_size);
            break;

        case MAKCU_API:
#ifdef DEBUG
            ESP_LOGD(KM_TAG, "Received MAKCU_API command, payload size: %d", payload_size);
#endif
          //  Makcu_api_Commands(payload, payload_size);
            break;

        default:
#ifdef DEBUG
            ESP_LOGE(KM_TAG, "Received unknown command: %d (0x%02X)", response, response);
#endif
            handle_unknown_command(response, payload, payload_size);
            break;
    }
}

void handle_get_baud_rate(const uint8_t *payload, size_t payload_size) {
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "Executing GET_BAUD_RATE");
    ESP_LOGD(KM_TAG, "Payload size: %d", payload_size);
#endif

    int32_t baud_rate = 0;
    esp_err_t err = nvs_get_baud_rate(&baud_rate);
    if (err == ESP_OK) {
#ifdef DEBUG
        ESP_LOGD(KM_TAG, "Baud Rate: %" PRId32, baud_rate);
        ESP_LOGI(KM_TAG, "Retrieved baud rate: %" PRId32, baud_rate);
#endif
    } else {
#ifdef DEBUG
        ESP_LOGE(KM_TAG, "Failed to get baud rate, error: %d", err);
        ESP_LOGE(KM_TAG, "Failed to retrieve baud rate from NVS: %s", esp_err_to_name(err));
#endif
    }
}

void handle_set_baud_rate(const uint8_t *payload, size_t payload_size) {
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "Executing SET_BAUD_RATE");
    ESP_LOGD(KM_TAG, "Payload size: %d", payload_size);
#endif

    if (payload_size < sizeof(uint32_t)) {
#ifdef DEBUG
        ESP_LOGE(KM_TAG, "Invalid payload size for SET_BAUD_RATE.");
        ESP_LOGE(KM_TAG, "SET_BAUD_RATE failed: payload size (%d) is less than %zu bytes.", payload_size, sizeof(uint32_t));
#endif
        return;
    }

    uint32_t baud_rate = 0;
    memcpy(&baud_rate, payload, sizeof(uint32_t));

#ifdef DEBUG
    ESP_LOGD(KM_TAG, "Attempting to set baud rate to: %lu", baud_rate);
#endif

    Change_Serial0(baud_rate);
}

void handle_unknown_command(Command response, const uint8_t *payload, size_t payload_size) {
#ifdef DEBUG
    ESP_LOGE(KM_TAG, "Received unknown command: %d (0x%02X)", response, response);
    ESP_LOGD(KM_TAG, "Payload size: %d bytes", payload_size);

    if (payload_size > 0) {
        for (size_t i = 0; i < payload_size; i++) {
            ESP_LOGD(KM_TAG, "Payload byte %zu: 0x%02X", i, payload[i]);
        }
    } else {
        ESP_LOGD(KM_TAG, "No payload received for this command.");
    }
#endif

    char payload_log[256];
    size_t max_log_size = sizeof(payload_log) - 1;
    size_t log_size = payload_size < max_log_size ? payload_size : max_log_size;

    for (size_t i = 0; i < log_size; i++) {
        snprintf(&payload_log[i * 3], 4, "%02X ", payload[i]);
    }
    payload_log[log_size * 3] = '\0';
#ifdef DEBUG
    ESP_LOGE(KM_TAG, "Payload (hex): %s", payload_log);
#endif
}

void return_hello(void) {
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "Sending HELLO_MAKCU response");
#endif
    uint8_t buf[1] = { (uint8_t)HELLO_MAKCU };
    sendMessage0(buf, sizeof(buf), true);
}
