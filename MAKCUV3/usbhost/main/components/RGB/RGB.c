#include "RGB.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "led_strip.h"

#define TAG "RGB_LED"

led_strip_handle_t led_strip = NULL;
TaskHandle_t rgbFlashTaskHandle = NULL;
TaskHandle_t controlLedTaskHandle = NULL;

static QueueHandle_t rgb_flash_queue = NULL;
static QueueHandle_t led_flash_queue = NULL;

typedef enum {
    LED_STATE_OFF,
    LED_STATE_ON
} led_state_t;

typedef struct {
    uint8_t flashCount;
    uint16_t flashDelayMs;
    bool force;
} led_flash_params_t;

static volatile led_state_t rgb_state = LED_STATE_OFF;
static volatile led_state_t led_state = LED_STATE_OFF;

static void send_flash_command(QueueHandle_t queue, uint8_t flashCount, uint16_t flashDelayMs, bool force, const char *name) {
    led_flash_params_t params = { .flashCount = flashCount, .flashDelayMs = flashDelayMs, .force = force };
    
    if (force) {
        xQueueReset(queue);
        if (xQueueSendToFront(queue, &params, pdMS_TO_TICKS(50)) != pdPASS) {
            ESP_LOGW(TAG, "Failed to send forced flash command to %s", name);
        }
    } else {
        if (xQueueSend(queue, &params, 0) != pdPASS) {
#ifdef DEBUG
            ESP_LOGW(TAG, "Failed to send flash command to %s", name);
#endif
        }
    }
}

void rgb_flash_task(void *arg) {
    led_flash_params_t params;
    for (;;) {
        if (xQueueReceive(rgb_flash_queue, &params, portMAX_DELAY) == pdTRUE) {
            uint8_t remaining_flashes = params.flashCount;
            
            while (remaining_flashes > 0) {
                if (uxQueueMessagesWaiting(rgb_flash_queue) > 0 && !params.force) {
                    break;
                }
                
                rgb_state = LED_STATE_ON;
                led_strip_set_pixel(led_strip, 0, 0, 255, 0); // Green flash
                led_strip_refresh(led_strip);
                vTaskDelay(pdMS_TO_TICKS(params.flashDelayMs));
                
                rgb_state = LED_STATE_OFF;
                led_strip_clear(led_strip);
                led_strip_refresh(led_strip);
                vTaskDelay(pdMS_TO_TICKS(params.flashDelayMs));
                
                remaining_flashes--;
            }
        }
    }
}

void controlLedTask(void *pvParameters) {
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << FLASH_LED_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io_conf);
    
    led_flash_params_t params;
    for (;;) {
        if (xQueueReceive(led_flash_queue, &params, portMAX_DELAY) == pdTRUE) {
            uint8_t remaining_flashes = params.flashCount ? params.flashCount : 1;
            params.flashDelayMs = params.flashDelayMs ? params.flashDelayMs : 40;
            
            while (remaining_flashes > 0) {
                if (uxQueueMessagesWaiting(led_flash_queue) > 0 && !params.force) {
                    break;
                }
                
                led_state = LED_STATE_ON;
                gpio_set_level(FLASH_LED_GPIO, 1);
                vTaskDelay(pdMS_TO_TICKS(params.flashDelayMs));
                
                led_state = LED_STATE_OFF;
                gpio_set_level(FLASH_LED_GPIO, 0);
                vTaskDelay(pdMS_TO_TICKS(params.flashDelayMs));
                
                remaining_flashes--;
            }
        }
    }
}

void led_init(void) {
    // Configure LED strip with RMT
    led_strip_config_t strip_config = {
        .strip_gpio_num = BLINK_GPIO,
        .max_leds = 1,                    // Single LED to minimize RMT buffer size
        .led_pixel_format = LED_PIXEL_FORMAT_GRB, // WS2812 format
        .led_model = LED_MODEL_WS2812,    // Adjust if using a different LED type
    };
    
    led_strip_rmt_config_t rmt_config = {
        .resolution_hz = 10 * 1000 * 1000, // 10 MHz resolution
        .flags.with_dma = false,           // No DMA to simplify and reduce allocation risk
    };

    // Initialize LED strip; internal RMT buffers are managed by the library
    ESP_ERROR_CHECK(led_strip_new_rmt_device(&strip_config, &rmt_config, &led_strip));
    led_strip_clear(led_strip);

    // Create queues for flashing tasks
    rgb_flash_queue = xQueueCreate(10, sizeof(led_flash_params_t));
    led_flash_queue = xQueueCreate(10, sizeof(led_flash_params_t));

    // Start tasks
    xTaskCreate(rgb_flash_task, "RGBFlashTask", 4096, NULL, 5, &rgbFlashTaskHandle);
    xTaskCreate(controlLedTask, "ControlLedTask", 6114, NULL, 5, &controlLedTaskHandle);
}

void trigger_flash(led_type_t type, uint8_t flashCount, size_t flashDelayMs, bool force) {
    if (type == LED_TYPE_RGB || type == LED_TYPE_BOTH) {
        send_flash_command(rgb_flash_queue, flashCount, flashDelayMs, force, "RGB flash queue");
    }
    if (type == LED_TYPE_CONTROL || type == LED_TYPE_BOTH) {
        send_flash_command(led_flash_queue, flashCount, flashDelayMs, force, "LED flash queue");
    }
}

void flush_flash_queues(led_type_t type) {
    if ((type == LED_TYPE_RGB || type == LED_TYPE_BOTH) && rgb_flash_queue) {
        xQueueReset(rgb_flash_queue);
    }
    if ((type == LED_TYPE_CONTROL || type == LED_TYPE_BOTH) && led_flash_queue) {
        xQueueReset(led_flash_queue);
    }
}