#include "Serial.h"



// ========================================
// Constants and Definitions
// ========================================

const uint8_t STANDARD_HEADER[FRAME_HEADER_SIZE] = {0xDE, 0xAD};
const uint8_t LEGACY_HEADER[FRAME_HEADER_SIZE] = { 'k', 'm'};
const uint8_t EP0_HEADER[FRAME_HEADER_SIZE] = {0xBE, 0xEF};
const uint8_t KM_HEADER[KM_HEADER_SIZE] = {0x6B, 0x6D, 0x2E};
const uint8_t KM_FOOTER[KM_FOOTER_SIZE] = {0x0D, 0x0A, 0x3E, 0x3E, 0x3E, 0x20};


typedef struct {
    const uint8_t *sequence;
    size_t length;
} terminator_t;

const uint8_t TERMINATOR_SEQ_1[] = { '\r', '\n' };
const uint8_t TERMINATOR_SEQ_2[] = { '\n' };
const uint8_t TERMINATOR_SEQ_3[] = { '\r' };
const uint8_t TERMINATOR_SEQ_4[] = { '\n', '\r' };

const terminator_t TERMINATORS[] = {
    { TERMINATOR_SEQ_1, 2 },
    { TERMINATOR_SEQ_2, 1 },
    { TERMINATOR_SEQ_3, 1 },
    { TERMINATOR_SEQ_4, 2 }
};
const size_t NUM_TERMINATORS = sizeof(TERMINATORS) / sizeof(TERMINATORS[0]);



// ========================================
// Semaphores and Task Handles
// ========================================


SemaphoreHandle_t ledFlashSemaphore;
TaskHandle_t LedFlash = NULL;
TaskHandle_t resetBaudRateTaskHandle = NULL;

bool is_115k = false;


static const char *TAG = "SERIAL_SETUP";

const int UART_0_RX = UART_PIN_NO_CHANGE;
const int UART_0_TX = UART_PIN_NO_CHANGE;
const int UART_1_RX = GPIO_NUM_1;
const int UART_1_TX = GPIO_NUM_2;
extern int32_t UART_0_SPEED;
int UART_1_SPEED = 2000000;

portMUX_TYPE uart0_send_mux = portMUX_INITIALIZER_UNLOCKED;


// ========================================
// Queue Handles
// ========================================

QueueHandle_t uart0_rx_events;
QueueHandle_t uart0_send_queue;
QueueHandle_t uart1_rx_events;
QueueHandle_t uart1_send_queue;
QueueHandle_t uart0_frame_queue;
QueueHandle_t uart1_frame_queue;




// ========================================
// Button Configuration
// ========================================

void setupButtonISR() {
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << BUTTON_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    gpio_config(&io_conf);

    gpio_install_isr_service(0);
    gpio_isr_handler_add(BUTTON_GPIO, buttonIsrHandler, NULL);
    if (logger != NULL && logger->current_level >= INFO) {
        const char *msg = "Button ISR configured";
        log_message(INFO, __func__, (const uint8_t *)msg, strlen(msg));
    }
}



// ========================================
// Button ISR Handler
// ========================================

void IRAM_ATTR buttonIsrHandler(void *arg) {
    static uint32_t lastPressTime = 0;

    uint32_t currentTime = xTaskGetTickCountFromISR() * portTICK_PERIOD_MS;
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    if ((currentTime - lastPressTime) > DEBOUNCE_TIME) {
        // Toggle the baud rate
        is_115k = !is_115k;

        // Notify the reset baud rate task
        xTaskNotifyFromISR(resetBaudRateTaskHandle, 0, eNoAction, &xHigherPriorityTaskWoken);

        // Notify the LedFlash task
        if (is_115k) {
            // If setting to 115200, call LedFlash once
            xTaskNotifyFromISR(LedFlash, 0, eNoAction, &xHigherPriorityTaskWoken);
        } else {
            // If setting to 4 Mbps, call LedFlash twice
            xTaskNotifyFromISR(LedFlash, 0, eNoAction, &xHigherPriorityTaskWoken);
            xTaskNotifyFromISR(LedFlash, 0, eNoAction, &xHigherPriorityTaskWoken);
        }

        // Update last press time
        lastPressTime = currentTime;
    }

    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}



void resetBaudRateTask(void *param) {
    static TickType_t lastExecutionTime = 0;
    const TickType_t debounceDelay = pdMS_TO_TICKS(1000); // 1000ms delay in ticks

    while (1) {
        // Wait indefinitely for a notification from the ISR
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        TickType_t currentTime = xTaskGetTickCount();

        // Check if enough time has passed since the last execution
        if ((currentTime - lastExecutionTime) >= debounceDelay) {
            uint32_t baudRate = is_115k ? 115200 : 4000000; // Select baud rate based on `is_115k`

            // Call the function to reset the baud rate
            Change_Serial0(baudRate);

            // Log the baud rate change
            ESP_LOGI(TAG, "Baud rate set to %" PRIu32 ".", baudRate);
            ESP_LOGI(TAG, "is_115k: %s", is_115k ? "true (115200)" : "false (4 Mbps)");

            // Update the last execution time
            lastExecutionTime = currentTime;
        } else {
            ESP_LOGW(TAG, "Baud rate adjustment ignored due to debounce delay.");
        }
    }
}


