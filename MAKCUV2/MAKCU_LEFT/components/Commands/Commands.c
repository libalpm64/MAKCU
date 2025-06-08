#include "Commands.h"
#include "Serial.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_system.h"
#include "e_fuse.h"
#include "driver/gpio.h"
#include <stdint.h>
#include <string.h>
#include "esp_timer.h"
#include "parse.h"
#include "queue.h"
#include "main.h"


#define MAX_INTERFACES 6


struct usbd_interface interfaces[MAX_INTERFACES];
TaskHandle_t readyTaskHandle = NULL;
volatile bool shouldRunReadyTask = true;


//bool rate_limit = true;

void Serial1_RX(const uint8_t *data, uint16_t size) {
    if (data != NULL && size > 0) {
        MCU_Commands(data, size);
    }
}

void Serial0_RX(const uint8_t *data, uint16_t size) {
    if (data != NULL && size > 0) {
        // Log the data if the logger is set to DEBUG or higher
        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, data, size);
        }

        // Process the received data
        handle_operation_commands(data, size);
    }
}



void create_command_task(TaskHandle_t *taskHandle) {
    BaseType_t result = xTaskCreate(command_task, "CommandTask", 5096, NULL, 4, taskHandle);

    if (logger && logger->current_level >= INFO) {
        if (result == pdPASS) {
            const char *successMessage = "CommandTask successfully created";
            log_message(INFO, __func__, (const uint8_t *)successMessage, strlen(successMessage));
        } else {
            const char *failureMessage = "Failed to create CommandTask";
            log_message(INFO, __func__, (const uint8_t *)failureMessage, strlen(failureMessage));
        }
    }
}


void command_task(void *pvParameters) {
    uint8_t readyValue = (uint8_t)READY;
    uint16_t size = sizeof(readyValue);

    if (logger && logger->current_level >= INFO) {
        log_message(INFO, __func__, NULL, 0);
        ESP_LOGI(TAG, "Command task started.");
    }

    while (shouldRunReadyTask) {
        vTaskDelay(pdMS_TO_TICKS(500));
        sendMessage1(&readyValue, size);
        ESP_LOGD(TAG, "Sent READY signal.");

        if (logger && logger->current_level >= DEBUG) {
            const char *readyMessage = "READY signal sent";
            log_message(DEBUG, __func__, (const uint8_t *)readyMessage, strlen(readyMessage));
            ESP_LOGD(TAG, "READY signal sent and logged.");
        }
    }

    if (logger && logger->current_level >= INFO) {
        const char *completedMessage = "READY task completed";
        log_message(INFO, __func__, (const uint8_t *)completedMessage, strlen(completedMessage));
        ESP_LOGI(TAG, "Command task completed.");
    }
}




void initiate_log() {
    uint8_t reset_value = (uint8_t)RESET;
    sendMessage1(&reset_value, (uint16_t)sizeof(reset_value));
}


void EP0_commands(const uint8_t *data, uint16_t size) {
    // Check if the size of the data is valid
    if (size < 1) {
        // Log a warning message if the size is less than 1
        const char *warnMessage = "Invalid data size received";
        log_message(WARNING, __func__, (const uint8_t *)warnMessage, strlen(warnMessage));
        return;
    }
}


