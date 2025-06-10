#include "uart_.h"

// ==================================================
// UART0 - Serial Code Section
// ==================================================

//#define DEBUG



static const char *UART0_TAG = "SERIAL_SETUP";

// Constant header/footer definitions
const uint8_t STANDARD_HEADER[FRAME_HEADER_SIZE] = {0xDE, 0xAD};
const uint8_t LEGACY_HEADER[FRAME_HEADER_SIZE]   = { 'k', 'm'};
const uint8_t EP0_HEADER[FRAME_HEADER_SIZE]      = {0xBE, 0xEF};
const uint8_t KM_HEADER[KM_HEADER_SIZE]          = {0x6B, 0x6D, 0x2E};
const uint8_t KM_FOOTER[KM_FOOTER_SIZE]          = {0x0D, 0x0A, 0x3E, 0x3E, 0x3E, 0x20};

const uint8_t TERMINATOR_BYTES[] = { '\r', '\n', ';' };
const size_t NUM_TERMINATOR_BYTES = sizeof(TERMINATOR_BYTES) / sizeof(TERMINATOR_BYTES[0]);

// Global variables and task handles for UART0
TaskHandle_t resetBaudRateTaskHandle = NULL;
SemaphoreHandle_t serial0_semaphore;
bool is_115k = true;

const int UART_0_RX = UART_PIN_NO_CHANGE;
const int UART_0_TX = UART_PIN_NO_CHANGE;
extern int32_t UART_0_SPEED;

portMUX_TYPE uart0_send_mux = portMUX_INITIALIZER_UNLOCKED;

QueueHandle_t uart0_rx_events;
QueueHandle_t uart0_send_queue;
QueueHandle_t uart0_frame_queue;

#define UART0_FRAME_POOL_SIZE 20
static uint8_t uart0_frame_pool[UART0_FRAME_POOL_SIZE][MAX_FRAME_SIZE];
static uint32_t uart0_frame_pool_bitmap = 0;  // Bitmap to track used/free slots

#define SERIAL0_SEM_TIMEOUT pdMS_TO_TICKS(1)
#define MAX_RETRY_COUNT 10

// Updated allocation function using bitmap
static uint8_t *allocate_uart0_frame_buffer(size_t frameSize, uint8_t *pool_index) {
    if (frameSize > MAX_FRAME_SIZE) return NULL;
    
    for (uint8_t i = 0; i < UART0_FRAME_POOL_SIZE; i++) {
        if (!(uart0_frame_pool_bitmap & (1U << i))) {  // Check if slot is free
            uart0_frame_pool_bitmap |= (1U << i);      // Mark as used
            *pool_index = i;
            return uart0_frame_pool[i];
        }
    }
    return NULL;
}

// Updated free function using bitmap
static void free_uart0_frame_buffer(uint8_t pool_index) {
    if (pool_index < UART0_FRAME_POOL_SIZE) {
        uart0_frame_pool_bitmap &= ~(1U << pool_index);  // Mark as free
    }
}

static inline bool is_terminator_byte(uint8_t byte) {
    for (size_t i = 0; i < NUM_TERMINATOR_BYTES; i++) {
        if (byte == TERMINATOR_BYTES[i]) return true;
    }
    return false;
}

