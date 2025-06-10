#include "uart_protocol.h"
#include "storage.h"
#include "esp_log.h"
#include <string.h>
#include <ctype.h>
#include "nvs_flash.h"

//#define DEBUG

#ifdef DEBUG
const char *COMMAND_TAG = "uart_events";
#endif

bool hid_ready = false;
volatile bool usb_setup_ready = false;
uint8_t serial_number_index = 0;
uint8_t manufacturer_index = 0;
uint8_t product_index = 0;
usb_device_info_t g_usb_device_info = {0};

static struct {
    uint8_t endpoint_addr[MAX_ENDPOINTS];
    uint8_t count;
} modified_endpoints = {{0}, 0};

// Function prototypes
static void process_set_serial(struct uart_protocol_request *request, struct uart_protocol_response *response);
static void process_reset_serial(struct uart_protocol_response *response);

// Initialize NVS
void initialize_nvs(void) {
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        #ifdef DEBUG
        ESP_LOGW(COMMAND_TAG, "NVS partition needs to be erased");
        #endif
        ret = nvs_flash_erase();
        if (ret == ESP_OK) {
            ret = nvs_flash_init();
        }
    }
    if (ret != ESP_OK) {
        #ifdef DEBUG
        ESP_LOGE(COMMAND_TAG, "NVS initialization failed: %s", esp_err_to_name(ret));
        #endif
    }
}

// Extract string from descriptor
void extract_string_from_descriptor(uint8_t *data, uint16_t len, char *dest, size_t dest_len) {
    if (len < 2 || data[1] != 0x03) return;
    uint8_t str_len = (data[0] - 2) / 2;
    if (str_len > dest_len - 1) str_len = dest_len - 1;
    for (uint8_t i = 0; i < str_len; i++) {
        dest[i] = data[2 + i * 2];
    }
    dest[str_len] = '\0';
}

// Validate set serial request
bool validate_set_serial_request(struct uart_protocol_request *request, struct uart_protocol_response *response) {
    if (request->len > 20) {
#ifdef DEBUG
        ESP_LOGE(COMMAND_TAG, "Serial number too long: %d (max 20)", request->len);
#endif
        response->len = 1;
        response->data[0] = 0xff;
        return false;
    }

    if (!g_usb_device_info.vid_pid_parsed) {
#ifdef DEBUG
        ESP_LOGE(COMMAND_TAG, "Cannot set serial: No device connected");
#endif
        response->len = 1;
        response->data[0] = 0xff;
        return false;
    }

    if (serial_number_index == 0) {
#ifdef DEBUG
        ESP_LOGE(COMMAND_TAG, "Cannot set serial: Device does not support serial number");
#endif
        response->len = 1;
        response->data[0] = 0xff;
        return false;
    }

    return true;
}

// Process setting a new serial number
void process_set_serial(struct uart_protocol_request *request, struct uart_protocol_response *response) {
    char filtered_serial[21];
    size_t filtered_len = 0;
    size_t input_len = request->len > 20 ? 20 : request->len;

    for (size_t i = 0; i < input_len; i++) {
        char ch = request->data[i];
        if (isalnum(ch) || isspace(ch)) {
            if (filtered_len < 20) {
                filtered_serial[filtered_len++] = ch;
            }
        }
    }
    filtered_serial[filtered_len] = '\0';

    if (filtered_len == 0) {
        process_reset_serial(response);
        return;
    }

    bool prev_change_serial = g_usb_device_info.change_serial;
    char prev_changed_serial[21];
    strncpy(prev_changed_serial, g_usb_device_info.changed_serial, 21);

    g_usb_device_info.change_serial = true;
    strncpy(g_usb_device_info.changed_serial, filtered_serial, 21);
    g_usb_device_info.changed_serial[20] = '\0';
#ifdef DEBUG
    ESP_LOGI(COMMAND_TAG, "Set new serial (filtered): %s", filtered_serial);
#endif

    esp_err_t ret = nvs_store_device_async(g_usb_device_info.vid, g_usb_device_info.pid,
                                           g_usb_device_info.change_serial,
                                           g_usb_device_info.changed_serial);
    if (ret != ESP_OK) {
        g_usb_device_info.change_serial = prev_change_serial;
        strncpy(g_usb_device_info.changed_serial, prev_changed_serial, 21);
        response->len = 1;
        response->data[0] = 0xff;
    } else {
        response->len = 1;
        response->data[0] = 0x00;
    }
    g_usb_device_info.serial_parsed = false;
}