void MCU_Commands(const uint8_t *data, uint16_t size) {
    if (size < 1) {
        log_message(WARNING, __func__, NULL, 0);
        return;
    }

    Command response = (Command)data[0];
    const uint8_t* payload = data + 1;
    uint16_t payload_size = size - 1;

    switch (response) {
        case HOST_FW_VERSION_RESPONSE:
           // return_device_fw_version(payload, payload_size);
            break;
        case READY:
            vTaskDelete(readyTaskHandle);
            uint8_t deviceDescCmd = (uint8_t)DEVICE_DESC;
            sendMessage1(&deviceDescCmd, sizeof(deviceDescCmd));
            break;
        case DEVICE_DESC:
            handle_device_desc(payload, payload_size);
            break;
        case CONFIG_DESC:
            handle_config_desc(payload, payload_size);
            break;
        case STRING_0:
            handle_string_0(payload, payload_size);
            break;
        case STRING_1:
            handle_string_1(payload, payload_size);
            break;
        case STRING_2:
            handle_string_2(payload, payload_size);
            break;
        case STRING_3:
            handle_string_3(payload, payload_size);
            break;
        case STRING_4:
            handle_string_4(payload, payload_size);
            break;
        case STRING_5:
            handle_string_5(payload, payload_size);
            break;
        case STRING_6:
            handle_string_6(payload, payload_size);
            break;
        case STRING_CUSTOM1:
            handle_string_custom1(payload, payload_size);
            break;
        case STRING_CUSTOM2:
            handle_string_custom2(payload, payload_size);
            break;
        case STRING_CUSTOM3:
            handle_string_custom3(payload, payload_size);
            break;
        case STRING_CUSTOM4:
            handle_string_custom4(payload, payload_size);
            break;
        case STRING_CUSTOM5:
            handle_string_custom5(payload, payload_size);
            break;
        case STRING_CUSTOM6:
            handle_string_custom6(payload, payload_size);
            break;
        case STRING_CUSTOM7:
            handle_string_custom7(payload, payload_size);
            break;
        case STRING_CUSTOM8:
            handle_string_custom8(payload, payload_size);
            break;
        case REPORT_DESC:
            //vTaskDelay(400);
            handle_report_desc(&device_info, payload, payload_size);
            break;
        case NORMAL:
            handle_endpoint_transfer(payload, payload_size);
            break;
        case LOG_HOST_RETURN:
            handle_host_log(payload, payload_size);
            break;

        case RESET:
            reset_Device_mcu();
            break;
        default:
            break;
    }
}



