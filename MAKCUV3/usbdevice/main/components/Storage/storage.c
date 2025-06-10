// storage.c

#include "storage.h"
#include "esp_err.h"    // For esp_err_t and related error codes
#include "esp_log.h"    // Include ESP-IDF logging library
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <inttypes.h>   // For PRI macros
#include <string.h>     // For memcpy
#include <stdio.h>      // For snprintf
#include <stdlib.h>     // For malloc and free

static const char *TAG = "storage";
#define CONFIG_NAMESPACE        "config"
#define CONFIG_KEY_BAUD_RATE    "baud_rate"
#define DEFAULT_BAUD_RATE       115200

int32_t UART_0_SPEED = 115200;
extern bool is_115k;

// Removed: global_log_level and all log_level related functions


/**
 * @brief Initializes the Non-Volatile Storage (NVS), sets default values if necessary,
 *        and ensures NVS is properly formatted.
 */
void storage_init(void) {
    // Initialize NVS with retry mechanism
    int attempts = 0;
    const int max_attempts = 3;
    esp_err_t ret;

    while (attempts < max_attempts) {
        ret = nvs_flash_init();
        if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
            // NVS partition was truncated or new version found, erase and re-initialize
            ESP_LOGW(TAG, "NVS partition truncated or new version found. Erasing NVS.");
            ret = nvs_flash_erase();
            if (ret != ESP_OK) {
                ESP_LOGE(TAG, "Failed to erase NVS: %s", esp_err_to_name(ret));
                attempts++;
                vTaskDelay(pdMS_TO_TICKS(100)); // Delay before retrying
                continue;
            }
            ret = nvs_flash_init();
            if (ret != ESP_OK) {
                ESP_LOGE(TAG, "Failed to initialize NVS after erase: %s", esp_err_to_name(ret));
                attempts++;
                vTaskDelay(pdMS_TO_TICKS(100)); // Delay before retrying
                continue;
            }
        } else if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Failed to initialize NVS: %s", esp_err_to_name(ret));
            attempts++;
            vTaskDelay(pdMS_TO_TICKS(100)); // Delay before retrying
            continue;
        }

        // Successful initialization
        ESP_LOGI(TAG, "NVS initialized successfully.");
        break;
    }

    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize NVS after %d attempts. Aborting storage initialization.", max_attempts);
        return;
    }

    // Open NVS in READWRITE mode to allow writing defaults if necessary
    nvs_handle_t nvs_handle;
    ret = nvs_open(CONFIG_NAMESPACE, NVS_READWRITE, &nvs_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to open NVS namespace '%s' for read/write: %s", CONFIG_NAMESPACE, esp_err_to_name(ret));
        nvs_flash_deinit(); // Optional: Deinitialize NVS if opening fails
        return;
    }

    // Removed: log level initialization

    // -----------------------------
    // Commit Changes if Necessary
    // -----------------------------
    // (This flag and commit are left in place if you add new default values in the future.)
    bool need_commit = false;
    if (need_commit) {
        ret = nvs_commit(nvs_handle);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Failed to commit changes to NVS: %s", esp_err_to_name(ret));
        } else {
            ESP_LOGI(TAG, "Committed default values to NVS successfully.");
        }
    }

    // -----------------------------
    // Close NVS Handle
    // -----------------------------
    nvs_close(nvs_handle);
    ESP_LOGI(TAG, "Closed NVS handle after initialization.");

    // Determine UART speed based on stored value.
    int32_t stored_baud = 0;
    esp_err_t baud_err = nvs_get_baud_rate(&stored_baud);
    if (baud_err != ESP_OK) {
        ESP_LOGW(TAG, "Could not load stored baud rate, defaulting to %d", DEFAULT_BAUD_RATE);
        stored_baud = DEFAULT_BAUD_RATE;
    }

    UART_0_SPEED = stored_baud;
    ESP_LOGI(TAG, "UART speed loaded from NVS: %" PRId32 ".", stored_baud);

    is_115k = (UART_0_SPEED == 115200);
}


