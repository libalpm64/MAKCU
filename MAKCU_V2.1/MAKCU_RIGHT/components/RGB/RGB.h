#ifndef RGB_H
#define RGB_H

#include <stdint.h> // For uint8_t
#include <stdio.h>
#include "driver/gpio.h"
#include "esp_log.h"
#include "led_strip.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#define BLINK_GPIO 48
// Initialize the RGB LED
void rgb_led_init(void);

// Set the RGB LED state (0 = OFF, 1 = ON)
void rgb_led_flash();

#endif // LED_H
