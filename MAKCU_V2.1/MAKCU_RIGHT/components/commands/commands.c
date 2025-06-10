#include "commands.h"
#include "usb_Host.h"



void handleCommand(const uint8_t *data, uint16_t size) {
    if (size < 1) {
        //ESP_LOGW(TAG, "Data array is too small.");
        return;
    }

    enum Command command = (enum Command)data[0];

    if (last_connected_device_index == -1 || device_ports[last_connected_device_index] == NULL) {
        return;
    }

    struct usbh_hubport *last_connected_hport = (struct usbh_hubport *)device_ports[last_connected_device_index];

switch (command) {
        case READY:
            if (hid_ready) {
                enum Command responseCommand = READY;
                sendMessage1((uint8_t *)&responseCommand, (uint16_t)sizeof(responseCommand));
            }
            break;

        case HOST_FW_VERSION:
            send_device_fw_version();
            break;

        case QUERY_PORTS:
            //printf("Command: QUERY_PORTS");
            break;

        case DEVICE_DESC:
            print_raw_device_descriptor(last_connected_hport);
            break;

        case CONFIG_DESC:
            print_raw_config_descriptor(last_connected_hport);
            break;

        case STRING_0:
            send_langid_string(last_connected_hport);
            break;

        case STRING_1:
            send_manufacturer_string(last_connected_hport);
            break;

        case STRING_2:
            send_product_string(last_connected_hport);
            break;

        case STRING_3:
            send_serialnumber_string(last_connected_hport);
            break;

        case STRING_4:
            send_config_string(last_connected_hport);
            break;

        case STRING_5:
            send_interface_string(last_connected_hport);
            break;

        case STRING_6:
            send_os_string(last_connected_hport);
            break;

        case STRING_CUSTOM1:
            send_custom1_string(last_connected_hport);
            break;

        case STRING_CUSTOM2:
            send_custom2_string(last_connected_hport);
            break;

        case STRING_CUSTOM3:
            send_custom3_string(last_connected_hport);
            break;

        case STRING_CUSTOM4:
            send_custom4_string(last_connected_hport);
            break;

        case STRING_CUSTOM5:
            send_custom5_string(last_connected_hport);
            break;

        case STRING_CUSTOM6:
            send_custom6_string(last_connected_hport);
            break;

        case STRING_CUSTOM7:
            send_custom7_string(last_connected_hport);
            break;

        case STRING_CUSTOM8:
            send_custom8_string(last_connected_hport);
            break;

        case REPORT_DESC:
            print_hid_report_descriptors(last_connected_hport);
            break;

        case OUT:
            // handle_device_out(last_connected_hport);
            break;

        case START:
            device_start = true;
            break;

        case LOG_START:
            reset_Device_mcu();
            break;

        case RESET:
            reset_Device_mcu();
            break;

        case SET_HOST_LOG:
            handle_set_host_log(data, size);
            break;
        default:
            //    ESP_LOGW(TAG, "Unknown command: 0x%02X", command);
            break;
        }
}

void EP0_commands(const uint8_t *data, uint16_t size) {
    if (size < 1) {

        return;
    }
}




void reset_Device_mcu() {
    hid_ready = false;
    uint8_t reset_value = (uint8_t)RESET;
    sendMessage1(&reset_value, (uint16_t)sizeof(reset_value));
    esp_restart();
}

void query_valid_ports() {
    uint8_t valid_ports_array[MAX_DEVICES] = {0};

    for (uint8_t i = 0; i < MAX_DEVICES; i++) {
        if (device_ports[i] != NULL) {
            struct usbh_hubport *hport = (struct usbh_hubport *)device_ports[i];
            valid_ports_array[i] = (hport && hport->connected) ? 1 : 0;
        }
    }

    sendMessage1(valid_ports_array, (uint16_t)sizeof(valid_ports_array));
}


void print_raw_device_descriptor(struct usbh_hubport *hport) {
    if (!hport->connected) {
        log_message(WARNING, __func__, NULL, 0);
        return;
    }

    uint8_t response[sizeof(hport->device_desc) + 1];
    response[0] = (uint8_t)DEVICE_DESC;
    memcpy(&response[1], (uint8_t *)&hport->device_desc, sizeof(hport->device_desc));

    if (logger && logger->current_level >= DEBUG) {
        log_message(DEBUG, __func__, (const uint8_t *)response, sizeof(response));
    }

    sendMessage1(response, sizeof(response));
}