/**
 * @brief Erases all keys in a specified namespace.
 *
 * @param namespace The NVS namespace to erase.
 * @return esp_err_t ESP_OK on success, or the corresponding error code on failure.
 */
esp_err_t erase_namespace(const char *namespace) {
    if (namespace == NULL) {
        ESP_LOGE(TAG, "Namespace cannot be NULL.");
        return ESP_ERR_INVALID_ARG;
    }

    nvs_handle_t nvs_handle;
    esp_err_t err = nvs_open(namespace, NVS_READWRITE, &nvs_handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "Namespace '%s' does not exist. Nothing to erase.", namespace);
        return ESP_OK; // Treat as success
    } else if (err != ESP_OK) {
        ESP_LOGE(TAG, "Error opening NVS namespace '%s' to erase: %s", namespace, esp_err_to_name(err));
        return err;
    }

    // Erase all keys in the namespace
    err = nvs_erase_all(nvs_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to erase namespace '%s': %s", namespace, esp_err_to_name(err));
    } else {
        ESP_LOGI(TAG, "Successfully erased namespace '%s'.", namespace);

        // Commit the erase
        err = nvs_commit(nvs_handle);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to commit erase for namespace '%s': %s", namespace, esp_err_to_name(err));
        } else {
            ESP_LOGI(TAG, "Committed erase for namespace '%s' successfully.", namespace);
        }
    }

    nvs_close(nvs_handle);
    return err;
}

/**
 * @brief Erases a specific key in a namespace.
 *
 * @param namespace The NVS namespace.
 * @param key The key to erase.
 * @return esp_err_t ESP_OK on success, or the corresponding error code on failure.
 */
esp_err_t erase_key(const char *namespace, const char *key) {
    if (namespace == NULL || key == NULL) {
        ESP_LOGE(TAG, "Namespace and key cannot be NULL.");
        return ESP_ERR_INVALID_ARG;
    }

    nvs_handle_t nvs_handle;
    esp_err_t err = nvs_open(namespace, NVS_READWRITE, &nvs_handle);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "Namespace '%s' does not exist. Cannot erase key '%s'.", namespace, key);
        return ESP_ERR_NVS_NOT_FOUND;
    } else if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to open NVS namespace '%s' to erase key '%s': %s", namespace, key, esp_err_to_name(err));
        return err;
    }

    err = nvs_erase_key(nvs_handle, key);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "Key '%s' does not exist in namespace '%s'.", key, namespace);
    } else if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to erase key '%s' in namespace '%s': %s", key, namespace, esp_err_to_name(err));
    } else {
        ESP_LOGI(TAG, "Successfully erased key '%s' in namespace '%s'.", key, namespace);

        // Commit the erase
        err = nvs_commit(nvs_handle);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to commit erase for key '%s' in namespace '%s': %s", key, namespace, esp_err_to_name(err));
        } else {
            ESP_LOGI(TAG, "Committed erase for key '%s' in namespace '%s' successfully.", key, namespace);
        }
    }

    nvs_close(nvs_handle);
    return err;
}

/**
 * @brief Sets the baud rate in NVS and applies it to Serial0.
 *
 * @param data Pointer to a uint8_t array containing the baud rate as a uint32_t.
 * @return esp_err_t ESP_OK on success, or the corresponding error code on failure.
 */