static size_t process_standard_frame(void) {
    size_t available = ring_buffer_available(&uart0_ring);
    if (available < FRAME_HEADER_SIZE + LENGTH_SIZE) return 0;

    // Extract frame size in one operation
    uint8_t length_bytes[LENGTH_SIZE];
    ring_buffer_copy_from(&uart0_ring, FRAME_HEADER_SIZE, length_bytes, LENGTH_SIZE);
    size_t frameSize = length_bytes[0] | (length_bytes[1] << 8);

    size_t total_frame_size = FRAME_HEADER_SIZE + LENGTH_SIZE + frameSize;
    if (frameSize > MAX_FRAME_SIZE || available < total_frame_size) {
        #ifdef DEBUG
        if (frameSize > MAX_FRAME_SIZE) {
            ESP_LOGE(UART0_TAG, "UART0: Invalid standard frame size %u. Skipping frame.", frameSize);
        }
        #endif
        return (frameSize > MAX_FRAME_SIZE) ? FRAME_HEADER_SIZE : 0;
    }

    uint8_t pool_index;
    uint8_t *payload = allocate_uart0_frame_buffer(frameSize, &pool_index);
    if (payload == NULL) {
        #ifdef DEBUG
        ESP_LOGE(UART0_TAG, "UART0: Static pool allocation failure for standard frame payload.");
        #endif
        return total_frame_size;
    }

    ring_buffer_copy_from(&uart0_ring, FRAME_HEADER_SIZE + LENGTH_SIZE, payload, frameSize);

    uart0_frame_t frame = { .data = payload, .length = frameSize, .pool_index = pool_index };
    if (xQueueSend(uart0_frame_queue, &frame, portMAX_DELAY) != pdTRUE) {
        #ifdef DEBUG
        ESP_LOGE(UART0_TAG, "UART0: Failed to enqueue standard frame.");
        #endif
        free_uart0_frame_buffer(pool_index);
    }
    return total_frame_size;
}

static size_t process_legacy_frame(void) {
    size_t available = ring_buffer_available(&uart0_ring);
    if (available <= FRAME_HEADER_SIZE) return 0;

    // Copy a block of data to search for terminator locally
    size_t max_search = (available > MAX_FRAME_SIZE + FRAME_HEADER_SIZE) ? 
                        MAX_FRAME_SIZE + FRAME_HEADER_SIZE : available;
    uint8_t temp_buffer[MAX_FRAME_SIZE + FRAME_HEADER_SIZE];
    ring_buffer_copy_from(&uart0_ring, FRAME_HEADER_SIZE, temp_buffer, max_search - FRAME_HEADER_SIZE);

    size_t terminator_index = FRAME_HEADER_SIZE;
    for (size_t i = 0; i < max_search - FRAME_HEADER_SIZE; i++) {
        if (is_terminator_byte(temp_buffer[i])) {
            terminator_index = FRAME_HEADER_SIZE + i;
            break;
        }
    }
    if (terminator_index == available) return 0;

    size_t payload_length = terminator_index - FRAME_HEADER_SIZE;
    size_t total_frame_size = FRAME_HEADER_SIZE + payload_length + 1;
    if (payload_length > MAX_FRAME_SIZE) {
        #ifdef DEBUG
        ESP_LOGE(UART0_TAG, "UART0: Payload too large for legacy frame (%zu bytes). Skipping.", payload_length);
        #endif
        return total_frame_size;
    }

    uint8_t pool_index;
    uint8_t *payload = allocate_uart0_frame_buffer(payload_length, &pool_index);
    if (payload == NULL) {
        #ifdef DEBUG
        ESP_LOGE(UART0_TAG, "UART0: Static pool allocation failure for legacy frame payload.");
        #endif
        return total_frame_size;
    }

    // Copy payload from temp_buffer instead of ring buffer
    memcpy(payload, temp_buffer, payload_length);

    uart0_frame_t frame = { .data = payload, .length = payload_length, .pool_index = pool_index };
    if (xQueueSend(uart0_frame_queue, &frame, portMAX_DELAY) != pdTRUE) {
        #ifdef DEBUG
        ESP_LOGE(UART0_TAG, "UART0: Failed to enqueue legacy frame.");
        #endif
        free_uart0_frame_buffer(pool_index);
    }
    return total_frame_size;
}

static void process_uart0_ring_frames(void) {
    size_t available = ring_buffer_available(&uart0_ring);
    while (available >= FRAME_HEADER_SIZE) {
        if (ring_buffer_memcmp(&uart0_ring, 0, STANDARD_HEADER, FRAME_HEADER_SIZE) == 0) {
            size_t consumed = process_standard_frame();
            if (consumed == 0) break;
            ring_buffer_advance(&uart0_ring, consumed);
        } else if (ring_buffer_memcmp(&uart0_ring, 0, LEGACY_HEADER, FRAME_HEADER_SIZE) == 0) {
            size_t consumed = process_legacy_frame();
            if (consumed == 0) break;
            ring_buffer_advance(&uart0_ring, consumed);
        } else {
            #ifdef DEBUG
            ESP_LOGW(UART0_TAG, "UART0: Invalid header in ring buffer. Skipping one byte.");
            #endif
            ring_buffer_advance(&uart0_ring, 1);
        }
        available = ring_buffer_available(&uart0_ring);
    }
}