// Process resetting the serial number
static void process_reset_serial(struct uart_protocol_response *response) {
    g_usb_device_info.change_serial = false;
    g_usb_device_info.changed_serial[0] = '\0';
#ifdef DEBUG
    ESP_LOGI(COMMAND_TAG, "Reset serial to default");
#endif

    esp_err_t ret = nvs_store_device_async(g_usb_device_info.vid, g_usb_device_info.pid,
                                           g_usb_device_info.change_serial,
                                           g_usb_device_info.changed_serial);
    response->len = 1;
    response->data[0] = (ret == ESP_OK) ? 0x00 : 0xff;
    g_usb_device_info.serial_parsed = false;
}

// Handle USB set serial command
void handle_usb_set_serial(struct uart_protocol_request *request, struct uart_protocol_response *response) {
    if (!validate_set_serial_request(request, response)) {
        return;
    }

    if (request->len > 0) {
        process_set_serial(request, response);
    } else {
        process_reset_serial(response);
    }
}

// Handle USB get serial command
void handle_usb_get_serial(struct uart_protocol_response *response) {
    if (!g_usb_device_info.vid_pid_parsed || serial_number_index == 0) {
        response->len = 1;
        response->data[0] = 0xff;
#ifdef DEBUG
        ESP_LOGE(COMMAND_TAG, "Cannot get serial: No device connected or serial number not supported");
#endif
        return;
    }

    const char *serial_to_return = NULL;
    uint8_t indicator = 0xff;

    if (g_usb_device_info.change_serial && g_usb_device_info.changed_serial[0] != '\0') {
        serial_to_return = g_usb_device_info.changed_serial;
        indicator = 0x01;
    } else if (g_usb_device_info.serial_parsed && g_usb_device_info.serial[0] != '\0') {
        serial_to_return = g_usb_device_info.serial;
        indicator = 0x00;
    } else {
        response->len = 1;
        response->data[0] = 0xff;
#ifdef DEBUG
        ESP_LOGE(COMMAND_TAG, "Cannot get serial: Serial number not available");
#endif
        return;
    }

    size_t serial_len = strlen(serial_to_return);
    if (serial_len > 20) serial_len = 20;

    response->len = 1 + serial_len;
    response->data[0] = indicator;
    memcpy(response->data + 1, serial_to_return, serial_len);
#ifdef DEBUG
    ESP_LOGI(COMMAND_TAG, "Returning serial number: %.*s (len=%d, indicator=0x%02x)",
             serial_len, serial_to_return, serial_len, indicator);
#endif
}

// Process control transfer with no data phase
void process_control_transfer_no_data(struct usb_setup_packet *setup, struct uart_protocol_response *response) {
    int ret = usbh_control_transfer(usbh_find_hubport(0, 1, 1), setup, NULL);
    response->len = (ret > 0) ? 0 : 1;
    if (ret <= 0) response->data[0] = 0xff;
#ifdef DEBUG
    ESP_LOGI(COMMAND_TAG, "Control transfer (no data): %s", ret > 0 ? "success" : "failed");
#endif
}