esp_err_t nvs_set_baud_rate(const uint8_t *data) {
    if (data == NULL) {
        ESP_LOGE(TAG, "Data pointer is NULL.");
        return ESP_ERR_INVALID_ARG;
    }

    int32_t baud_rate = 0;
    memcpy(&baud_rate, data, sizeof(int32_t));
    ESP_LOGI(TAG, "nvs_set_baud_rate called with baud_rate: %" PRId32, baud_rate);

    if (baud_rate < 115200) {
        ESP_LOGW(TAG, "Baud rate %" PRId32 " is below minimum. Clamping to 115200.", baud_rate);
        baud_rate = 115200;
    } else if (baud_rate > 4000000) {
        ESP_LOGW(TAG, "Baud rate %" PRId32 " is above maximum. Clamping to 4000000.", baud_rate);
        baud_rate = 4000000;
    }
    ESP_LOGD(TAG, "Final baud_rate after clamping: %" PRId32, baud_rate);

    // Update the flag so that is_115k correctly reflects the new baud rate
    is_115k = (baud_rate == 115200);
    ESP_LOGI(TAG, "is_115k set to: %s", is_115k ? "true (115200)" : "false (4 Mbps)");

    nvs_handle_t nvs_handle;
    esp_err_t ret = nvs_open(CONFIG_NAMESPACE, NVS_READWRITE, &nvs_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to open NVS namespace '%s': %s", CONFIG_NAMESPACE, esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGI(TAG, "Writing baud rate %" PRId32 " to NVS.", baud_rate);
    ret = nvs_set_i32(nvs_handle, CONFIG_KEY_BAUD_RATE, baud_rate);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to set baud rate in NVS: %s", esp_err_to_name(ret));
        nvs_close(nvs_handle);
        return ret;
    }
    ESP_LOGI(TAG, "Committing baud rate to NVS.");
    ret = nvs_commit(nvs_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to commit baud rate to NVS: %s", esp_err_to_name(ret));
        nvs_close(nvs_handle);
        return ret;
    }
    
    // Verify by reading back
    int32_t read_back_baud = 0;
    ret = nvs_get_i32(nvs_handle, CONFIG_KEY_BAUD_RATE, &read_back_baud);
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "Verified baud rate in NVS: %" PRId32, read_back_baud);
        if (read_back_baud != baud_rate) {
            ESP_LOGE(TAG, "Mismatch in baud rate! Expected: %" PRId32 ", Read: %" PRId32, baud_rate, read_back_baud);
            nvs_close(nvs_handle);
            return ESP_ERR_INVALID_STATE;
        }
    } else {
        ESP_LOGE(TAG, "Failed to read back baud rate: %s", esp_err_to_name(ret));
        nvs_close(nvs_handle);
        return ret;
    }
    
    nvs_close(nvs_handle);
    ESP_LOGI(TAG, "Baud rate %" PRId32 " set and verified in NVS.", baud_rate);

    // Apply the baud rate change by calling our centralized function.
    Change_Serial0(baud_rate);
    ESP_LOGI(TAG, "Applied baud rate change to Serial0.");
    
    return ESP_OK;
}

/**
 * @brief Retrieves the baud rate from NVS.
 *
 * @param baud_rate Pointer to store the retrieved baud rate.
 * @return esp_err_t ESP_OK on success, or the corresponding error code on failure.
 */
esp_err_t nvs_get_baud_rate(int32_t *baud_rate) {
    if (baud_rate == NULL) {
        ESP_LOGE(TAG, "Baud rate pointer is NULL.");
        return ESP_ERR_INVALID_ARG;
    }

    nvs_handle_t nvs_handle;
    esp_err_t err = nvs_open(CONFIG_NAMESPACE, NVS_READONLY, &nvs_handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Failed to open NVS namespace '%s': %s", CONFIG_NAMESPACE, esp_err_to_name(err));
        return err;
    }

    err = nvs_get_i32(nvs_handle, CONFIG_KEY_BAUD_RATE, baud_rate);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "Baud rate key '%s' not found in namespace '%s'.", CONFIG_KEY_BAUD_RATE, CONFIG_NAMESPACE);
    } else if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to retrieve baud rate from NVS: %s.", esp_err_to_name(err));
    } else {
        ESP_LOGI(TAG, "Baud rate retrieved from NVS: %" PRId32 ".", *baud_rate);
    }

    nvs_close(nvs_handle);
    return err;
}