void print_hex(const char *label, const uint8_t *data, size_t length) {
    if (label) {
        printf("%s:\n", label);
    }
    for (size_t i = 0; i < length; i++) {
        printf("%02X ", data[i]);
        // Print a newline after every 16 bytes for better readability
        if ((i + 1) % 16 == 0) {
            printf("\n");
        }
    }
    if (length % 16 != 0) {
        printf("\n"); // Add a newline at the end if not already printed
    }
}


void process_uart0_frames(uint8_t *data_buffer, int len)
{
    size_t processed = 0;

    while (processed < (size_t)len)
    {
        // Check for Standard Frame Header
        if (len - processed >= FRAME_HEADER_SIZE &&
            memcmp(&data_buffer[processed], STANDARD_HEADER, FRAME_HEADER_SIZE) == 0)
        {
            // Ensure enough data for frame size
            if (len - processed < FRAME_HEADER_SIZE + LENGTH_SIZE)
            {
                if (logger && logger->current_level >= WARNING)
                {
                    const char *msg = "UART0: Incomplete standard frame size. Discarding remaining data.";
                    log_message(WARNING, __func__, (const uint8_t *)msg, strlen(msg));
                }
                break; // Discard incomplete frame
            }

            // Extract frame size (little-endian)
            uint16_t frameSize = data_buffer[processed + FRAME_HEADER_SIZE] |
                                 (data_buffer[processed + FRAME_HEADER_SIZE + 1] << 8);

            if (logger && logger->current_level >= DEBUG)
            {
                char msg_buffer[64];
                snprintf(msg_buffer, sizeof(msg_buffer), "UART0: Detected standard frame size: %u.", frameSize);
                log_message(DEBUG, __func__, (const uint8_t *)msg_buffer, strlen(msg_buffer));
            }

            // Validate frame size
            if (frameSize > MAX_FRAME_SIZE)
            {
                if (logger && logger->current_level >= ERROR)
                {
                    char msg_buffer[64];
                    snprintf(msg_buffer, sizeof(msg_buffer), "UART0: Invalid standard frame size %u. Discarding frame.", frameSize);
                    log_message(ERROR, __func__, (const uint8_t *)msg_buffer, strlen(msg_buffer));
                }
                processed += FRAME_HEADER_SIZE;
                continue;
            }

            size_t total_frame_size = FRAME_HEADER_SIZE + LENGTH_SIZE + frameSize;

            // Check if entire frame is received
            if ((size_t)len - processed < total_frame_size)
            {
                if (logger && logger->current_level >= WARNING)
                {
                    const char *msg = "UART0: Incomplete standard frame. Discarding remaining data.";
                    log_message(WARNING, __func__, (const uint8_t *)msg, strlen(msg));
                }
                break; // Discard incomplete frame
            }

            // Allocate a frame structure and copy data
            uart0_frame_t frame;
            frame.length = frameSize;
            memcpy(frame.data, &data_buffer[processed + FRAME_HEADER_SIZE + LENGTH_SIZE], frameSize);

            if (logger && logger->current_level >= DEBUG)
            {
                char msg_buffer[64];
                snprintf(msg_buffer, sizeof(msg_buffer), "UART0: Enqueuing standard frame of size %u.", frameSize);
                log_message(DEBUG, __func__, (const uint8_t *)msg_buffer, strlen(msg_buffer));
            }

            // Enqueue the frame
            if(xQueueSend(uart0_frame_queue, &frame, portMAX_DELAY) != pdPASS) {
                if (logger && logger->current_level >= ERROR) {
                    const char *msg = "UART0: Failed to enqueue standard frame.";
                    log_message(ERROR, __func__, (const uint8_t *)msg, strlen(msg));
                }
            }

            // Advance the processed index
            processed += total_frame_size;
        }
        // Check for Legacy Frame Header
        else if (len - processed >= FRAME_HEADER_SIZE &&
                 memcmp(&data_buffer[processed], LEGACY_HEADER, FRAME_HEADER_SIZE) == 0)
        {
            size_t terminator_found = 0;
            size_t terminator_length = 0;
            size_t terminator_index = processed + FRAME_HEADER_SIZE;

            // Iterate through all defined terminators
            for (size_t t = 0; t < NUM_TERMINATORS; t++)
            {
                size_t term_len = TERMINATORS[t].length;

                // Check if there's enough data for this terminator
                if (terminator_index + term_len > (size_t)len)
                    continue; // Not enough data for this terminator

                bool match = true;
                for (size_t j = 0; j < term_len; j++)
                {
                    if (data_buffer[terminator_index + j] != TERMINATORS[t].sequence[j])
                    {
                        match = false;
                        break;
                    }
                }

                if (match)
                {
                    terminator_found = 1;
                    terminator_length = term_len;
                    break;
                }
            }

            // If no terminator was found at the current position, search ahead
            if (!terminator_found)
            {
                // Search for any of the terminators in the remaining data
                bool found = false;
                size_t found_index = 0;
                size_t found_length = 0;

                for (size_t i = terminator_index; i < (size_t)len; i++)
                {
                    for (size_t t = 0; t < NUM_TERMINATORS; t++)
                    {
                        size_t term_len = TERMINATORS[t].length;

                        if (i + term_len > (size_t)len)
                            continue; // Not enough data for this terminator

                        bool match = true;
                        for (size_t j = 0; j < term_len; j++)
                        {
                            if (data_buffer[i + j] != TERMINATORS[t].sequence[j])
                            {
                                match = false;
                                break;
                            }
                        }

                        if (match)
                        {
                            found = true;
                            found_index = i;
                            found_length = term_len;
                            break;
                        }
                    }

                    if (found)
                        break;
                }

                if (found)
                {
                    terminator_found = 1;
                    terminator_length = found_length;
                    terminator_index = found_index;
                }
            }

            if (!terminator_found)
            {
                if (logger && logger->current_level >= WARNING)
                {
                    const char *msg = "UART0: Legacy frame terminator not found. Discarding remaining data.";
                    log_message(WARNING, __func__, (const uint8_t *)msg, strlen(msg));
                }
                break; // Discard incomplete frame
            }

            // Calculate payload length excluding terminator
            size_t payload_start = processed + FRAME_HEADER_SIZE;
            size_t payload_end = terminator_index;
            size_t payload_length = (payload_end > payload_start) ? (payload_end - payload_start) : 0;

            // Sanity check for payload_length
            if (payload_end < (processed + FRAME_HEADER_SIZE))
            {
                if (logger && logger->current_level >= ERROR)
                {
                    char msg_buffer[128];
                    snprintf(msg_buffer, sizeof(msg_buffer),
                             "UART0: Invalid payload length calculation. terminator_index: %zu, processed: %zu.",
                             terminator_index, processed);
                    log_message(ERROR, __func__, (const uint8_t *)msg_buffer, strlen(msg_buffer));
                }
                // Skip the header and continue
                processed += FRAME_HEADER_SIZE;
                continue;
            }

            if (logger && logger->current_level >= DEBUG)
            {
                char msg_buffer[128];
                snprintf(msg_buffer, sizeof(msg_buffer),
                         "UART0: Found frame terminator at offset %zu. Payload length: %zu.",
                         terminator_index - processed, payload_length);
                log_message(DEBUG, __func__, (const uint8_t *)msg_buffer, strlen(msg_buffer));
            }

            // Validate payload length
            if (payload_length > MAX_FRAME_SIZE)
            {
                if (logger && logger->current_level >= ERROR)
                {
                    char msg_buffer[128];
                    snprintf(msg_buffer, sizeof(msg_buffer),
                             "UART0: Payload too large for legacy frame (%zu bytes). Discarding.",
                             payload_length);
                    log_message(ERROR, __func__, (const uint8_t *)msg_buffer, strlen(msg_buffer));
                }
                // Advance processed to skip the entire legacy frame (header + skipped byte + payload + terminator)
                processed += FRAME_HEADER_SIZE + 1 + payload_length + terminator_length;
                continue;
            }

            // Allocate a frame structure for the legacy frame
            uart0_frame_t frame;
            frame.length = (uint16_t)payload_length;
            memcpy(frame.data, &data_buffer[processed + FRAME_HEADER_SIZE], payload_length);

            if (logger && logger->current_level >= DEBUG)
            {
                char msg_buffer[128];
                snprintf(msg_buffer, sizeof(msg_buffer),
                         "UART0: Enqueuing legacy frame of size %zu.", payload_length);
                log_message(DEBUG, __func__, (const uint8_t *)msg_buffer, strlen(msg_buffer));
            }

            // Enqueue the legacy frame
            if(xQueueSend(uart0_frame_queue, &frame, portMAX_DELAY) != pdPASS) {
                if (logger && logger->current_level >= ERROR) {
                    const char *msg = "UART0: Failed to enqueue legacy frame.";
                    log_message(ERROR, __func__, (const uint8_t *)msg, strlen(msg));
                }
            }

            // Advance the processed index
            processed += FRAME_HEADER_SIZE + 1 + payload_length + terminator_length;
        }
        else
        {
            // Invalid header detected, discard this byte and continue
            if (logger && logger->current_level >= WARNING)
            {
                char msg_buffer[85];
                snprintf(msg_buffer, sizeof(msg_buffer),
                         "UART0: Invalid header detected at byte %zu. Discarding byte.", processed);
                log_message(WARNING, __func__, (const uint8_t *)msg_buffer, strlen(msg_buffer));
            }

            // Discard the current byte and continue scanning
            processed += 1;
        }
    }

    // Discard any remaining data that wasn't processed as a complete frame
    if (processed < (size_t)len)
    {
        size_t discarded_bytes = len - processed;
        if (logger && logger->current_level >= INFO)
        {
            char msg_buffer[70];
            snprintf(msg_buffer, sizeof(msg_buffer),
                     "UART0: Discarded %zu bytes of incomplete or invalid data.", discarded_bytes);
            log_message(INFO, __func__, (const uint8_t *)msg_buffer, strlen(msg_buffer));
        }
    }
}


