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
#define CONFIG_KEY_LOG_LEVEL    "log_level"
#define DEFAULT_BAUD_RATE       115200
#define DEFAULT_LOG_LEVEL       NONE 

int32_t UART_0_SPEED = 115200;
extern bool is_115k;

extern int global_log_level;

/**
 * @brief Initializes the default log level in NVS if it does not exist.
 *
 * @param nvs_handle The NVS handle to use for operations.
 * @return esp_err_t ESP_OK on success, or the corresponding error code on failure.
 */
static esp_err_t default_log_level_init(nvs_handle_t nvs_handle) {
    esp_err_t ret;
    uint32_t log_level_value = 0;

    // Attempt to get the log level
    ret = nvs_get_u32(nvs_handle, CONFIG_KEY_LOG_LEVEL, &log_level_value);
    if (ret == ESP_ERR_NVS_NOT_FOUND) {
        // Key not found; set to default
        ESP_LOGW(TAG, "Log level key '%s' not found. Setting to default: %d.", CONFIG_KEY_LOG_LEVEL, DEFAULT_LOG_LEVEL);
        log_level_value = DEFAULT_LOG_LEVEL;

        // Write default log level to NVS
        ret = nvs_set_u32(nvs_handle, CONFIG_KEY_LOG_LEVEL, log_level_value);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Failed to set default log level: %s", esp_err_to_name(ret));
            return ret;
        }

        // Commit the change
        ret = nvs_commit(nvs_handle);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Failed to commit default log level to NVS: %s", esp_err_to_name(ret));
            return ret;
        }

        ESP_LOGI(TAG, "Default log level (%" PRIu32 ") written to NVS.", log_level_value);

        // Read back to verify
        uint32_t read_back_log_level = 0;
        ret = nvs_get_u32(nvs_handle, CONFIG_KEY_LOG_LEVEL, &read_back_log_level);
        if (ret == ESP_OK) {
            ESP_LOGI(TAG, "Verified default log level in NVS: %" PRIu32 ".", read_back_log_level);
            if (read_back_log_level != log_level_value) {
                ESP_LOGE(TAG, "Mismatch in default log level! Expected: %" PRIu32 ", Read: %" PRIu32, log_level_value, read_back_log_level);
                return ESP_ERR_INVALID_STATE;
            }
        } else {
            ESP_LOGE(TAG, "Failed to read back default log level: %s", esp_err_to_name(ret));
            return ret;
        }
    } else if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to retrieve log level from NVS: %s", esp_err_to_name(ret));
        return ret;
    }
    
    global_log_level = log_level_value;
    ESP_LOGI(TAG, "Log level set to: %" PRIu32 ".", log_level_value);
    return ESP_OK;
}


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

    bool need_commit = false;

    // -----------------------------
    // Initialize Default Log Level in NVS
    // -----------------------------
    ret = default_log_level_init(nvs_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to initialize default log level: %s", esp_err_to_name(ret));
        nvs_close(nvs_handle);
        return;
    }

    // -----------------------------
    // Commit Changes if Necessary
    // -----------------------------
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

    // Log stored values
    ESP_LOGI(TAG, "Stored Log Level: %d.", global_log_level); // Changed to global_log_level

    if (global_log_level != 0)
    {
        UART_0_SPEED = 4000000;
        printf("UART speed set to 4 Mbps");
    }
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



// no longer used!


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

    // Safely copy data using memcpy
    int32_t baud_rate = 0;
    memcpy(&baud_rate, data, sizeof(int32_t));
    ESP_LOGI(TAG, "nvs_set_baud_rate called with baud_rate: %" PRId32, baud_rate);

    // Validate and constrain the baud rate
    if (baud_rate < 115200) {
        ESP_LOGW(TAG, "Baud rate %" PRId32 " is below minimum. Clamping to 115200.", baud_rate);
        baud_rate = 115200;
    } else if (baud_rate > 4000000) {
        ESP_LOGW(TAG, "Baud rate %" PRId32 " is above maximum. Clamping to 4000000.", baud_rate);
        baud_rate = 4000000;
    }
    ESP_LOGD(TAG, "Final baud_rate after clamping: %" PRId32, baud_rate);

    // Update the is_115k flag based on the baud rate
    is_115k = (baud_rate == 115200);
    ESP_LOGI(TAG, "is_115k set to: %s", is_115k ? "true (115200)" : "false (4 Mbps)");

    // Open NVS and save the baud rate
    nvs_handle_t nvs_handle;
    esp_err_t ret = nvs_open(CONFIG_NAMESPACE, NVS_READWRITE, &nvs_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to open NVS namespace '%s': %s", CONFIG_NAMESPACE, esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGI(TAG, "Writing baud rate %" PRId32 " to NVS.", baud_rate);
    ret = nvs_set_i32(nvs_handle, CONFIG_KEY_BAUD_RATE, baud_rate);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to set key '%s' in namespace '%s': %s", CONFIG_KEY_BAUD_RATE, CONFIG_NAMESPACE, esp_err_to_name(ret));
        nvs_close(nvs_handle);
        return ret;
    }

    // Commit the changes to NVS
    ESP_LOGI(TAG, "Committing baud rate to NVS.");
    ret = nvs_commit(nvs_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to commit changes to namespace '%s': %s", CONFIG_NAMESPACE, esp_err_to_name(ret));
        nvs_close(nvs_handle);
        return ret;
    }

    // Read back the baud rate to verify
    int32_t read_back_baud = 0;
    ret = nvs_get_i32(nvs_handle, CONFIG_KEY_BAUD_RATE, &read_back_baud);
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "Verified baud rate in NVS: %" PRId32 ".", read_back_baud);
        if (read_back_baud != baud_rate) {
            ESP_LOGE(TAG, "Mismatch in baud rate! Expected: %" PRId32 ", Read: %" PRId32, baud_rate, read_back_baud);
            nvs_close(nvs_handle);
            return ESP_ERR_INVALID_STATE;
        }
    } else {
        ESP_LOGE(TAG, "Failed to read back baud rate after setting: %s", esp_err_to_name(ret));
        nvs_close(nvs_handle);
        return ret;
    }

    // Close NVS handle
    nvs_close(nvs_handle);
    ESP_LOGI(TAG, "Baud rate %" PRId32 " set and verified in NVS successfully.", baud_rate);

    // Apply the baud rate change to Serial0
    Change_Serial0(baud_rate); // Assuming this function applies the baud rate change
    ESP_LOGI(TAG, "Applied baud rate change to Serial0.");

    return ESP_OK;
}