void print_raw_config_descriptor(struct usbh_hubport *hport) {
    if (!hport->connected) {
        log_message(WARNING, __func__, NULL, 0);
        return;
    }

    uint16_t total_length = ((struct usb_configuration_descriptor *)hport->config_desc)->wTotalLength;

    if (total_length > CONFIG_DESC_BUFFER_SIZE - 1) {
        log_message(WARNING, __func__, NULL, 0);
        return;
    }

    static uint8_t response[CONFIG_DESC_BUFFER_SIZE];
    response[0] = (uint8_t)CONFIG_DESC;
    memcpy(response + 1, hport->config_desc, total_length);

    if (logger && logger->current_level >= DEBUG) {
        log_message(DEBUG, __func__, response, total_length + 1);
    }

    sendMessage1(response, total_length + 1);
}


void send_langid_string(struct usbh_hubport *hport) {
    if (!hport->connected) {
        log_message(WARNING, __func__, NULL, 0);
        return;
    }

    uint8_t response[64];
    response[0] = (uint8_t)STRING_0;

    if (hport->langid_str[0] == 0) {
        response[1] = 0x00;

        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, response, 2);
        }

        sendMessage1(response, 2);
        return;
    }

    uint16_t string_length = hport->langid_str[0];
    memcpy(response + 1, hport->langid_str, string_length);

    if (logger && logger->current_level >= DEBUG) {
        log_message(DEBUG, __func__, response, string_length + 1);
    }

    sendMessage1(response, string_length + 1);
}

void send_manufacturer_string(struct usbh_hubport *hport) {
    if (!hport->connected) {
        log_message(WARNING, __func__, NULL, 0);
        return;
    }

    uint8_t response[64];
    response[0] = (uint8_t)STRING_1;

    if (hport->manufacturer_str_size == 0) {
        response[1] = 0x00;

        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, response, 2);
        }

        sendMessage1(response, 2);
        return;
    }

    uint16_t string_length = hport->manufacturer_str_size;
    memcpy(response + 1, hport->manufacturer_str, string_length);

    if (logger && logger->current_level >= DEBUG) {
        log_message(DEBUG, __func__, response, string_length + 1);
    }

    sendMessage1(response, string_length + 1);
}


void send_product_string(struct usbh_hubport *hport) {
    if (!hport->connected) {
        log_message(WARNING, __func__, NULL, 0);
        return;
    }

    uint8_t response[64];
    response[0] = (uint8_t)STRING_2;

    if (hport->product_str_size == 0) {
        response[1] = 0x00;

        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, response, 2);
        }

        sendMessage1(response, 2);
        return;
    }

    uint16_t string_length = hport->product_str_size;
    memcpy(response + 1, hport->product_str, string_length);

    if (logger && logger->current_level >= DEBUG) {
        log_message(DEBUG, __func__, response, string_length + 1);
    }

    sendMessage1(response, string_length + 1);
}


void send_serialnumber_string(struct usbh_hubport *hport) {
    if (!hport->connected) {
        log_message(WARNING, __func__, NULL, 0);
        return;
    }

    uint8_t response[64];
    response[0] = (uint8_t)STRING_3;

    if (hport->serialnumber_str_size == 0) {
        response[1] = 0x00;

        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, response, 2);
        }

        sendMessage1(response, 2);
        return;
    }

    uint16_t string_length = hport->serialnumber_str_size;
    memcpy(response + 1, hport->serialnumber_str, string_length);

    if (logger && logger->current_level >= DEBUG) {
        log_message(DEBUG, __func__, response, string_length + 1);
    }

    sendMessage1(response, string_length + 1);
}


void send_config_string(struct usbh_hubport *hport) {
    if (!hport->connected) {
        log_message(WARNING, __func__, NULL, 0);
        return;
    }

    uint8_t response[64];
    response[0] = (uint8_t)STRING_4;

    if (hport->config_str_size == 0) {
        response[1] = 0x00;

        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, response, 2);
        }

        sendMessage1(response, 2);
        return;
    }

    uint16_t string_length = hport->config_str_size;
    memcpy(response + 1, hport->config_str, string_length);

    if (logger && logger->current_level >= DEBUG) {
        log_message(DEBUG, __func__, response, string_length + 1);
    }

    sendMessage1(response, string_length + 1);
}


void send_interface_string(struct usbh_hubport *hport) {
    if (!hport->connected) {
        log_message(WARNING, __func__, NULL, 0);
        return;
    }

    uint8_t response[64];
    response[0] = (uint8_t)STRING_5;

    if (hport->interface_str_size == 0) {
        response[1] = 0x00;

        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, response, 2);
        }

        sendMessage1(response, 2);
        return;
    }

    uint16_t string_length = hport->interface_str_size;
    memcpy(response + 1, hport->interface_str, string_length);

    if (logger && logger->current_level >= DEBUG) {
        log_message(DEBUG, __func__, response, string_length + 1);
    }

    sendMessage1(response, string_length + 1);
}