void uart0_frame_consumer(void *pvParameters) {
    uart0_frame_t frame;
    for (;;) {
        // Wait indefinitely for a frame to be available
        if (xQueueReceive(uart0_frame_queue, &frame, portMAX_DELAY) == pdTRUE) {
            // Pass the frame to Serial0_RX (or other appropriate handler)
            Serial0_RX(frame.data, frame.length);
        }
    }
}



void uart0_in(void *pvParameters)
{
    uart_port_t uart_num = UART_NUM_0;
    uart_event_t event;
    uint8_t *data_buffer = (uint8_t *)malloc(RX_BUFFER_SIZE);
    if (data_buffer == NULL)
    {
        if (logger && logger->current_level >= ERROR)
        {
            const char *msg = "UART0: Failed to allocate data buffer.";
            log_message(ERROR, __func__, (const uint8_t *)msg, strlen(msg));
        }
        vTaskDelete(NULL);
    }

    while (1)
    {
        if (xQueueReceive(uart0_rx_events, &event, portMAX_DELAY))
        {
            switch (event.type)
            {
                case UART_DATA:
                {
                    int len = uart_read_bytes(uart_num, data_buffer, event.size, portMAX_DELAY);
                    if (logger && logger->current_level >= DEBUG)
                    {
                        char msg_buffer[64];
                        snprintf(msg_buffer, sizeof(msg_buffer),
                                 "UART0: Read %d bytes from UART.", len);
                        log_message(DEBUG, __func__, (const uint8_t *)msg_buffer, strlen(msg_buffer));
                    }

                    if (len > 0)
                    {
                        process_uart0_frames(data_buffer, len);
                    }
                    break;
                }

                case UART_FIFO_OVF:
                    if (logger && logger->current_level >= ERROR)
                    {
                        const char *msg = "UART0: FIFO Overflow. Flushing input.";
                        log_message(ERROR, __func__, (const uint8_t *)msg, strlen(msg));
                    }
                    uart_flush_input(uart_num);

                    if (logger && logger->current_level >= DEBUG)
                    {
                        const char *msg = "UART0: Input flushed after FIFO overflow.";
                        log_message(DEBUG, __func__, (const uint8_t *)msg, strlen(msg));
                    }
                    break;

                case UART_BUFFER_FULL:
                    if (logger && logger->current_level >= ERROR)
                    {
                        const char *msg = "UART0: Buffer Full. Flushing input.";
                        log_message(ERROR, __func__, (const uint8_t *)msg, strlen(msg));
                    }
                    uart_flush_input(uart_num);

                    if (logger && logger->current_level >= DEBUG)
                    {
                        const char *msg = "UART0: Input flushed after buffer full.";
                        log_message(DEBUG, __func__, (const uint8_t *)msg, strlen(msg));
                    }
                    break;

                case UART_BREAK:
                    if (logger && logger->current_level >= WARNING)
                    {
                        const char *msg = "UART0: Break detected.";
                        log_message(WARNING, __func__, (const uint8_t *)msg, strlen(msg));
                    }
                    break;

                case UART_PARITY_ERR:
                    if (logger && logger->current_level >= WARNING)
                    {
                        const char *msg = "UART0: Parity Error.";
                        log_message(WARNING, __func__, (const uint8_t *)msg, strlen(msg));
                    }
                    break;

                case UART_FRAME_ERR:
                    if (logger && logger->current_level >= WARNING)
                    {
                        const char *msg = "UART0: Frame Error.";
                        log_message(WARNING, __func__, (const uint8_t *)msg, strlen(msg));
                    }
                    break;

                default:
                    if (logger && logger->current_level >= WARNING)
                    {
                        char msg_buffer[64];
                        snprintf(msg_buffer, sizeof(msg_buffer), "UART0: Unhandled UART event type %d.", event.type);
                        log_message(WARNING, __func__, (const uint8_t *)msg_buffer, strlen(msg_buffer));
                    }
                    break;
            }
        }
    }
}






