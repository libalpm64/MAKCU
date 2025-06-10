// RGB.h
#ifndef RGB_H
#define RGB_H

#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

// GPIO definitions
#define BLINK_GPIO     48          
#define FLASH_LED_GPIO GPIO_NUM_9   

typedef enum {
    LED_TYPE_RGB,
    LED_TYPE_CONTROL,
    LED_TYPE_BOTH
} led_type_t;

// Public function prototypes
void led_init(void);
void trigger_flash(led_type_t type, uint8_t flashCount, size_t flashDelayMs, bool force);
void flush_flash_queues(led_type_t type);

#endif // RGB_H
