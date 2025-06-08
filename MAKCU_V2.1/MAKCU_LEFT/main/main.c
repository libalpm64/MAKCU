#include "main.h"


void init_debug(void) {
    uint16_t buffer_size = 20; 
    char initial_log[buffer_size];
    if (logger && logger->current_level >= DEBUG) {
    snprintf(initial_log, buffer_size, "MAKCU v2 LEFT");
        uint16_t message_length = (uint16_t)strlen(initial_log);
        log_message(DEBUG, __func__, (const uint8_t *)initial_log, message_length);
    }
}

void app_main(void) {
    burnEfuses();
    storage_init();
    log_init();
    initialize_Queue();
    rgb_led_init();
    setupSerial();
    create_command_task(&readyTaskHandle);
    init_debug();
    initialize_km_click_();
    init_km_command_queue();
    create_km_processing_task();
}