void handle_operation_commands(const uint8_t *data, uint16_t size) {
    if (size < 1) {
        if (logger && logger->current_level >= DEBUG) {
            const char *msg = "Invalid data size";
            log_message(DEBUG, __func__, (const uint8_t *)msg, strlen(msg));

            const char debug_msg[] = "Received data size < 1 in handle_operation_commands.";
            log_message(DEBUG, __func__, (const uint8_t *)debug_msg, sizeof(debug_msg) - 1);
        }
        return;
    }
    Command response = (Command)data[0];
    const uint8_t* payload = data + 1;
    uint16_t payload_size = size - 1;


    if (logger && logger->current_level >= DEBUG) {
        char raw_data_log[256];
        int offset = 0;

        // Format raw bytes as a hex string
        offset += snprintf(raw_data_log + offset, sizeof(raw_data_log) - offset, "Raw bytes received: ");
        for (int i = 0; i < payload_size && offset < sizeof(raw_data_log) - 3; i++) {  // -3 for safety margin
            offset += snprintf(raw_data_log + offset, sizeof(raw_data_log) - offset, "%02X ", payload[i]);
        }

        log_message(DEBUG, __func__, (const uint8_t *)raw_data_log, offset);

        char debug_msg[100];
        int debug_msg_length = snprintf(debug_msg, sizeof(debug_msg), "Received command: %d with payload size: %d", response, payload_size);
        log_message(DEBUG, __func__, (const uint8_t *)debug_msg, debug_msg_length);
    }


    switch (response) {

        case DEV_FW_VERSION:
            //send_device_fw_version(response);
            break;

        case HOST_FW_VERSION:
           // send_host_fw_version(response);
            break;

        case REQUEST_DEVICE_MAKE:
            handle_device_make_response();
            break;

        case REQUEST_DEVICE_MODEL:
            handle_device_model_response();
            break;

        case MOUSE:
            vTaskDelay(pdMS_TO_TICKS(1));
            break;

        case KM_COMMAND: {
            KM_Command(payload, payload_size);
            break;
        }

        case LOG_HOST_RETURN:
            handle_host_log(payload, payload_size);
            break;

        case LOG_START:
            initiate_log();
            break;
        
        case RESET:
            reset_Device_mcu();
            break;

        case GET_BAUD_RATE: {
            if (logger && logger->current_level >= DEBUG) {
                const char *msg = "Executing GET_BAUD_RATE";
                log_message(DEBUG, __func__, (const uint8_t *)msg, strlen(msg));
                log_message(DEBUG, __func__, payload, payload_size);
                ESP_LOGD(TAG, "Executing GET_BAUD_RATE with payload size: %d", payload_size);
            }

            int32_t baud_rate = 0;
            esp_err_t err = nvs_get_baud_rate(&baud_rate);
            if (err == ESP_OK) {
                char msg[64];
                snprintf(msg, sizeof(msg), "Baud Rate: %" PRId32, baud_rate);
                log_message(DEBUG, __func__, (const uint8_t *)msg, strlen(msg));
                ESP_LOGI(TAG, "Retrieved baud rate: %" PRId32, baud_rate);
            } else {
                char msg[64];
                snprintf(msg, sizeof(msg), "Failed to get baud rate, error: %d", err);
                log_message(ERROR, __func__, (const uint8_t *)msg, strlen(msg));
                ESP_LOGE(TAG, "Failed to retrieve baud rate from NVS: %s", esp_err_to_name(err));
            }
            break;
        }

case SET_BAUD_RATE:
    // Check if logger is enabled and the current log level is DEBUG or higher
    if (logger && logger->current_level >= DEBUG) {
        const char *msg = "Executing SET_BAUD_RATE";
        log_message(DEBUG, __func__, (const uint8_t *)msg, strlen(msg));
        log_message(DEBUG, __func__, payload, payload_size);
        ESP_LOGD(TAG, "Executing SET_BAUD_RATE with payload size: %d", payload_size);
    }

    // Ensure the payload size is sufficient to contain a uint32_t baud rate
    if (payload_size < sizeof(uint32_t)) {
        const char *msg_error = "Invalid payload size for SET_BAUD_RATE.";
        log_message(ERROR, __func__, (const uint8_t *)msg_error, strlen(msg_error));
        ESP_LOGE(TAG, "SET_BAUD_RATE failed: payload size (%d) is less than %zu bytes.", payload_size, sizeof(uint32_t));
        break;
    }

    // Extract the baud rate from the payload
    uint32_t baud_rate = 0;
    memcpy(&baud_rate, payload, sizeof(uint32_t));

    // Log the baud rate being set
    if (logger && logger->current_level >= DEBUG)
    {
        ESP_LOGD(TAG, "Attempting to set baud rate to: %lu", baud_rate);
    }

    // Call the function to set the baud rate
    Change_Serial0(baud_rate);

    // Log the successful baud rate change
    //const char *msg_success = "Baud rate set successfully.";
    //log_message(DEBUG, __func__, (const uint8_t *)msg_success, strlen(msg_success));
    //ESP_LOGI(TAG, "Baud rate set successfully to %" PRIu32 ".", baud_rate);

    break;

        case SET_DEV_LOG:
            if (logger && logger->current_level >= DEBUG) {
                const char *msg = "Executing SET_DEV_LOG";
                log_message(DEBUG, __func__, (const uint8_t *)msg, strlen(msg));
                log_message(DEBUG, __func__, payload, payload_size);
                ESP_LOGD(TAG, "Executing SET_DEV_LOG with payload size: %d and payload value: %u", payload_size, payload[0]);
            }

            if (nvs_set_log_level(payload) == ESP_OK) {
                if (logger) {
                    char logMessage[65];
                    snprintf(logMessage, sizeof(logMessage),
                             "Log level set successfully. Logger current level: %d",
                             logger->current_level);
                    log_message(DEBUG, __func__, (const uint8_t *)logMessage, strlen(logMessage));
                    ESP_LOGI(TAG, "%s", logMessage);
                }
            } else {
                const char *msg = "Failed to set log level.";
                log_message(ERROR, __func__, (const uint8_t *)msg, strlen(msg));
                ESP_LOGE(TAG, "Failed to set log level with payload value: %u", payload[0]);
            }

            break;

        case GET_DEV_LOG: {
            if (logger && logger->current_level >= DEBUG) {
                const char *msg = "Executing GET_DEV_LOG";
                log_message(DEBUG, __func__, (const uint8_t *)msg, strlen(msg));
                log_message(DEBUG, __func__, payload, payload_size);
                ESP_LOGD(TAG, "Executing GET_DEV_LOG with payload size: %d", payload_size);
            }

            uint8_t log_level = 0;
            esp_err_t err = nvs_get_log_level(&log_level);
            if (err == ESP_OK) {
                char msg[64];
                snprintf(msg, sizeof(msg), "Log Level: %u", log_level);
                log_message(DEBUG, __func__, (const uint8_t *)msg, strlen(msg));
                ESP_LOGI(TAG, "Retrieved log level: %u", log_level);
            } else {
                char msg[64];
                snprintf(msg, sizeof(msg), "Failed to get log level, error: %d", err);
                log_message(ERROR, __func__, (const uint8_t *)msg, strlen(msg));
                ESP_LOGE(TAG, "Failed to retrieve log level from NVS: %s", esp_err_to_name(err));
            }
            break;
        }

        case AIO_CONNECTED:
        {
            if (init_usb)
            {
                uint8_t aio_connected_value = AIO_CONNECTED;
                sendMessage0(&aio_connected_value, sizeof(aio_connected_value), true); // No need for cast to uint16_t
                ESP_LOGI(TAG, "Sent AIO_CONNECTED signal.");
            }
            break; // Ensure the break is placed here
        }

        default:
        {
            // Log the command byte
            ESP_LOGE(TAG, "Received unknown command: %d", response);

            // Log the full payload
                char payload_log[256]; // Adjust buffer size if necessary
                size_t max_log_size = sizeof(payload_log) - 1;
                size_t log_size = payload_size < max_log_size ? payload_size : max_log_size;

                // Convert payload bytes to hexadecimal for logging
                for (size_t i = 0; i < log_size; i++) {
                    snprintf(&payload_log[i * 3], 4, "%02X ", payload[i]);
                }
                payload_log[log_size * 3] = '\0'; // Null-terminate the string

                // Log the payload in hexadecimal format
                ESP_LOGE(TAG, "Payload: %s", payload_log);

                // Log binary data directly
                log_message(ERROR, __func__, payload, payload_size);
            break;
        }
    }
}