void uart1_frame_consumer(void *pvParameters) {
    uart1_frame_t frame;
    for (;;) {
        if (xQueueReceive(uart1_frame_queue, &frame, portMAX_DELAY) == pdTRUE) {
            // Process frame based on its type
            if (frame.type == UART1_FRAME_EP0) {
                EP0_commands(frame.data, frame.length);
            } else if (frame.type == UART1_FRAME_STANDARD) {
                Serial1_RX(frame.data, frame.length);
            }
        }
    }
}


size_t process_uart1_frames(uint8_t *process_buffer, size_t process_buffer_len) {
    size_t processed = 0;

    while (1) {
        if (process_buffer_len - processed < FRAME_HEADER_SIZE) {
            break;
        }

        // Check if header matches EP0 or Standard
        if (memcmp(&process_buffer[processed], EP0_HEADER, FRAME_HEADER_SIZE) == 0 ||
            memcmp(&process_buffer[processed], STANDARD_HEADER, FRAME_HEADER_SIZE) == 0) {

            if (process_buffer_len - processed < FRAME_HEADER_SIZE + LENGTH_SIZE) {
                break;
            }

            uint16_t frameSize = process_buffer[processed + FRAME_HEADER_SIZE] |
                                 (process_buffer[processed + FRAME_HEADER_SIZE + 1] << 8);

            if (frameSize > MAX_FRAME_SIZE) {
                if (logger && logger->current_level >= ERROR) {
                    const char *msg = "UART1: Invalid frame size. Discarding frame.";
                    log_message(ERROR, __func__, (const uint8_t *)msg, strlen(msg));
                }
                processed += FRAME_HEADER_SIZE;
                continue;
            }

            size_t total_frame_size = FRAME_HEADER_SIZE + LENGTH_SIZE + frameSize;

            if (process_buffer_len - processed < total_frame_size) {
                break;
            }

            // Determine frame type based on header
            uart1_frame_t frame;
            if(memcmp(&process_buffer[processed], EP0_HEADER, FRAME_HEADER_SIZE) == 0) {
                frame.type = UART1_FRAME_EP0;
            } else {
                frame.type = UART1_FRAME_STANDARD;
            }
            frame.length = frameSize;
            memcpy(frame.data, &process_buffer[processed + FRAME_HEADER_SIZE + LENGTH_SIZE], frameSize);

            // Enqueue the frame
            if(xQueueSend(uart1_frame_queue, &frame, portMAX_DELAY) != pdPASS) {
                if (logger && logger->current_level >= ERROR) {
                    const char *msg = "UART1: Failed to enqueue frame.";
                    log_message(ERROR, __func__, (const uint8_t *)msg, strlen(msg));
                }
            }

            processed += total_frame_size;
        } else {
            processed += FRAME_HEADER_SIZE;
        }
    }

    return processed;
}


