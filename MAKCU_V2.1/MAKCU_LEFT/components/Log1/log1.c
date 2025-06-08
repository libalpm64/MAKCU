// log1.c

#include "log1.h"
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <ctype.h>

// Forward declarations for sendMessage functions
extern void sendMessage0(const uint8_t *data, uint16_t size, bool flag);
extern void sendMessage1(const uint8_t *data, uint16_t size);


static const char *TAG = "log1";

// Logging instance
Logging *logger = NULL;

// Log level strings
static const char *LOG_LEVEL_STRINGS[] = {
    "NONE",    // 0
    "ERROR",   // 1
    "WARNING", // 2
    "INFO",    // 3
    "DEBUG",   // 4
    "RAW"      // 5
};

// Function to convert LogLevel to string
const char *log_level_to_string(LogLevel level) {
    if (level >= NONE && level <= RAW) {
        return LOG_LEVEL_STRINGS[level];
    }
    return "UNKNOWN"; // Fallback for invalid values
}

// Deinitialize the logging system
void log_deinit(void) {
    if (logger != NULL) {
        if (logger->mutex != NULL) {
            vSemaphoreDelete(logger->mutex);
        }
        free(logger);
        logger = NULL;
    }
}


int global_log_level = NONE;

// Initialize the logging system
void log_init(void) {
    if (logger != NULL && logger->is_initialized) {
        return;
    }

    if (logger == NULL) {
        logger = (Logging *)malloc(sizeof(*logger));
        if (logger == NULL) {
            printf("Failed to allocate memory for logger.\n");
            return;
        }
        memset(logger, 0, sizeof(*logger));
    }

    logger->current_level = global_log_level; // Load global log level
    logger->mutex = xSemaphoreCreateMutex();
    if (logger->mutex == NULL) {
        printf("Failed to create logger mutex.\n");
        free(logger);
        logger = NULL;
        return;
    }

    logger->is_initialized = true;
    ESP_LOGI("log1", "Logging system initialized with level: %d.", logger->current_level);
}

// Set the log level
void set_log_level(LogLevel level) {
    if (logger == NULL) {
        ESP_LOGE(TAG, "Logger not initialized. Call log_init() first.");
        return;
    }

    ESP_LOGI(TAG, "set_log_level called with level: %d (%s)", level, log_level_to_string(level));

    if (level < NONE || level > RAW) {
        char warning_message[50];
        snprintf(warning_message, sizeof(warning_message), "Invalid log level: %d\n\n", level);
        log_message(WARNING, __func__, (const uint8_t *)warning_message, strlen(warning_message));
        ESP_LOGW(TAG, "Attempted to set invalid log level: %d", level);
        return;
    }

    if (logger->mutex == NULL) {
        ESP_LOGE(TAG, "Logger mutex not initialized.");
        return;
    }

    // Prepare the log message first
    char info_message[100];
    snprintf(info_message, sizeof(info_message), "Log level changed to %s (%d)\n\n", 
             log_level_to_string(level), level);
    ESP_LOGD(TAG, "Prepared log message: %s", info_message);

    // Now take the mutex, set the log level, and release the mutex
    if (xSemaphoreTake(logger->mutex, portMAX_DELAY) == pdTRUE) {
        logger->current_level = level;
        ESP_LOGI(TAG, "Logger's current_level updated to %d (%s).", logger->current_level, log_level_to_string(logger->current_level));
        xSemaphoreGive(logger->mutex);
    } else {
        log_message(ERROR, __func__, (const uint8_t *)"Failed to acquire mutex.\n\n", 29);
        ESP_LOGE(TAG, "Failed to acquire logger mutex while setting log level.");
        return;
    }
    esp_restart();
    //initiate_log(); // reset both mcus!
}