void handle_device_make_response() {
    // Prepare response buffer
    uint8_t response[256];
    response[0] = REQUEST_DEVICE_MAKE; // Command identifier

    // Ensure we do not exceed the buffer
    size_t response_length = device_info.device_make_length;
    if (response_length > sizeof(response) - 1) {
        response_length = sizeof(response) - 1;
        // Warning: device_make data truncated to fit response buffer.
    }

    // Copy the stored device_make data into the response buffer
    memcpy(response + 1, device_info.device_make, response_length);

    // Send the response
    sendMessage0(response, (uint16_t)(response_length + 1), true);
}

// Function to handle responding with device_model
void handle_device_model_response() {
    // Prepare response buffer
    uint8_t response[256];
    response[0] = REQUEST_DEVICE_MODEL; // Command identifier

    // Ensure we do not exceed the buffer
    size_t response_length = device_info.device_model_length;
    if (response_length > sizeof(response) - 1) {
        response_length = sizeof(response) - 1;
        // Warning: device_model data truncated to fit response buffer.
    }

    // Copy the stored device_model data into the response buffer
    memcpy(response + 1, device_info.device_model, response_length);

    // Send the response
    sendMessage0(response, (uint16_t)(response_length + 1), true);
}


// Functions to reset
void reset_Device_mcu() {
    reset_Host_mcu();
    //uint8_t reset_value = (uint8_t)RESET;
    //sendMessage1(&reset_value, (uint16_t)sizeof(reset_value));
    esp_restart();
}

void reset_Host_mcu() {
    uint8_t reset_value = (uint8_t)RESET;
    sendMessage1(&reset_value, (uint16_t)sizeof(reset_value));
}
