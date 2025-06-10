#include "main.h"

void init_debug(void) {
    uint16_t buffer_size = 20; 
    char initial_log[buffer_size];
    if (logger && logger->current_level >= DEBUG) {
    snprintf(initial_log, buffer_size, "MAKCU v2 RIGHT");
        uint16_t message_length = (uint16_t)strlen(initial_log);
        log_message(DEBUG, __func__, (const uint8_t *)initial_log, message_length);
    }
}

void app_main(void) {
    burnEfuses();
    storage_init();
    log_init();
    setupSerial();
    rgb_led_init();
    init_debug();
    usbh_initialize(0, ESP_USBH_BASE);
}