// Log a message with optional raw data
void log_message(LogLevel level, const char *function, const uint8_t *data, uint16_t size) {
    // Validate logger and arguments
    if (!logger || !logger->is_initialized || !function) return;
    if (level < NONE || level > RAW) {
        ESP_LOGE(TAG, "Invalid log level: %d", level);
        return;
    }

    // Check if the message should be logged based on current log level
   // if (level > logger->current_level) {
   //     ESP_LOGD(TAG, "Log message with level %d suppressed. Current log level: %d.", level, logger->current_level);
   //     return;
   // }

    // Format log header
    char formatted_log_message[256];
    size_t offset = snprintf(formatted_log_message, sizeof(formatted_log_message), "[%s] [%s] ", function, log_level_to_string(level));

    // Check for buffer overflow
    if (offset >= sizeof(formatted_log_message)) {
        ESP_LOGE(TAG, "Log message header exceeds buffer size.");
        return;
    }

    // Append data
    if (data && size > 0) {
        int is_printable = 1;
        for (uint16_t i = 0; i < size; i++) {
            if (!isprint(data[i]) && !isspace(data[i])) {
                is_printable = 0;
                break;
            }
        }

        if (is_printable) {
            // Append string data
            size_t available = sizeof(formatted_log_message) - offset - 1; // Reserve space for '\0'
            size_t append_size = size < available ? size : available;
            memcpy(&formatted_log_message[offset], data, append_size);
            offset += append_size;
            formatted_log_message[offset] = '\0';
        } else {
            // Append binary data as hex
            for (uint16_t i = 0; i < size && offset < sizeof(formatted_log_message) - 3; i++) {
                offset += snprintf(&formatted_log_message[offset], sizeof(formatted_log_message) - offset, "%02X ", data[i]);
            }
            formatted_log_message[offset] = '\0';
        }
    }

    // Check for any buffer overflow
    if (offset >= sizeof(formatted_log_message)) {
        ESP_LOGE(TAG, "Log message exceeds buffer size.");
        return;
    }

    // Log the message
    ESP_LOGD(TAG, "Formatted log message: %s", formatted_log_message);

    // Send log message
    if (xSemaphoreTake(logger->mutex, portMAX_DELAY) == pdTRUE) {
        sendMessage0((const uint8_t *)formatted_log_message, (uint16_t)offset, true);
        xSemaphoreGive(logger->mutex);
        ESP_LOGD(TAG, "Log message sent via sendMessage0.");
    } else {
        ESP_LOGE(TAG, "Failed to acquire logger mutex while sending log message.");
    }
}

//
//sendMessage0(response, response_size, true);  // Pass the response size directly

// Enable host logging by sending a single byte response
void toggle_host_logging(const uint8_t *response, uint16_t response_size) {
    if (response != NULL && response_size > 0) {
        sendMessage1(response, response_size);
        // Optionally, log the response if the logger's level allows
        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, response, response_size);  // Log the response with the exact size
        }
    } else {
        // Log warning if the response is NULL or size is invalid
        if (logger && logger->current_level >= WARNING) {
            log_message(WARNING, __func__, (const uint8_t *)"Invalid response.\n\n", 18);
        }
    }
}


#define HOST_LOGGING_BUFFER_SIZE 500
static uint8_t host_logging_buffer[HOST_LOGGING_BUFFER_SIZE];


// Handle host log by sending payload to Serial
void handle_host_log(const uint8_t *payload, uint16_t payload_size) {
    if (payload != NULL && payload_size > 0) {
        // Check if payload size is within buffer limits
        if (payload_size <= HOST_LOGGING_BUFFER_SIZE) {
            // Write the payload into the global buffer
            memcpy(host_logging_buffer, payload, payload_size);

            // Send the payload to Serial
            sendMessage0(payload, payload_size, true);

            // Check if logger is active and the current log level is >= DEBUG
            if (logger && logger->current_level >= DEBUG) {
                log_message(DEBUG, __func__, host_logging_buffer, payload_size);  // Pass the contents of the buffer
            }
        } else {
            // Log error if payload size exceeds buffer size
            if (logger && logger->current_level >= WARNING) {
                log_message(WARNING, __func__, (const uint8_t *)"Payload size exceeds buffer size.\n\n", 35);
            }
        }
    } else {
        // Log error if payload is invalid
        if (logger && logger->current_level >= WARNING) {
            log_message(WARNING, __func__, (const uint8_t *)"Invalid payload.\n\n", 18);
        }
    }
}
