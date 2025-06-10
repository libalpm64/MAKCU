#ifndef RGB_H
#define RGB_H

#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define BLINK_GPIO     48
#define FLASH_LED_GPIO GPIO_NUM_9

typedef enum {
    LED_TYPE_RGB,
    LED_TYPE_CONTROL,
    LED_TYPE_BOTH
} led_type_t;

void led_init(void);
void trigger_flash(led_type_t type, uint8_t flashCount, size_t flashDelayMs, bool force);


extern TaskHandle_t rgbFlashTaskHandle;
extern TaskHandle_t controlLedTaskHandle;

#endif // RGB_H