// Process control transfer with OUT direction
void process_control_transfer_out(struct usb_setup_packet *setup, struct uart_protocol_request *request,
                                  struct uart_protocol_response *response) {
    int ret = usbh_control_transfer(usbh_find_hubport(0, 1, 1), setup,
                                    request->data + sizeof(struct usb_setup_packet));
    response->len = (ret == request->len) ? 0 : 1;
    if (ret != request->len) response->data[0] = 0xff;
#ifdef DEBUG
    ESP_LOGI(COMMAND_TAG, "Control transfer (out): %s", ret == request->len ? "success" : "failed");
#endif
}

// Parse device descriptor
void parse_device_descriptor(uint8_t *data, uint16_t len) {
    if (len < 18 || g_usb_device_info.vid_pid_parsed) return;

    g_usb_device_info.vid = (data[9] << 8) | data[8];
    g_usb_device_info.pid = (data[11] << 8) | data[10];
    manufacturer_index = data[14];
    product_index = data[15];
    serial_number_index = data[16];
    g_usb_device_info.vid_pid_parsed = true;
#ifdef DEBUG
    ESP_LOGI(COMMAND_TAG, "Parsed VID: 0x%04X, PID: 0x%04X", g_usb_device_info.vid, g_usb_device_info.pid);
#endif

    usb_storage_device_info_t device_info;
    esp_err_t ret = get_device_info(g_usb_device_info.vid, g_usb_device_info.pid, &device_info);
    if (ret == ESP_OK) {
        g_usb_device_info.change_serial = device_info.change_serial;
        strncpy(g_usb_device_info.changed_serial, device_info.changed_serial, MAX_STRING_LENGTH);
        g_usb_device_info.changed_serial[MAX_STRING_LENGTH - 1] = '\0';
#ifdef DEBUG
        ESP_LOGI(COMMAND_TAG, "Known device found: change_serial=%d, serial=%s",
                 g_usb_device_info.change_serial, g_usb_device_info.changed_serial);
#endif
    } else {
        g_usb_device_info.change_serial = false;
        g_usb_device_info.changed_serial[0] = '\0';
#ifdef DEBUG
        ESP_LOGI(COMMAND_TAG, "New device detected: VID=0x%04X, PID=0x%04X",
                 g_usb_device_info.vid, g_usb_device_info.pid);
#endif
    }
}

// Handle new device storage
void handle_new_device_storage(void) {
    if (find_device_index(g_usb_device_info.vid, g_usb_device_info.pid) == -1) {
        esp_err_t ret = nvs_store_device_async(g_usb_device_info.vid, g_usb_device_info.pid,
                                               false, g_usb_device_info.serial);
        if (ret == ESP_OK) {
#ifdef DEBUG
            ESP_LOGI(COMMAND_TAG, "Added new device to NVS: VID=0x%04X, PID=0x%04X, serial=%s",
                     g_usb_device_info.vid, g_usb_device_info.pid, g_usb_device_info.serial);
#endif
        } else {
#ifdef DEBUG
            ESP_LOGE(COMMAND_TAG, "Failed to add new device to NVS: %s", esp_err_to_name(ret));
#endif
        }
    }
}

// Parse string descriptors
void parse_string_descriptor(struct usb_setup_packet *setup, uint8_t *data, uint16_t *len) {
    uint8_t string_index = setup->wValue & 0xFF;
    if (string_index == manufacturer_index && !g_usb_device_info.make_parsed) {
        extract_string_from_descriptor(data, *len, g_usb_device_info.make, MAX_STRING_LENGTH);
        g_usb_device_info.make_parsed = true;
#ifdef DEBUG
        ESP_LOGI(COMMAND_TAG, "Manufacturer: %s", g_usb_device_info.make);
#endif
    } else if (string_index == product_index && !g_usb_device_info.model_parsed) {
        extract_string_from_descriptor(data, *len, g_usb_device_info.model, MAX_STRING_LENGTH);
        g_usb_device_info.model_parsed = true;
#ifdef DEBUG
        ESP_LOGI(COMMAND_TAG, "Product: %s", g_usb_device_info.model);
#endif
    } else if (string_index == serial_number_index && serial_number_index != 0 && !g_usb_device_info.serial_parsed) {
        extract_string_from_descriptor(data, *len, g_usb_device_info.serial, MAX_STRING_LENGTH);
#ifdef DEBUG
        ESP_LOGI(COMMAND_TAG, "Original Serial Number: %s", g_usb_device_info.serial);
#endif
        handle_new_device_storage();
        g_usb_device_info.serial_parsed = true;
    }
}

