// storage.h
#ifndef STORAGE_H
#define STORAGE_H

#include "esp_err.h"
#include <stdbool.h>
#include "uart_protocol.h"


typedef struct {
    uint16_t vid;                   // Vendor ID
    uint16_t pid;                   // Product ID
    bool change_serial;             // Flag for serial number customization
    char changed_serial[MAX_STRING_LENGTH]; // Custom or original serial number
} usb_storage_device_info_t;

void storage_init(void);
esp_err_t nvs_store_device_async(uint16_t vid, uint16_t pid, bool change_serial, const char *serial_number);
int find_device_index(uint16_t vid, uint16_t pid); // Expose for external use
esp_err_t get_device_info(uint16_t vid, uint16_t pid, usb_storage_device_info_t *info); // Getter for device info

#endif // STORAGE_H