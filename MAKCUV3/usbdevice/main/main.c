// main.c

#include "main.h"

#define FIRMWARE_VERSION "3.2.0"

static const char *TAG = "MAKCU";

void app_main(void) {

    ESP_LOGI(TAG,
             "\n\n***********************\n"
             "MAKCU 2024-2025,\n"
             "Designer: .ihack\n"
             "www.makcu.com\n"
             "firmware version: %s\n"
             "***********************\n",
             FIRMWARE_VERSION);

    burnEfuses();
    uart1_protocol_init();
    storage_init();
    led_init();
    setupUart0();
    initialize_endpoint_descriptors();
    w5500_start();
    setupButtonISR();

}