// Modify configuration descriptor
void modify_configuration_descriptor(uint8_t *data, uint16_t *len) {
    if (set_binterval_in_response(data, len, 1)) {
#ifdef DEBUG
        ESP_LOGI(COMMAND_TAG, "Modified bInterval in configuration descriptor");
#endif
    }
}

// Modify serial number
void modify_serial_number(struct usb_setup_packet *setup, uint8_t *data, uint16_t *len) {
    if ((setup->wValue & 0xFF) == serial_number_index && g_usb_device_info.change_serial &&
        g_usb_device_info.changed_serial[0] != '\0') {
        if (set_string_in_response(data, len, g_usb_device_info.changed_serial)) {
#ifdef DEBUG
            ESP_LOGI(COMMAND_TAG, "Modified Serial Number: %s", g_usb_device_info.changed_serial);
#endif
        }
    }
}

// Process control transfer with IN direction
void process_control_transfer_in(struct usb_setup_packet *setup, struct uart_protocol_response *response) {
    int ret = usbh_control_transfer(usbh_find_hubport(0, 1, 1), setup, response->data);
    if (ret < 8) {
        response->len = 1;
        response->data[0] = 0xff;
#ifdef DEBUG
        ESP_LOGE(COMMAND_TAG, "Control transfer (in) failed: ret=%d", ret);
#endif
        return;
    }

    response->len = ret - 8;
    if (setup->bRequest == 0x06) {
        if ((setup->wValue >> 8) == 0x01) {
            parse_device_descriptor(response->data, response->len);
        } else if ((setup->wValue >> 8) == 0x02) {
            modify_configuration_descriptor(response->data, &response->len);
        } else if ((setup->wValue >> 8) == 0x03) {
            parse_string_descriptor(setup, response->data, &response->len);
            modify_serial_number(setup, response->data, &response->len);
        }
    }
}

// Handle USB connect command
void handle_usb_connect(struct uart_protocol_response *response) {
    bool found = usbh_find_hubport(0, 1, 1);
    response->len = 1;
    response->data[0] = found ? 0x00 : 0xff;
#ifdef DEBUG
    ESP_LOGI(COMMAND_TAG, "USB connect check: %s", found ? "connected" : "disconnected");
#endif
}

// Handle USB setup command
void handle_usb_setup(struct uart_protocol_request *request, struct uart_protocol_response *response) {
    struct usb_setup_packet *setup = (struct usb_setup_packet *)request->data;
    if (!usb_setup_ready) {
        response->len = 1;
        response->data[0] = 0xff;
#ifdef DEBUG
        ESP_LOGE(COMMAND_TAG, "USB setup failed: device not ready");
#endif
        return;
    }

    if (setup->wLength == 0) {
        process_control_transfer_no_data(setup, response);
    } else if ((setup->bmRequestType & USB_REQUEST_DIR_MASK) == USB_REQUEST_DIR_OUT) {
        process_control_transfer_out(setup, request, response);
    } else {
        process_control_transfer_in(setup, response);
    }
}

// Handle HID ready command
void handle_hid_ready(struct uart_protocol_response *response) {
    hid_ready = true;
    response->len = 1;
    response->data[0] = 0x00;
#ifdef DEBUG
    ESP_LOGI(COMMAND_TAG, "HID ready set");
#endif
}