void uart1_in(void *pvParameters) {
    uart_port_t uart_num = UART_NUM_1;
    uart_event_t event;

    if (logger && logger->current_level >= INFO) {
        const char *msg = "UART1: uart1_in task started.";
        log_message(INFO, __func__, (const uint8_t *)msg, strlen(msg));
    }

    uint8_t *data_buffer = (uint8_t *) malloc(RX_BUFFER_SIZE);
    if (data_buffer == NULL) {
        if (logger && logger->current_level >= ERROR) {
            const char *msg = "UART1: Failed to allocate data buffer.";
            log_message(ERROR, __func__, (const uint8_t *)msg, strlen(msg));
        }
        vTaskDelete(NULL);
    }

    uint8_t *process_buffer = (uint8_t *) malloc(MAX_FRAME_SIZE * 2);
    if (process_buffer == NULL) {
        if (logger && logger->current_level >= ERROR) {
            const char *msg = "UART1: Failed to allocate process buffer.";
            log_message(ERROR, __func__, (const uint8_t *)msg, strlen(msg));
        }
        free(data_buffer);
        vTaskDelete(NULL);
    }
    size_t process_buffer_len = 0;

    while (1) {
        if (xQueueReceive(uart1_rx_events, &event, portMAX_DELAY)) {
            switch (event.type) {
                case UART_DATA: {
                    int len = uart_read_bytes(uart_num, data_buffer, event.size, portMAX_DELAY);

                    if (len > 0) {
                        if (process_buffer_len + len > MAX_FRAME_SIZE * 2) {
                            if (logger && logger->current_level >= WARNING) {
                                const char *msg = "UART1: Process buffer overflow. Discarding data.";
                                log_message(WARNING, __func__, (const uint8_t *)msg, strlen(msg));
                            }
                            continue;
                        }

                        memcpy(process_buffer + process_buffer_len, data_buffer, len);
                        process_buffer_len += len;

                        size_t processed = process_uart1_frames(process_buffer, process_buffer_len);
                        if (processed > 0) {
                            if (processed < process_buffer_len) {
                                memmove(process_buffer,
                                        process_buffer + processed,
                                        process_buffer_len - processed);
                            }
                            process_buffer_len -= processed;
                        }
                    }
                    break;
                }

                case UART_FIFO_OVF:
                    if (logger && logger->current_level >= ERROR) {
                        const char *msg = "UART1: FIFO Overflow. Flushing input.";
                        log_message(ERROR, __func__, (const uint8_t *)msg, strlen(msg));
                    }
                    uart_flush_input(uart_num);
                    process_buffer_len = 0;
                    break;

                case UART_BUFFER_FULL:
                    if (logger && logger->current_level >= ERROR) {
                        const char *msg = "UART1: Buffer Full. Flushing input.";
                        log_message(ERROR, __func__, (const uint8_t *)msg, strlen(msg));
                    }
                    uart_flush_input(uart_num);
                    process_buffer_len = 0;
                    break;

                case UART_BREAK:
                    if (logger && logger->current_level >= WARNING) {
                        const char *msg = "UART1: Break detected.";
                        log_message(WARNING, __func__, (const uint8_t *)msg, strlen(msg));
                    }
                    break;

                case UART_PARITY_ERR:
                    if (logger && logger->current_level >= WARNING) {
                        const char *msg = "UART1: Parity Error.";
                        log_message(WARNING, __func__, (const uint8_t *)msg, strlen(msg));
                    }
                    break;

                case UART_FRAME_ERR:
                    if (logger && logger->current_level >= WARNING) {
                        const char *msg = "UART1: Frame Error.";
                        log_message(WARNING, __func__, (const uint8_t *)msg, strlen(msg));
                    }
                    break;

                default: {
                    if (logger && logger->current_level >= WARNING) {
                        char msg[50];
                        snprintf(msg, sizeof(msg), "UART1: Unhandled UART event type %d.", event.type);
                        log_message(WARNING, __func__, (const uint8_t *)msg, strlen(msg));
                    }
                    break;
                }
            }
        }
    }
}


