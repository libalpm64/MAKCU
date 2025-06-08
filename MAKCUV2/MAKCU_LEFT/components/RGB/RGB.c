#include "RGB.h"

//static const char *TAG = "rgb_led_task";

led_strip_handle_t led_strip;
TaskHandle_t led_task_handle;

// RGB LED Task
void rgb_led_task(void *arg)
{
    while (true)
    {
        if (ulTaskNotifyTake(pdTRUE, portMAX_DELAY) > 0)
        {

            // Flash the LED (set to green)
            led_strip_set_pixel(led_strip, 0, 0, 255, 0);
            led_strip_refresh(led_strip);
            vTaskDelay(pdMS_TO_TICKS(25));
            led_strip_clear(led_strip);
            vTaskDelay(pdMS_TO_TICKS(25));
        }
    }
}


// Initialize the RGB LED
void rgb_led_init()
{
    //ESP_LOGI(TAG, "Initializing RGB LED!");

    // LED strip configuration
    led_strip_config_t strip_config = {
        .strip_gpio_num = BLINK_GPIO,
        .max_leds = 1,
    };

    // RMT configuration for the LED strip
    led_strip_rmt_config_t rmt_config = {
        .resolution_hz = 10 * 1000 * 1000,
        .flags.with_dma = false,
    };

    // Initialize the LED strip
    ESP_ERROR_CHECK(led_strip_new_rmt_device(&strip_config, &rmt_config, &led_strip));
    led_strip_clear(led_strip);

    xTaskCreate(rgb_led_task, "RGB LED Task", 4096, NULL, 4, &led_task_handle);
    rgb_led_flash();
}

void rgb_led_flash()
{
    if (led_task_handle != NULL)
    {
        BaseType_t xHigherPriorityTaskWoken = pdFALSE;
        vTaskNotifyGiveFromISR(led_task_handle, &xHigherPriorityTaskWoken);
        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    }
}