// Handle default command
void handle_default(struct uart_protocol_response *response) {
    response->len = 1;
    response->data[0] = 0xff;
#ifdef DEBUG
    ESP_LOGI(COMMAND_TAG, "Unknown command received");
#endif
}

// Reset modified endpoints
void reset_modified_endpoints(void) {
    memset(modified_endpoints.endpoint_addr, 0, sizeof(modified_endpoints.endpoint_addr));
    modified_endpoints.count = 0;
#ifdef DEBUG
    ESP_LOGI(COMMAND_TAG, "Reset modified_endpoints state");
#endif
}

// Add modified endpoint
bool add_modified_endpoint(uint8_t endpoint_addr) {
    for (uint8_t i = 0; i < modified_endpoints.count; i++) {
        if (modified_endpoints.endpoint_addr[i] == endpoint_addr) return false;
    }
    if (modified_endpoints.count < MAX_ENDPOINTS) {
        modified_endpoints.endpoint_addr[modified_endpoints.count++] = endpoint_addr;
#ifdef DEBUG
        ESP_LOGI(COMMAND_TAG, "Added endpoint 0x%02x, count=%d", endpoint_addr, modified_endpoints.count);
#endif
        return true;
    }
    return false;
}

// Reset USB device info
void reset_usb_device_info(void) {
    memset(&g_usb_device_info, 0, sizeof(g_usb_device_info));
    g_usb_device_info.vid_pid_parsed = false;
    g_usb_device_info.make_parsed = false;
    g_usb_device_info.model_parsed = false;
    g_usb_device_info.serial_parsed = false;
#ifdef DEBUG
    ESP_LOGI(COMMAND_TAG, "USB device info reset");
#endif
}

// USB setup monitor task
void usb_setup_monitor_task(void *pvParameters) {
    for (;;) {
        usb_setup_ready = usbh_find_hubport(0, 1, 1) != NULL;
        if (!usb_setup_ready) {
#ifdef DEBUG
            ESP_LOGI(COMMAND_TAG, "USB device disconnected");
#endif
            hid_ready = false;
            reset_modified_endpoints();
            serial_number_index = 0;
            manufacturer_index = 0;
            product_index = 0;
            reset_usb_device_info();
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

// Set bInterval in response
bool set_binterval_in_response(uint8_t *data, uint16_t *len, uint8_t new_binterval) {
    bool modified = false;
    if (*len < 2 || data[1] != 0x02) return false;

    int pos = 0;
    while (pos < *len) {
        if (pos + 1 >= *len) break;
        uint8_t desc_len = data[pos];
        uint8_t desc_type = data[pos + 1];
        if (pos + desc_len > *len || desc_len < 2) {
            pos += 1;
            continue;
        }
        if (desc_type == 0x05 && desc_len >= 7) {
            uint8_t old_bInterval = data[pos + 6];
            uint8_t bmAttributes = data[pos + 3];
            uint8_t endpoint_addr = data[pos + 2];
            if ((bmAttributes & 0x03) == 0x03 && old_bInterval == 10) {
                if (add_modified_endpoint(endpoint_addr)) {
                    data[pos + 6] = new_binterval;
                    modified = true;
                }
            }
        }
        pos += desc_len;
    }
    return modified;
}

// Set string in response
bool set_string_in_response(uint8_t *data, uint16_t *len, const char *new_string) {
    if (*len < 2 || data[1] != 0x03) return false;

    int str_len = strlen(new_string);
    if (str_len > 20) str_len = 20;
    int new_desc_len = 2 + (str_len * 2);
    if (new_desc_len > 255) return false;
    if (new_desc_len > *len) {
        str_len = (*len - 2) / 2;
        new_desc_len = 2 + (str_len * 2);
    }

    data[0] = new_desc_len;
    for (int i = 0; i < str_len; i++) {
        data[2 + (i * 2)] = new_string[i];
        data[2 + (i * 2) + 1] = 0x00;
    }
    *len = new_desc_len;
    return true;
}