void uart0_Send(void *pvParameters)
{
    uart0_fixed_message_t msg;

    while (1)
    {
        if (xQueueReceive(uart0_send_queue, &msg, portMAX_DELAY))
        {
            size_t frame_length = (msg.is_api ? (FRAME_HEADER_SIZE + sizeof(uint16_t)) : (KM_HEADER_SIZE + KM_FOOTER_SIZE)) + msg.length;

            if (msg.length == 0)
            {
                ESP_LOGW(TAG, "UART0_Send: Message length is 0.");
            }

            uint8_t frame[FRAME_HEADER_SIZE + sizeof(uint16_t) + MAX_FRAME_SIZE + KM_HEADER_SIZE + KM_FOOTER_SIZE];

            if (frame_length > sizeof(frame))
            {
                ESP_LOGE(TAG, "UART0_Send: Frame size %zu exceeds maximum buffer size %zu. Discarding frame.", frame_length, sizeof(frame));
                continue;
            }

            size_t header_offset = 0;

            if (msg.is_api)
            {
                memcpy(frame, STANDARD_HEADER, FRAME_HEADER_SIZE);
                header_offset += FRAME_HEADER_SIZE;
                frame[header_offset] = (uint8_t)(msg.length & 0xFF);
                frame[header_offset + 1] = (uint8_t)((msg.length >> 8) & 0xFF);
                header_offset += sizeof(uint16_t);
            }
            else
            {
                // Add the KM_HEADER when msg.is_api is false
                memcpy(frame, KM_HEADER, KM_HEADER_SIZE);
                header_offset += KM_HEADER_SIZE;
            }

            memcpy(&frame[header_offset], msg.data, msg.length);
            header_offset += msg.length;

            if (!msg.is_api)
            {
                // Add the KM_FOOTER when msg.is_api is false
                memcpy(&frame[header_offset], KM_FOOTER, KM_FOOTER_SIZE);
                header_offset += KM_FOOTER_SIZE;
            }

            int bytes_written = uart_write_bytes(UART_NUM_0, (const char *)frame, frame_length);
            if (bytes_written < 0)
            {
                ESP_LOGE(TAG, "UART0_Send: UART write error: %d", bytes_written);
                continue;
            }
            else if ((size_t)bytes_written != frame_length)
            {
                ESP_LOGE(TAG, "UART0_Send: Mismatch in bytes written. Expected: %zu, Written: %d", frame_length, bytes_written);
                size_t remaining = frame_length - bytes_written;
                int retry_bytes = uart_write_bytes(UART_NUM_0, (const char *)&frame[bytes_written], remaining);
                if (retry_bytes < 0 || (size_t)retry_bytes != remaining)
                {
                    ESP_LOGE(TAG, "UART0_Send: Failed to resend remaining bytes. Remaining: %zu, Resent: %d", remaining, retry_bytes);
                }
                else
                {
                    ESP_LOGD(TAG, "UART0_Send: Successfully resent remaining %zu bytes.", remaining);
                }
            }
            else
            {
                ESP_LOGD(TAG, "UART0_Send: Frame of length %zu sent successfully.", frame_length);
            }
        }
    }
}





/**
 * @brief Task responsible for sending UART1 messages from the UART1 send queue.
 *
 * @param pvParameters Not used.
 */
void uart1_Send(void *pvParameters)
{
    uart1_fixed_message_t msg;

    while (1)
    {
        if (xQueueReceive(uart1_send_queue, &msg, portMAX_DELAY))
        {
            // Calculate the total frame length: header size + size field + data
            size_t frame_length = FRAME_HEADER_SIZE + sizeof(uint16_t) + msg.length;

            // Handle edge case: Empty message
            if (msg.length == 0) {
                ESP_LOGW(TAG, "UART1_Send: Message length is 0. Sending only header and size field.");
            }

            // Allocate a local buffer on the stack to hold the frame
            uint8_t frame[FRAME_HEADER_SIZE + sizeof(uint16_t) + MAX_FRAME_SIZE];

            // Ensure the frame length does not exceed the maximum allowed size
            if (frame_length > sizeof(frame)) {
                ESP_LOGE(TAG, "UART1_Send: Frame size %zu exceeds maximum buffer size %zu. Discarding frame.", frame_length, sizeof(frame));
                continue;
            }

            // Copy the appropriate header to the beginning of the frame buffer
            if (msg.is_ep0) {
                memcpy(frame, EP0_HEADER, FRAME_HEADER_SIZE);
            }
            else {
                memcpy(frame, STANDARD_HEADER, FRAME_HEADER_SIZE);
            }

            // Copy the size of the data (uint16_t) after the header (little-endian)
            frame[FRAME_HEADER_SIZE] = (uint8_t)(msg.length & 0xFF);
            frame[FRAME_HEADER_SIZE + 1] = (uint8_t)((msg.length >> 8) & 0xFF);

            // Copy the actual data to the buffer after the size field
            memcpy(&frame[FRAME_HEADER_SIZE + sizeof(uint16_t)], msg.data, msg.length);

            // Send the entire message (header + size + data) to UART1 using the UART driver's internal TX buffer
            int bytes_written = uart_write_bytes(UART_NUM_1, (const char *)frame, frame_length);
            if (bytes_written < 0) {
                ESP_LOGE(TAG, "UART1_Send: UART write error: %d", bytes_written);
                continue;
            }
            else if ((size_t)bytes_written != frame_length) {
                ESP_LOGE(TAG, "UART1_Send: Mismatch in bytes written. Expected: %zu, Written: %d", frame_length, bytes_written);

                // Retry sending the remaining bytes
                size_t remaining = frame_length - bytes_written;
                int retry_bytes = uart_write_bytes(UART_NUM_1, (const char *)&frame[bytes_written], remaining);
                if (retry_bytes < 0 || (size_t)retry_bytes != remaining) {
                    ESP_LOGE(TAG, "UART1_Send: Failed to resend remaining bytes. Remaining: %zu, Resent: %d", remaining, retry_bytes);
                }
                else {
                    ESP_LOGD(TAG, "UART1_Send: Successfully resent remaining %zu bytes.", remaining);
                }
            }
            else {
                ESP_LOGD(TAG, "UART1_Send: Frame of length %zu sent successfully.", frame_length);
            }
        }
    }
}