esp_err_t nvs_set_log_level(const uint8_t *log_level) {
    if (log_level == NULL) {
        ESP_LOGE(TAG, "Log level pointer is NULL.");
        return ESP_ERR_INVALID_ARG;
    }



    // Log the incoming payload
    ESP_LOGI(TAG, "nvs_set_log_level called with payload: %u", log_level[0]);

    // Get the log level from the first byte
    LogLevel log_level_value = (LogLevel)log_level[0];
    ESP_LOGD(TAG, "Initial log_level_value: %d", log_level_value);

    // Ensure log_level_value is within the valid range (from NONE to RAW)
    if (log_level_value < NONE || log_level_value > RAW) {
        ESP_LOGW(TAG, "Log level %d is out of range. Clamping to RAW (%d).", log_level_value, RAW);
        log_level_value = RAW;  // Clamping to RAW as the default maximum
        ESP_LOGD(TAG, "Clamped log_level_value: %d", log_level_value);
    }

    // Open NVS and save the log level
    nvs_handle_t nvs_handle;
    esp_err_t ret = nvs_open(CONFIG_NAMESPACE, NVS_READWRITE, &nvs_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to open NVS namespace '%s': %s", CONFIG_NAMESPACE, esp_err_to_name(ret));
        return ret;
    }

    ESP_LOGI(TAG, "Writing log level %d to NVS.", log_level_value);
    ret = nvs_set_u32(nvs_handle, CONFIG_KEY_LOG_LEVEL, (uint32_t)log_level_value);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to set key '%s' in namespace '%s': %s", CONFIG_KEY_LOG_LEVEL, CONFIG_NAMESPACE, esp_err_to_name(ret));
        nvs_close(nvs_handle);
        return ret;
    }

    // Commit the changes to NVS
    ESP_LOGI(TAG, "Committing log level to NVS.");
    ret = nvs_commit(nvs_handle);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to commit changes to namespace '%s': %s", CONFIG_NAMESPACE, esp_err_to_name(ret));
        nvs_close(nvs_handle);
        return ret;
    }

    // Read back the log level to verify
    uint32_t read_back_log_level = 0;
    ret = nvs_get_u32(nvs_handle, CONFIG_KEY_LOG_LEVEL, &read_back_log_level);
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "Verified log level in NVS: %" PRIu32 ".", read_back_log_level);
        if (read_back_log_level != (uint32_t)log_level_value) {
            ESP_LOGE(TAG, "Mismatch in log level! Expected: %" PRIu32 ", Read: %" PRIu32, (uint32_t)log_level_value, read_back_log_level);
            nvs_close(nvs_handle);
            return ESP_ERR_INVALID_STATE;
        }
    } else {
        ESP_LOGE(TAG, "Failed to read back log level after setting: %s", esp_err_to_name(ret));
        nvs_close(nvs_handle);
        return ret;
    }

    // Close NVS handle
    nvs_close(nvs_handle);
    ESP_LOGI(TAG, "Log level %d set and verified in NVS successfully.", log_level_value);


    // Update the logger's current level using set_log_level
    set_log_level(log_level_value); // Call after logging the set
    ESP_LOGI(TAG, "Updated logger's current level to %d.", log_level_value);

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

/**
 * @brief Retrieves the log level from NVS.
 *
 * @param log_level Pointer to store the retrieved log level.
 * @return esp_err_t ESP_OK on success, or the corresponding error code on failure.
 */
esp_err_t nvs_get_log_level(uint8_t *log_level) {
    if (log_level == NULL) {
        ESP_LOGE(TAG, "Log level pointer is NULL.");
        return ESP_ERR_INVALID_ARG;
    }

    nvs_handle_t nvs_handle;
    esp_err_t err = nvs_open(CONFIG_NAMESPACE, NVS_READONLY, &nvs_handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Failed to open NVS namespace '%s': %s", CONFIG_NAMESPACE, esp_err_to_name(err));
        return err;
    }

    uint32_t log_level_value = 0;
    err = nvs_get_u32(nvs_handle, CONFIG_KEY_LOG_LEVEL, &log_level_value);
    if (err == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "Log level key '%s' not found in namespace '%s'.", CONFIG_KEY_LOG_LEVEL, CONFIG_NAMESPACE);
    } else if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to retrieve log level from NVS: %s.", esp_err_to_name(err));
    } else {
        *log_level = (uint8_t)(log_level_value & 0xFF);
        ESP_LOGI(TAG, "Log level retrieved from NVS: %" PRIu8 ".", *log_level);
    }

    nvs_close(nvs_handle);
    return err;
}
