// storage.c

#include "storage.h"
#include "esp_err.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "nvs_storage";

#define NVS_NAMESPACE "usb_devices"
#define MAX_DEVICES 15

static usb_storage_device_info_t device_database[MAX_DEVICES];
static size_t num_devices = 0;

static QueueHandle_t nvs_queue = NULL;

typedef struct {
    uint16_t vid;
    uint16_t pid;
    bool change_serial;
    char serial_number[MAX_STRING_LENGTH];
} nvs_store_request_t;


static esp_err_t nvs_load_all_devices(usb_storage_device_info_t *db, size_t *count, size_t max) {
    nvs_handle_t handle;
    esp_err_t ret = nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle);
    if (ret != ESP_OK) return ret;

    *count = 0;
    char key[16];
    for (size_t i = 0; i < max; i++) {
        snprintf(key, sizeof(key), "device_%d", i);
        size_t len = sizeof(usb_storage_device_info_t);
        ret = nvs_get_blob(handle, key, &db[*count], &len);
        if (ret == ESP_OK) (*count)++;
        else if (ret == ESP_ERR_NVS_NOT_FOUND) break;
        else {
            nvs_close(handle);
            return ret;
        }
    }
    nvs_close(handle);
    return ESP_OK;
}

static esp_err_t nvs_store_device(uint16_t vid, uint16_t pid, bool change_serial, const char *serial_number) {
    nvs_handle_t handle;
    esp_err_t ret = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (ret != ESP_OK) return ret;

    int index = find_device_index(vid, pid);
    if (index != -1) {
        device_database[index].change_serial = change_serial;
        strncpy(device_database[index].changed_serial, serial_number, MAX_STRING_LENGTH - 1);
        device_database[index].changed_serial[MAX_STRING_LENGTH - 1] = '\0';
    } else if (num_devices < MAX_DEVICES) {
        index = num_devices;
        device_database[index].vid = vid;
        device_database[index].pid = pid;
        device_database[index].change_serial = change_serial;
        strncpy(device_database[index].changed_serial, serial_number, MAX_STRING_LENGTH - 1);
        device_database[index].changed_serial[MAX_STRING_LENGTH - 1] = '\0';
        num_devices++;
    } else {
        ESP_LOGE(TAG, "Device database full");
        nvs_close(handle);
        return ESP_ERR_NO_MEM;
    }

    char key[16];
    snprintf(key, sizeof(key), "device_%d", index);
    ret = nvs_set_blob(handle, key, &device_database[index], sizeof(usb_storage_device_info_t));
    if (ret == ESP_OK) ret = nvs_commit(handle);
    nvs_close(handle);
    return ret;
}

static void nvs_store_task(void *pvParameters) {
    nvs_store_request_t req;
    for (;;) {
        if (xQueueReceive(nvs_queue, &req, portMAX_DELAY)) {
            esp_err_t ret = nvs_store_device(req.vid, req.pid, req.change_serial, req.serial_number);
            if (ret != ESP_OK) {
                ESP_LOGE(TAG, "Failed to store device in NVS: %s", esp_err_to_name(ret));
            }
        }
    }
}

void storage_init(void) {
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "Erasing NVS...");
        nvs_flash_erase();
        nvs_flash_init();
    }

    ret = nvs_load_all_devices(device_database, &num_devices, MAX_DEVICES);
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "Loaded %d devices from NVS", num_devices);
    } else if (ret != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGE(TAG, "Failed to load devices: %s", esp_err_to_name(ret));
    }

    nvs_queue = xQueueCreate(10, sizeof(nvs_store_request_t));
    if (nvs_queue == NULL) {
        ESP_LOGE(TAG, "Failed to create NVS queue");
        return;
    }
    xTaskCreate(nvs_store_task, "nvs_store_task", 4096, NULL, 2, NULL);
}

esp_err_t nvs_store_device_async(uint16_t vid, uint16_t pid, bool change_serial, const char *serial_number) {
    nvs_store_request_t req = { .vid = vid, .pid = pid, .change_serial = change_serial };
    strncpy(req.serial_number, serial_number, MAX_STRING_LENGTH - 1);
    req.serial_number[MAX_STRING_LENGTH - 1] = '\0';
    if (xQueueSend(nvs_queue, &req, pdMS_TO_TICKS(100)) != pdTRUE) {
        ESP_LOGE(TAG, "NVS queue full for VID:0x%04X PID:0x%04X", vid, pid);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}


// Expose find_device_index
int find_device_index(uint16_t vid, uint16_t pid) {
    for (size_t i = 0; i < num_devices; i++) {
        if (device_database[i].vid == vid && device_database[i].pid == pid) {
            return i;
        }
    }
    return -1;
}

// Getter for device info
esp_err_t get_device_info(uint16_t vid, uint16_t pid, usb_storage_device_info_t *info) {
    int index = find_device_index(vid, pid);
    if (index == -1) {
        return ESP_ERR_NOT_FOUND;
    }
    *info = device_database[index];
    return ESP_OK;
}