// ========================================
// UART Setup
// ========================================

/**
 * @brief Initializes and configures UART0 and UART1, and creates necessary tasks.
 */
void setupSerial() {
    // Initialize semaphore for LED control
    ledFlashSemaphore = xSemaphoreCreateBinary();
    if (ledFlashSemaphore == NULL) {
        ESP_LOGE(TAG, "Failed to create ledFlashSemaphore");
    }
    xSemaphoreGive(ledFlashSemaphore);

    // Create send queues for UART0 and UART1
    uart0_send_queue = xQueueCreate(20, sizeof(uart1_fixed_message_t));
    uart1_send_queue = xQueueCreate(20, sizeof(uart1_fixed_message_t));
    if (uart0_send_queue == NULL || uart1_send_queue == NULL) {
        ESP_LOGE(TAG, "Failed to create UART send queues");
    }

    // Create UART event queues
    uart0_rx_events = xQueueCreate(20, sizeof(uart_event_t));
    uart1_rx_events = xQueueCreate(20, sizeof(uart_event_t));
    if (uart0_rx_events == NULL || uart1_rx_events == NULL) {
        ESP_LOGE(TAG, "Failed to create UART RX queues");
    }

    // UART Configuration Structures
    uart_config_t uart0_config = {
        .baud_rate = UART_0_SPEED,
        .data_bits = UART_DATA_8_BITS,
        .parity    = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_APB,
    };

    uart_config_t uart1_config = {
        .baud_rate = UART_1_SPEED,  // Set UART 1 baud rate
        .data_bits = UART_DATA_8_BITS,
        .parity    = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_APB,
    };

    // Configure UART0
    ESP_ERROR_CHECK(uart_param_config(UART_NUM_0, &uart0_config));  // Configure UART 0 with uart0_config
    ESP_ERROR_CHECK(uart_set_pin(UART_NUM_0, UART_0_TX, UART_0_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));  // Set UART 0 TX and RX pins
    ESP_ERROR_CHECK(uart_driver_install(UART_NUM_0, RX_BUFFER_SIZE, 1024, 20, &uart0_rx_events, 0));  // Install UART 0 driver

    // Configure UART1
    ESP_ERROR_CHECK(uart_param_config(UART_NUM_1, &uart1_config));  // Configure UART 1 with uart1_config
    ESP_ERROR_CHECK(uart_set_pin(UART_NUM_1, UART_1_TX, UART_1_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));  // Set UART 1 TX and RX pins
    ESP_ERROR_CHECK(uart_driver_install(UART_NUM_1, RX_BUFFER_SIZE, 1024, 20, &uart1_rx_events, 0));  // Install UART 1 driver

    // Create tasks for UART data handling and sending
    xTaskCreate(controlLedTask, "ControlLedTask", 6114, NULL, 1, &LedFlash);
    xTaskCreate(uart0_in, "uart0_in", 6144, NULL, 3, NULL);
    xTaskCreate(uart1_in, "uart1_in", 6144, NULL, 6, NULL);
    xTaskCreate(uart0_Send, "UART0_Send_Task", 6144, NULL, 5, NULL);
    xTaskCreate(uart1_Send, "UART1_Send_Task", 5120, NULL, 4, NULL);

    uart0_frame_queue = xQueueCreate(FRAME_QUEUE_LENGTH, sizeof(uart0_frame_t));
    xTaskCreate(uart0_frame_consumer, "UART0FrameConsumer", 3096, NULL, tskIDLE_PRIORITY + 1, NULL);

    uart1_frame_queue = xQueueCreate(FRAME_QUEUE_LENGTH, sizeof(uart1_frame_t));
    xTaskCreate(uart1_frame_consumer, "UART1FrameConsumer", 6096, NULL, tskIDLE_PRIORITY + 1, NULL);



    // Set up button ISR for LED control
    setupButtonISR();

    xTaskCreate(resetBaudRateTask, "Reset Baud Rate Task", 3096, NULL, 3, &resetBaudRateTaskHandle);

    ESP_LOGI(TAG, "UARTs and related tasks have been successfully initialized.");
}





// ========================================
// UART_0 Speed Change
// ========================================



void Change_Serial0(uint32_t baud_rate) {
    //printf("Change_Serial0 called with baud rate: %u.\n", (unsigned int)baud_rate);

    // Validate the baud rate
    if (baud_rate < 115200 || baud_rate > 4000000) {
        printf("Invalid baud rate: %u. Must be between 115200 and 4000000.\n", 
               (unsigned int)baud_rate);
        return;
    }

    // Wait for any pending TX to complete and flush UART0
    uart_wait_tx_done(UART_NUM_0, pdMS_TO_TICKS(100));
    uart_flush(UART_NUM_0);
    esp_log_level_set(TAG, ESP_LOG_NONE);

    // Set the new baud rate
    esp_err_t err = uart_set_baudrate(UART_NUM_0, baud_rate);
    esp_log_level_set(TAG, ESP_LOG_INFO);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to set UART0 baud rate to %u. Error: %s", 
                 (unsigned int)baud_rate, esp_err_to_name(err));
        return;
    }

    UART_0_SPEED = baud_rate;

 //   printf("Com port change accepted\n");
    ESP_LOGI(TAG, "UART0 baud rate successfully changed to %u.", (unsigned int)baud_rate);
}





// ========================================
// UART 0 Sending Functions
// ========================================