void send_os_string(struct usbh_hubport *hport) {
    if (!hport->connected) {
        log_message(WARNING, __func__, NULL, 0);
        return;
    }

    uint8_t response[64];
    response[0] = (uint8_t)STRING_6;

    if (hport->os_str_size == 0) {
        response[1] = 0x00;

        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, response, 2);
        }

        sendMessage1(response, 2);
        return;
    }

    uint16_t string_length = hport->os_str_size;
    memcpy(response + 1, hport->os_str, string_length);

    if (logger && logger->current_level >= DEBUG) {
        log_message(DEBUG, __func__, response, string_length + 1);
    }

    sendMessage1(response, string_length + 1);
}


void send_custom1_string(struct usbh_hubport *hport) {
    if (!hport->connected) {
        log_message(WARNING, __func__, NULL, 0);
        return;
    }

    uint8_t response[64];
    response[0] = (uint8_t)STRING_CUSTOM1;

    if (hport->custom1_str_size == 0) {
        response[1] = 0x00;

        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, response, 2);
        }

        sendMessage1(response, 2);
        return;
    }

    uint16_t string_length = hport->custom1_str_size;
    memcpy(response + 1, hport->custom1_str, string_length);

    if (logger && logger->current_level >= DEBUG) {
        log_message(DEBUG, __func__, response, string_length + 1);
    }

    sendMessage1(response, string_length + 1);
}


void send_custom2_string(struct usbh_hubport *hport) {
    if (!hport->connected) {
        log_message(WARNING, __func__, NULL, 0);
        return;
    }

    uint8_t response[64];
    response[0] = (uint8_t)STRING_CUSTOM2;

    if (hport->custom2_str_size == 0) {
        response[1] = 0x00;

        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, response, 2);
        }

        sendMessage1(response, 2);
        return;
    }

    uint16_t string_length = hport->custom2_str_size;
    memcpy(response + 1, hport->custom2_str, string_length);

    if (logger && logger->current_level >= DEBUG) {
        log_message(DEBUG, __func__, response, string_length + 1);
    }

    sendMessage1(response, string_length + 1);
}


void send_custom3_string(struct usbh_hubport *hport) {
    if (!hport->connected) {
        log_message(WARNING, __func__, NULL, 0);
        return;
    }

    uint8_t response[64];
    response[0] = (uint8_t)STRING_CUSTOM3;

    if (hport->custom3_str_size == 0) {
        response[1] = 0x00;

        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, response, 2);
        }

        sendMessage1(response, 2);
        return;
    }

    uint16_t string_length = hport->custom3_str_size;
    memcpy(response + 1, hport->custom3_str, string_length);

    if (logger && logger->current_level >= DEBUG) {
        log_message(DEBUG, __func__, response, string_length + 1);
    }

    sendMessage1(response, string_length + 1);
}



void send_custom4_string(struct usbh_hubport *hport) {
    if (!hport->connected) {
        log_message(WARNING, __func__, NULL, 0);
        return;
    }

    uint8_t response[64];
    response[0] = (uint8_t)STRING_CUSTOM4;

    if (hport->custom4_str_size == 0) {
        response[1] = 0x00;

        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, response, 2);
        }

        sendMessage1(response, 2);
        return;
    }

    uint16_t string_length = hport->custom4_str_size;
    memcpy(response + 1, hport->custom4_str, string_length);

    if (logger && logger->current_level >= DEBUG) {
        log_message(DEBUG, __func__, response, string_length + 1);
    }

    sendMessage1(response, string_length + 1);
}


void send_custom5_string(struct usbh_hubport *hport) {
    if (!hport->connected) {
        log_message(WARNING, __func__, NULL, 0);
        return;
    }

    uint8_t response[64];
    response[0] = (uint8_t)STRING_CUSTOM5;

    if (hport->custom5_str_size == 0) {
        response[1] = 0x00;

        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, response, 2);
        }

        sendMessage1(response, 2);
        return;
    }

    uint16_t string_length = hport->custom5_str_size;
    memcpy(response + 1, hport->custom5_str, string_length);

    if (logger && logger->current_level >= DEBUG) {
        log_message(DEBUG, __func__, response, string_length + 1);
    }

    sendMessage1(response, string_length + 1);
}


void send_custom6_string(struct usbh_hubport *hport) {
    if (!hport->connected) {
        log_message(WARNING, __func__, NULL, 0);
        return;
    }

    uint8_t response[64];
    response[0] = (uint8_t)STRING_CUSTOM6;

    if (hport->custom6_str_size == 0) {
        response[1] = 0x00;

        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, response, 2);
        }

        sendMessage1(response, 2);
        return;
    }

    uint16_t string_length = hport->custom6_str_size;
    memcpy(response + 1, hport->custom6_str, string_length);

    if (logger && logger->current_level >= DEBUG) {
        log_message(DEBUG, __func__, response, string_length + 1);
    }

    sendMessage1(response, string_length + 1);
}