void uart0_frame_consumer(void *pvParameters) {
    uart0_frame_t frame;
    for (;;) {
        // Changed: Use portMAX_DELAY to wait indefinitely
        if (xQueueReceive(uart0_frame_queue, &frame, portMAX_DELAY) == pdTRUE) {
            Serial0_RX(frame.data, frame.length);
            free_uart0_frame_buffer(frame.pool_index);
#ifdef DEBUG
            ESP_LOGD(UART0_TAG, "UART0: Processed frame of length %u from queue.", frame.length);
#endif
        }

    }
}

static uint8_t data_buffer[RX_BUFFER_SIZE];

void uart0_in(void *pvParameters) {
    uart_port_t uart_num = UART_NUM_0;
    uart_event_t event;

    for (;;) {
        if (xQueueReceive(uart0_rx_events, &event, portMAX_DELAY)) {
            switch (event.type) {
                case UART_DATA: {
                    int len = uart_read_bytes(uart_num, data_buffer, event.size, portMAX_DELAY);
                    #ifdef DEBUG
                    ESP_LOGD(UART0_TAG, "UART0: Read %d bytes from UART.", len);
                    #endif
                    if (len > 0) {
                        if (!ring_buffer_write(&uart0_ring, data_buffer, len)) {
                            #ifdef DEBUG
                            ESP_LOGW(UART0_TAG, "UART0: Ring buffer overflow.");
                            #endif
                        }
                        process_uart0_ring_frames();
                    }
                    break;
                }
                case UART_FIFO_OVF:
                case UART_BUFFER_FULL:
                    #ifdef DEBUG
                    ESP_LOGE(UART0_TAG, "UART0: FIFO/Buffer Overflow. Flushing input.");
                    #endif
                    uart_flush_input(uart_num);
                    break;
                case UART_BREAK:
                    #ifdef DEBUG
                    ESP_LOGW(UART0_TAG, "UART0: Break detected.");
                    #endif
                    break;
                case UART_PARITY_ERR:
                    #ifdef DEBUG
                    ESP_LOGW(UART0_TAG, "UART0: Parity Error.");
                    #endif
                    break;
                case UART_FRAME_ERR:
                    #ifdef DEBUG
                    ESP_LOGW(UART0_TAG, "UART0: Frame Error.");
                    #endif
                    break;
                default:
                    #ifdef DEBUG
                    ESP_LOGW(UART0_TAG, "UART0: Unhandled UART event type %d.", event.type);
                    #endif
                    break;
            }
        }
    }
}


void uart0_Send(void *pvParameters) {
    uart0_fixed_message_t msg;
    for (;;) {
        if (xQueueReceive(uart0_send_queue, &msg, portMAX_DELAY)) {
            int bytes_written = uart_write_bytes(UART_NUM_0, (const char *)msg.frame, msg.frame_length);
            if (bytes_written < 0) {
                ESP_LOGE(UART0_TAG, "UART write error.");
            } else if ((size_t)bytes_written < msg.frame_length) {
                ESP_LOGW(UART0_TAG, "Partial write: %d of %u bytes.", bytes_written, msg.frame_length);
                // Optionally handle partial writes
            }
        }
    }
}


void flushSendQueue_UART0(void) {
    uart0_fixed_message_t msg;
    int flushedMessages = 0;
    while (uxQueueMessagesWaiting(uart0_send_queue) > 0) {
        if (xQueueReceive(uart0_send_queue, &msg, 0) == pdPASS)
            flushedMessages++;
    }
    #ifdef DEBUG
    ESP_LOGI(UART0_TAG, "Flushed %d messages from UART0 send queue.", flushedMessages);
    #endif
}

void flushSendQueue(void) {
    flushSendQueue_UART0();
}