void sendMessage0(const uint8_t *data, uint16_t length, bool use_header) {
    if (length > MAX_FRAME_SIZE) {
        ESP_LOGE(TAG, "sendMessage0: Data length %u exceeds MAX_FRAME_SIZE %d. Message not sent.", length, MAX_FRAME_SIZE);
        return;
    }

    uart0_fixed_message_t msg;
    memset(&msg, 0, sizeof(uart0_fixed_message_t));  // Clear the message structure
    memcpy(msg.data, data, length);                  // Copy the data into the message
    msg.length = length;                             // Set the data length
    msg.is_api = use_header;                         // Set whether to use the header

    if (xQueueSend(uart0_send_queue, &msg, portMAX_DELAY) != pdTRUE) {
        ESP_LOGE(TAG, "sendMessage0: Failed to enqueue message for UART0.");
    } else {
        ESP_LOGD(TAG, "sendMessage0: Enqueued message of length %u for UART0. Header: %s",
                 length, use_header ? "Included" : "Not Included");
    }
}




// ========================================
// UART 1 Sending Functions
// ========================================

void sendMessage1(const uint8_t *data, uint16_t length) {
    if (length > MAX_FRAME_SIZE) {
        ESP_LOGE(TAG, "sendMessage1: Data length %u exceeds MAX_FRAME_SIZE %d. Message not sent.", length, MAX_FRAME_SIZE);
        return;
    }

    uart1_fixed_message_t msg;
    memset(&msg, 0, sizeof(uart1_fixed_message_t));  // Clear the message structure
    memcpy(msg.data, data, length);  // Copy only the provided data
    msg.length = length;             // Set the message length to the length of the data
    msg.is_ep0 = false;              // Indicate that STANDARD_HEADER should be used

    if (xQueueSend(uart1_send_queue, &msg, portMAX_DELAY) != pdTRUE) {
        ESP_LOGE(TAG, "sendMessage1: Failed to enqueue message for UART1.");
    } else {
        ESP_LOGD(TAG, "sendMessage1: Enqueued standard message of length %u for UART1.", length);
    }
}

void sendMessage1_EP0(const uint8_t *data, uint16_t length) {
    if (length > MAX_FRAME_SIZE) {
        ESP_LOGE(TAG, "sendMessage1_EP0: Data length %u exceeds MAX_FRAME_SIZE %d. Message not sent.", length, MAX_FRAME_SIZE);
        return;
    }

    uart1_fixed_message_t msg;
    memset(&msg, 0, sizeof(uart1_fixed_message_t));  // Clear the message structure
    memcpy(msg.data, data, length);  // Copy only the provided data
    msg.length = length;             // Set the message length to the length of the data
    msg.is_ep0 = true;               // Indicate that EP0_HEADER should be used

    if (xQueueSend(uart1_send_queue, &msg, portMAX_DELAY) != pdTRUE) {
        ESP_LOGE(TAG, "sendMessage1_EP0: Failed to enqueue EP0 message for UART1.");
    } else {
        ESP_LOGD(TAG, "sendMessage1_EP0: Enqueued EP0 message of length %u for UART1.", length);
    }
}


// ========================================
// Flush Queue Functions
// ========================================

/**
 * @brief Flushes all messages from the UART0 send queue.
 * 
 * Call this during disconnection to clear pending messages.
 */
void flushSendQueue_UART0() {
    uart0_fixed_message_t msg;
    int flushedMessages = 0;
    while (uxQueueMessagesWaiting(uart0_send_queue) > 0) {
        if (xQueueReceive(uart0_send_queue, &msg, 0) == pdPASS) {
            flushedMessages++;
        }
    }
    ESP_LOGI(TAG, "Flushed %d messages from UART0 send queue.", flushedMessages);
}

/**
 * @brief Flushes all messages from the UART1 send queue.
 * 
 * Call this during disconnection to clear pending messages.
 */
void flushSendQueue_UART1() {
    uart1_fixed_message_t msg;
    int flushedMessages = 0;
    while (uxQueueMessagesWaiting(uart1_send_queue) > 0) {
        if (xQueueReceive(uart1_send_queue, &msg, 0) == pdPASS) {
            flushedMessages++;
        }
    }
    ESP_LOGI(TAG, "Flushed %d messages from UART1 send queue.", flushedMessages);
}

/**
 * @brief Flushes all messages from both UART0 and UART1 send queues.
 * 
 * Call this during disconnection to clear pending messages.
 */
void flushSendQueue() {
    flushSendQueue_UART0();
    flushSendQueue_UART1();
}

// ========================================
// LED Control
// ========================================

/**
 * @brief Task to control LED flashing.
 * 
 * @param pvParameters Not used.
 */
void controlLedTask(void *pvParameters) {
    // Configure GPIO_NUM_9 as output
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << GPIO_NUM_9),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io_conf);

    while (1) {
        // Wait for notification
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY); 
        gpio_set_level(GPIO_NUM_9, 1); 
        vTaskDelay(10 / portTICK_PERIOD_MS); 
        gpio_set_level(GPIO_NUM_9, 0); 
        vTaskDelay(30 / portTICK_PERIOD_MS);  
    }
}

/**
 * @brief Triggers LED flash by notifying the LED control task.
 */
void triggerLedFlash() {
    xSemaphoreTake(ledFlashSemaphore, (TickType_t)0);
    xTaskNotifyGive(LedFlash);
    xSemaphoreGive(ledFlashSemaphore); 
}