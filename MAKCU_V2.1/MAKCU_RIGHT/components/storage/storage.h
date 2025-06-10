#ifndef STORAGE_H
#define STORAGE_H

#include "nvs_flash.h"
#include "nvs.h"
#include <stdio.h>
#include <string.h>
#include "log1.h"



extern int32_t UART_0_SPEED;
extern bool is_115k;

// Initialize storage and load configurations
void storage_init(void);

// Functions to set configurations
esp_err_t nvs_set_baud_rate(const uint8_t *data);
esp_err_t nvs_set_log_level(const uint8_t *log_level);

// Functions to get configurations
esp_err_t nvs_get_baud_rate(int32_t *baud_rate);
esp_err_t nvs_get_log_level(uint8_t *log_level);

// Functions to erase NVS data
esp_err_t erase_namespace(const char *namespace);
esp_err_t erase_key(const char *namespace, const char *key);
#endif // STORAGE_H