void setupButtonISR(void) {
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
#ifdef DEBUG
    ESP_LOGI(UART0_TAG, "Button ISR setup on GPIO %d", BUTTON_GPIO);
#endif
}

void IRAM_ATTR buttonIsrHandler(void *arg) {
    // Changed: Track multiple presses and window
    static uint32_t press_count = 0;
    static uint32_t first_press_time = 0;
    static uint32_t last_press_time = 0;
    uint32_t current_time = xTaskGetTickCountFromISR() * portTICK_PERIOD_MS;
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    // Changed: 50ms debounce check
    if ((current_time - last_press_time) < DEBOUNCE_TIME) {
        return;
    }

    last_press_time = current_time;

    // New: Handle first press in sequence
    if (press_count == 0) {
        first_press_time = current_time;
        press_count = 1;
    } else {
        // New: Check if within 2-second window
        if ((current_time - first_press_time) <= PRESS_WINDOW_MS) {
            press_count++;
            // New: Trigger baud rate change on 4th press
            if (press_count >= REQUIRED_PRESSES) {
                is_115k = !is_115k;
                xTaskNotifyFromISR(resetBaudRateTaskHandle, 0, eNoAction, &xHigherPriorityTaskWoken);
                press_count = 0; // Reset count
                first_press_time = 0;
#ifdef DEBUG
                ESP_LOGI(UART0_TAG, "Button pressed 4 times, toggling baud rate to %s",
                         is_115k ? "115200" : "4000000");
#endif
            }
        } else {
            // New: Reset count if window expires
            press_count = 1;
            first_press_time = current_time;
        }
    }

    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

void resetBaudRateTask(void *param) {
    static TickType_t lastExecutionTime = 0;
    const TickType_t debounceDelay = pdMS_TO_TICKS(1000);
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        TickType_t currentTime = xTaskGetTickCount();
        if ((currentTime - lastExecutionTime) >= debounceDelay) {
            uint32_t newBaudRate = is_115k ? 115200 : 4000000;
            nvs_set_baud_rate((uint8_t *)&newBaudRate);
            lastExecutionTime = currentTime;
        } else {
            #ifdef DEBUG
            ESP_LOGW(UART0_TAG, "Baud rate adjustment ignored due to debounce delay.");
            #endif
        }
    }
}