void send_custom7_string(struct usbh_hubport *hport) {
    if (!hport->connected) {
        log_message(WARNING, __func__, NULL, 0);
        return;
    }

    uint8_t response[64];
    response[0] = (uint8_t)STRING_CUSTOM7;

    if (hport->custom7_str_size == 0) {
        response[1] = 0x00;

        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, response, 2);
        }

        sendMessage1(response, 2);
        return;
    }

    uint16_t string_length = hport->custom7_str_size;
    memcpy(response + 1, hport->custom7_str, string_length);

    if (logger && logger->current_level >= DEBUG) {
        log_message(DEBUG, __func__, response, string_length + 1);
    }

    sendMessage1(response, string_length + 1);
}



void send_custom8_string(struct usbh_hubport *hport) {
    if (!hport->connected) {
        log_message(WARNING, __func__, NULL, 0);
        return;
    }

    uint8_t response[64];
    response[0] = (uint8_t)STRING_CUSTOM8;

    if (hport->custom8_str_size == 0) {
        response[1] = 0x00;

        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, response, 2);
        }

        sendMessage1(response, 2);
        return;
    }

    uint16_t string_length = hport->custom8_str_size;
    memcpy(response + 1, hport->custom8_str, string_length);

    if (logger && logger->current_level >= DEBUG) {
        log_message(DEBUG, __func__, response, string_length + 1);
    }

    sendMessage1(response, string_length + 1);
}



void print_hid_report_descriptors(struct usbh_hubport *hport) {
    bool descriptor_found = false;

    for (int i = 0; i < CONFIG_USBHOST_MAX_HID_CLASS; i++) {
        struct usbh_hid *hid_class = &g_hid_class[i];

        if (hid_class->hport == hport && hid_class->report_size > 0) {
            descriptor_found = true;

            uint8_t response[hid_class->report_size + 3];
            response[0] = (uint8_t)REPORT_DESC;
            response[1] = hid_class->intin ? hid_class->intin->bEndpointAddress : INVALID_ENDPOINT;
            response[2] = hid_class->intout ? hid_class->intout->bEndpointAddress : INVALID_ENDPOINT;
            memcpy(response + 3, hid_class->report_desc, (uint16_t)hid_class->report_size);

            if (logger && logger->current_level >= DEBUG) {
                log_message(DEBUG, __func__, response, (uint16_t)(hid_class->report_size + 3));
            }

            sendMessage1(response, (uint16_t)(hid_class->report_size + 3));
        }
    }

    if (!descriptor_found) {
        uint8_t response[2];
        response[0] = (uint8_t)REPORT_DESC;
        response[1] = 0x00;

        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, response, 2);
        }

        sendMessage1(response, 2);
    }
}





void Serial0_RX(const uint8_t *data, uint16_t size) {
    if (size > 0) {
        handleCommand(data, size);
    }
}

void Serial1_RX(const uint8_t *data, uint16_t size) {
    if (size > 0) {
        handleCommand(data, size);
    }
}


void handle_set_host_log(const uint8_t *data, uint16_t size) {
    if (size <= 1) {
        // No additional data to process after the command byte.
        const char *msg = "SET_HOST_LOG received without sufficient data.";
        log_message(WARNING, __func__, (const uint8_t *)msg, strlen(msg));
        return;
    }

    // Skip the first byte and process the rest
    const uint8_t *log_data = data + 1;
    uint16_t log_data_size = size - 1;

    if (logger && logger->current_level >= DEBUG) {
        const char *msg = "Executing SET_DEV_LOG";
        log_message(DEBUG, __func__, (const uint8_t *)msg, strlen(msg));
        log_message(DEBUG, __func__, log_data, log_data_size);
    }

    // Pass the remaining data to nvs_set_log_level
    if (nvs_set_log_level(log_data) == ESP_OK) {
        if (logger) {
            char logMessage[65];
            snprintf(logMessage, sizeof(logMessage),
                     "Log level set successfully. Logger current level: %d",
                     logger->current_level);
            log_message(DEBUG, __func__, (const uint8_t *)logMessage, strlen(logMessage));
        }
    } else {
        const char *msg = "Failed to set log level.";
        log_message(ERROR, __func__, (const uint8_t *)msg, strlen(msg));
    }
}


void send_device_fw_version() {
    uint8_t data[2] = {HOST_FW_VERSION_RESPONSE, DEV_FW};
    uint16_t size = sizeof(data);
    sendMessage0(data, size, true);
}