void setupUart0(void) {
    uart0_send_queue = xQueueCreate(20, sizeof(uart0_fixed_message_t));
    if (!uart0_send_queue) {
        #ifdef DEBUG
        ESP_LOGE(UART0_TAG, "Failed to create UART send queue");
        #endif
    }

    uart0_rx_events = xQueueCreate(20, sizeof(uart_event_t));
    if (!uart0_rx_events) {
        #ifdef DEBUG
        ESP_LOGE(UART0_TAG, "Failed to create UART RX queue");
        #endif
    }

    uart_config_t uart0_config = {
        .baud_rate = UART_0_SPEED,
        .data_bits = UART_DATA_8_BITS,
        .parity    = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_APB,
    };

    ESP_ERROR_CHECK(uart_param_config(UART_NUM_0, &uart0_config));
    ESP_ERROR_CHECK(uart_set_pin(UART_NUM_0, UART_0_TX, UART_0_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_driver_install(UART_NUM_0, RX_BUFFER_SIZE, 1024, 20, &uart0_rx_events, 0));

    xTaskCreate(uart0_in, "uart0_in", 6144, NULL, 5, NULL);
    xTaskCreate(uart0_Send, "UART0_Send_Task", 6144, NULL, 4, NULL);
    uart0_frame_queue = xQueueCreate(FRAME_QUEUE_LENGTH, sizeof(uart0_frame_t));
    if (!uart0_frame_queue) {
        #ifdef DEBUG
        ESP_LOGE(UART0_TAG, "Failed to create UART frame queue");
        #endif
    }
    #ifdef DEBUG
    ESP_LOGI(UART0_TAG, "UART0 frame queue created with size %d", FRAME_QUEUE_LENGTH);
    #endif
    xTaskCreate(uart0_frame_consumer, "UART0FrameConsumer", 4096, NULL, tskIDLE_PRIORITY + 1, NULL);
    serial0_semaphore = xSemaphoreCreateBinary(); 
    xSemaphoreGive(serial0_semaphore);

    
    xTaskCreate(resetBaudRateTask, "Reset Baud Rate Task", 3096, NULL, 3, &resetBaudRateTaskHandle);

    Change_Serial0(UART_0_SPEED);

    #ifdef DEBUG
    ESP_LOGI(UART0_TAG, "UART0 and related tasks have been successfully initialized.");
    #endif
}

void Change_Serial0(uint32_t baud_rate) {
    if (baud_rate < 115200 || baud_rate > 4000000) {
        printf("Invalid baud rate: %u. Must be between 115200 and 4000000.\n", (unsigned int)baud_rate);
        return;
    }

    uart_wait_tx_done(UART_NUM_0, pdMS_TO_TICKS(100));
    uart_flush(UART_NUM_0);
    
    esp_log_level_set(UART0_TAG, ESP_LOG_NONE);
    esp_err_t err = uart_set_baudrate(UART_NUM_0, baud_rate);
    esp_log_level_set(UART0_TAG, ESP_LOG_INFO);
    if (err != ESP_OK) {
        #ifdef DEBUG
        ESP_LOGE(UART0_TAG, "Failed to set UART0 baud rate to %u. Error: %s", (unsigned int)baud_rate, esp_err_to_name(err));
        #endif
        return;
    }
    
    UART_0_SPEED = baud_rate;
    #ifdef DEBUG
    ESP_LOGI(UART0_TAG, "UART0 baud rate successfully changed to %u.", (unsigned int)baud_rate);
    #endif

    flush_flash_queues(LED_TYPE_CONTROL);

    uint32_t speed_mbps = baud_rate / 1000000;
    if (speed_mbps < 1) {
        speed_mbps = 1;
    } else if (speed_mbps > 4) {
        speed_mbps = 4;
    }
    
    trigger_flash(LED_TYPE_BOTH, (uint8_t)speed_mbps, 500, true);
}

void sendMessage0(const uint8_t *data, size_t length, bool use_header) {
    // Validate input size
    if (length > MAX_FRAME_SIZE) {
        ESP_LOGE(UART0_TAG, "Data length %u exceeds MAX_FRAME_SIZE %d.", length, MAX_FRAME_SIZE);
        return;
    }

    uart0_fixed_message_t msg;
    size_t header_offset = 0;

    if (use_header) {
        // Check total frame size
        if (FRAME_HEADER_SIZE + 2 + length > MAX_FRAME_LENGTH) {
            ESP_LOGE(UART0_TAG, "Frame size exceeds MAX_FRAME_LENGTH.");
            return;
        }
        // Add header
        memcpy(msg.frame, STANDARD_HEADER, FRAME_HEADER_SIZE);
        header_offset += FRAME_HEADER_SIZE;
        // Add length field
        msg.frame[header_offset] = (uint8_t)(length & 0xFF);
        msg.frame[header_offset + 1] = (uint8_t)((length >> 8) & 0xFF);
        header_offset += 2;
    } else {
        // Check total frame size
        if (KM_HEADER_SIZE + length + KM_FOOTER_SIZE > MAX_FRAME_LENGTH) {
            ESP_LOGE(UART0_TAG, "Frame size exceeds MAX_FRAME_LENGTH.");
            return;
        }
        // Add KM header
        memcpy(msg.frame, KM_HEADER, KM_HEADER_SIZE);
        header_offset += KM_HEADER_SIZE;
    }

    // Copy data
    memcpy(&msg.frame[header_offset], data, length);
    header_offset += length;

    // Add footer if needed
    if (!use_header) {
        memcpy(&msg.frame[header_offset], KM_FOOTER, KM_FOOTER_SIZE);
        header_offset += KM_FOOTER_SIZE;
    }

    msg.frame_length = header_offset;

    // Enqueue the message
    if (xQueueSend(uart0_send_queue, &msg, portMAX_DELAY) != pdTRUE) {
        ESP_LOGE(UART0_TAG, "Failed to enqueue message for UART0.");
    }
}