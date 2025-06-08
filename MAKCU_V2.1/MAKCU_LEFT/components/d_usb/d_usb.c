#include "d_usb.h"
// this

USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t in_buffer[MAX_BUFFER_SIZE];
USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t out_buffer[MAX_BUFFER_SIZE];
int endpoint_lookup[MAX_ENDPOINTS][MAX_DESCRIPTOR_ENTRIES];


SemaphoreHandle_t frame_semaphore = NULL;

#define LOG_BUFFER_SIZE 512
char log_buffer[LOG_BUFFER_SIZE];

uint8_t handle_report_desc_buf[256];


void initUSB() {
    uint8_t start = START;
    uint16_t size = sizeof(start);
    uint8_t max_packet_len = device_info.device_desc[7];

    if (logger && logger->current_level >= INFO) {
        const char *initMessage = "USB initialization ready, \n\n";
        log_message(INFO, __func__, (const uint8_t *)initMessage, strlen(initMessage));

        // Ensure that max_endpoints is within bounds
        if (device_info.max_endpoints <= MAX_ENDPOINTS) {
            log_mouse_report_data(endpoint_descriptors, device_info.max_endpoints);
        } else {
            log_message(ERROR, __func__,
                        (const uint8_t *)"Invalid max_endpoints value; exceeds MAX_ENDPOINTS",
                        strlen("Invalid max_endpoints value; exceeds MAX_ENDPOINTS"));
        }
    }

    usbd_initialize(0, max_packet_len, ESP_USBD_BASE, usbd_event_handler);
    vTaskDelay(pdMS_TO_TICKS(1000));
    frame_semaphore = xSemaphoreCreateBinary();
    xSemaphoreGive(frame_semaphore);
    initialize_endpoint_lookup();
    sendMessage1(&start, size);
}









void handle_device_desc(const uint8_t *data, uint16_t length) {
    if (length > sizeof(device_info.device_desc)) {
        length = sizeof(device_info.device_desc);
    }

    memcpy(device_info.device_desc, data, length);
    device_info.device_desc_length = length;

    if (logger && logger->current_level >= DEBUG) {
        log_message(DEBUG, __func__, data, length);
    }

    uint8_t config_desc_command = (uint8_t)CONFIG_DESC;
    uint16_t size = sizeof(config_desc_command);
    sendMessage1(&config_desc_command, size);
}

void handle_config_desc(const uint8_t *data, uint16_t length) {
    if (length > sizeof(device_info.config_desc)) {
        length = sizeof(device_info.config_desc);
    }

    memcpy(device_info.config_desc, data, length);
    device_info.config_desc_length = length;
    device_info.max_interfaces = data[4];
    uint16_t offset = 0;
    device_info.max_endpoints = 0;

   while (offset < length) {
    uint8_t descriptor_type = data[offset + 1];
    if (descriptor_type == ENDPOINT_DESCRIPTOR_TYPE) {
        if (device_info.max_endpoints < MAX_ENDPOINTS) {
            uint8_t ep_addr = data[offset + 2];
            if (ep_addr & 0x80) {
                endpoint_descriptors[device_info.max_endpoints].in_endpoint = ep_addr;
            } else {
                endpoint_descriptors[device_info.max_endpoints].out_endpoint = ep_addr;
            }

            if (logger && logger->current_level >= DEBUG) {
                log_message(DEBUG, "Parsed Endpoint", &ep_addr, 1); // Log the endpoint address
            }

            device_info.max_endpoints++;
        }
    }
    offset += data[offset];
   }

   // Debug print all parsed endpoints
   for (uint16_t i = 0; i < device_info.max_endpoints; i++)
   {
       if (logger && logger->current_level >= DEBUG)
       {
           char buffer[128];
           snprintf(buffer, sizeof(buffer), "Endpoint %d: IN=0x%02X, OUT=0x%02X",
                    i,
                    endpoint_descriptors[i].in_endpoint,
                    endpoint_descriptors[i].out_endpoint);
           log_message(DEBUG, buffer, NULL, 0);
       }
   }

   if (logger && logger->current_level >= DEBUG)
   {
       log_message(DEBUG, "Total Endpoints Parsed", (uint8_t *)&device_info.max_endpoints, sizeof(device_info.max_endpoints));
   }

   uint8_t string_0_command = (uint8_t)STRING_0;
   uint16_t size = sizeof(string_0_command);
   sendMessage1(&string_0_command, size);
}

void handle_string_0(const uint8_t *data, uint16_t length) {
    if (length == 0 || (length == 1 && data[0] == 0x00)) {
        device_info.descriptor_lengths[0] = 0;
        device_info.descriptors[0][0] = 0x00;

        if (logger && logger->current_level >= INFO) {
            const char *info_msg = "String 0 descriptor is empty";
            log_message(INFO, __func__, (const uint8_t *)info_msg, strlen(info_msg));
        }
    } else {
        if (length > sizeof(device_info.descriptors[0])) {
            length = sizeof(device_info.descriptors[0]);
        }

        memcpy(device_info.descriptors[0], data, length);
        device_info.descriptor_lengths[0] = length;

        if (length >= 4 && data[1] == 0x03) {
            uint16_t lang_id = (data[3] << 8) | data[2];

            if (logger && logger->current_level >= DEBUG) {
                char lang_buffer[32];
                snprintf(lang_buffer, sizeof(lang_buffer), "Language ID: 0x%04X", lang_id);
                log_message(DEBUG, __func__, (const uint8_t *)lang_buffer, strlen(lang_buffer));
            }
        } else if (logger && logger->current_level >= DEBUG) {
            const char *debug_msg = "String 0 does not contain a valid Language ID";
            log_message(DEBUG, __func__, (const uint8_t *)debug_msg, strlen(debug_msg));
        }
    }

    uint8_t string_1_command = (uint8_t)STRING_1;
    uint16_t size = sizeof(string_1_command);
    sendMessage1(&string_1_command, size);
}






void handle_string_1(const uint8_t *data, uint16_t length) {
    if (length == 0 || (length == 1 && data[0] == 0x00)) {
        device_info.descriptor_lengths[1] = 0;
        device_info.descriptors[1][0] = 0x00;

        if (logger && logger->current_level >= INFO) {
            const char *info_msg = "String 1 descriptor is empty";
            log_message(INFO, __func__, (const uint8_t *)info_msg, strlen(info_msg));
        }
    } else {
        if (length > sizeof(device_info.descriptors[1])) {
            length = sizeof(device_info.descriptors[1]);
        }
        memcpy(device_info.descriptors[1], data, length);
        device_info.descriptor_lengths[1] = length;

        if (logger && logger->current_level >= DEBUG && length > 2) {
            const uint16_t *utf16_string = (const uint16_t *)(data + 2);
            uint16_t utf16_length = (length - 2) / 2;

            char log_buffer[256];
            memset(log_buffer, 0, sizeof(log_buffer));
            size_t offset = 0;

            for (uint16_t i = 0; i < utf16_length && offset < sizeof(log_buffer) - 1; i++) {
                char character = (char)(utf16_string[i] & 0xFF);
                if (isprint(character)) {
                    log_buffer[offset++] = character;
                } else {
                    log_buffer[offset++] = '.';
                }
            }

            if (offset > 0) {
                log_message(DEBUG, __func__, (const uint8_t *)log_buffer, offset);
            } else {
                const char *debug_msg = "String 1 contains non-printable characters";
                log_message(DEBUG, __func__, (const uint8_t *)debug_msg, strlen(debug_msg));
            }
        }
    }

    uint8_t string_2_command = (uint8_t)STRING_2;
    uint16_t size = sizeof(string_2_command);
    sendMessage1(&string_2_command, size);
}

void handle_string_2(const uint8_t *data, uint16_t length) {
    if (length == 0 || (length == 1 && data[0] == 0x00)) {
        device_info.descriptor_lengths[2] = 0;
        device_info.descriptors[2][0] = 0x00;

        if (logger && logger->current_level >= INFO) {
            const char *info_msg = "String 2 descriptor is empty";
            log_message(INFO, __func__, (const uint8_t *)info_msg, strlen(info_msg));
        }
    } else {
        if (length > sizeof(device_info.descriptors[2])) {
            length = sizeof(device_info.descriptors[2]);
        }
        memcpy(device_info.descriptors[2], data, length);
        device_info.descriptor_lengths[2] = length;

        if (logger && logger->current_level >= DEBUG && length > 2) {
            const uint16_t *utf16_string = (const uint16_t *)(data + 2);
            uint16_t utf16_length = (length - 2) / 2;

            char log_buffer[256];
            memset(log_buffer, 0, sizeof(log_buffer));
            size_t offset = 0;

            for (uint16_t i = 0; i < utf16_length && offset < sizeof(log_buffer) - 1; i++) {
                char character = (char)(utf16_string[i] & 0xFF);
                if (isprint(character)) {
                    log_buffer[offset++] = character;
                } else {
                    log_buffer[offset++] = '.';
                }
            }

            if (offset > 0) {
                log_message(DEBUG, __func__, (const uint8_t *)log_buffer, offset);
            } else {
                const char *debug_msg = "String 2 contains non-printable characters";
                log_message(DEBUG, __func__, (const uint8_t *)debug_msg, strlen(debug_msg));
            }
        }
    }

    uint8_t string_3_command = (uint8_t)STRING_3;
    uint16_t size = sizeof(string_3_command);
    sendMessage1(&string_3_command, size);
}

void handle_string_3(const uint8_t *data, uint16_t length) {
    if (length == 0 || (length == 1 && data[0] == 0x00)) {
        device_info.descriptor_lengths[3] = 0;
        device_info.descriptors[3][0] = 0x00;

        if (logger && logger->current_level >= INFO) {
            const char *info_msg = "String 3 descriptor is empty";
            log_message(INFO, __func__, (const uint8_t *)info_msg, strlen(info_msg));
        }
    } else {
        if (length > sizeof(device_info.descriptors[3])) {
            length = sizeof(device_info.descriptors[3]);
        }
        memcpy(device_info.descriptors[3], data, length);
        device_info.descriptor_lengths[3] = length;

        if (logger && logger->current_level >= DEBUG && length > 2) {
            const uint16_t *utf16_string = (const uint16_t *)(data + 2);
            uint16_t utf16_length = (length - 2) / 2;

            char log_buffer[256];
            memset(log_buffer, 0, sizeof(log_buffer));
            size_t offset = 0;

            for (uint16_t i = 0; i < utf16_length && offset < sizeof(log_buffer) - 1; i++) {
                char character = (char)(utf16_string[i] & 0xFF);
                if (isprint(character)) {
                    log_buffer[offset++] = character;
                } else {
                    log_buffer[offset++] = '.';
                }
            }

            if (offset > 0) {
                log_message(DEBUG, __func__, (const uint8_t *)log_buffer, offset);
            } else {
                const char *debug_msg = "String 3 contains non-printable characters";
                log_message(DEBUG, __func__, (const uint8_t *)debug_msg, strlen(debug_msg));
            }
        }
    }

    uint8_t string_4_command = (uint8_t)STRING_4;
    uint16_t size = sizeof(string_4_command);
    sendMessage1(&string_4_command, size);
}

void handle_string_4(const uint8_t *data, uint16_t length) {
    if (length == 0 || (length == 1 && data[0] == 0x00)) {
        device_info.descriptor_lengths[4] = 0;
        device_info.descriptors[4][0] = 0x00;

        if (logger && logger->current_level >= INFO) {
            const char *info_msg = "String 4 descriptor is empty";
            log_message(INFO, __func__, (const uint8_t *)info_msg, strlen(info_msg));
        }
    } else {
        if (length > sizeof(device_info.descriptors[4])) {
            length = sizeof(device_info.descriptors[4]);
        }
        memcpy(device_info.descriptors[4], data, length);
        device_info.descriptor_lengths[4] = length;

        if (logger && logger->current_level >= DEBUG && length > 2) {
            const uint16_t *utf16_string = (const uint16_t *)(data + 2);
            uint16_t utf16_length = (length - 2) / 2;

            char log_buffer[256];
            memset(log_buffer, 0, sizeof(log_buffer));
            size_t offset = 0;

            for (uint16_t i = 0; i < utf16_length && offset < sizeof(log_buffer) - 1; i++) {
                char character = (char)(utf16_string[i] & 0xFF);
                if (isprint(character)) {
                    log_buffer[offset++] = character;
                } else {
                    log_buffer[offset++] = '.';
                }
            }

            if (offset > 0) {
                log_message(DEBUG, __func__, (const uint8_t *)log_buffer, offset);
            } else {
                const char *debug_msg = "String 4 contains non-printable characters";
                log_message(DEBUG, __func__, (const uint8_t *)debug_msg, strlen(debug_msg));
            }
        }
    }

    uint8_t string_5_command = (uint8_t)STRING_5;
    uint16_t size = sizeof(string_5_command);
    sendMessage1(&string_5_command, size);
}

void handle_string_5(const uint8_t *data, uint16_t length) {
    if (length == 0 || (length == 1 && data[0] == 0x00)) {
        device_info.descriptor_lengths[5] = 0;
        device_info.descriptors[5][0] = 0x00;

        if (logger && logger->current_level >= INFO) {
            const char *info_msg = "String 5 descriptor is empty";
            log_message(INFO, __func__, (const uint8_t *)info_msg, strlen(info_msg));
        }
    } else {
        if (length > sizeof(device_info.descriptors[5])) {
            length = sizeof(device_info.descriptors[5]);
        }
        memcpy(device_info.descriptors[5], data, length);
        device_info.descriptor_lengths[5] = length;

        if (logger && logger->current_level >= DEBUG && length > 2) {
            const uint16_t *utf16_string = (const uint16_t *)(data + 2);
            uint16_t utf16_length = (length - 2) / 2;

            char log_buffer[256];
            memset(log_buffer, 0, sizeof(log_buffer));
            size_t offset = 0;

            for (uint16_t i = 0; i < utf16_length && offset < sizeof(log_buffer) - 1; i++) {
                char character = (char)(utf16_string[i] & 0xFF);
                if (isprint(character)) {
                    log_buffer[offset++] = character;
                } else {
                    log_buffer[offset++] = '.';
                }
            }

            if (offset > 0) {
                log_message(DEBUG, __func__, (const uint8_t *)log_buffer, offset);
            } else {
                const char *debug_msg = "String 5 contains non-printable characters";
                log_message(DEBUG, __func__, (const uint8_t *)debug_msg, strlen(debug_msg));
            }
        }
    }

    uint8_t string_6_command = (uint8_t)STRING_6;
    uint16_t size = sizeof(string_6_command);
    sendMessage1(&string_6_command, size);
}

void handle_string_6(const uint8_t *data, uint16_t length) {
    if (length == 0 || (length == 1 && data[0] == 0x00)) {
        device_info.descriptor_lengths[6] = 0;
        device_info.descriptors[6][0] = 0x00;

        if (logger && logger->current_level >= INFO) {
            const char *info_msg = "String 6 descriptor is empty";
            log_message(INFO, __func__, (const uint8_t *)info_msg, strlen(info_msg));
        }
    } else {
        if (length > sizeof(device_info.descriptors[6])) {
            length = sizeof(device_info.descriptors[6]);
        }
        memcpy(device_info.descriptors[6], data, length);
        device_info.descriptor_lengths[6] = length;

        if (logger && logger->current_level >= DEBUG && length > 2) {
            const uint16_t *utf16_string = (const uint16_t *)(data + 2);
            uint16_t utf16_length = (length - 2) / 2;

            char log_buffer[256];
            memset(log_buffer, 0, sizeof(log_buffer));
            size_t offset = 0;

            for (uint16_t i = 0; i < utf16_length && offset < sizeof(log_buffer) - 1; i++) {
                char character = (char)(utf16_string[i] & 0xFF);
                if (isprint(character)) {
                    log_buffer[offset++] = character;
                } else {
                    log_buffer[offset++] = '.';
                }
            }

            if (offset > 0) {
                log_message(DEBUG, __func__, (const uint8_t *)log_buffer, offset);
            } else {
                const char *debug_msg = "String 6 contains non-printable characters";
                log_message(DEBUG, __func__, (const uint8_t *)debug_msg, strlen(debug_msg));
            }
        }
    }

    uint8_t string_custom1_command = (uint8_t)STRING_CUSTOM1;
    uint16_t size = sizeof(string_custom1_command);
    sendMessage1(&string_custom1_command, size);
}


void handle_string_custom1(const uint8_t *data, uint16_t length) {
    if (length == 0 || (length == 1 && data[0] == 0x00)) {
        device_info.descriptor_lengths[7] = 0;
        device_info.descriptors[7][0] = 0x00;

        if (logger && logger->current_level >= INFO) {
            const char *info_msg = "Custom 1 string descriptor is empty";
            log_message(INFO, __func__, (const uint8_t *)info_msg, strlen(info_msg));
        }
    } else {
        if (length > sizeof(device_info.descriptors[7])) {
            length = sizeof(device_info.descriptors[7]);
        }
        memcpy(device_info.descriptors[7], data, length);
        device_info.descriptor_lengths[7] = length;

        if (logger && logger->current_level >= DEBUG && length > 2) {
            const uint16_t *utf16_string = (const uint16_t *)(data + 2);
            uint16_t utf16_length = (length - 2) / 2;

            char log_buffer[256];
            memset(log_buffer, 0, sizeof(log_buffer));
            size_t offset = 0;

            for (uint16_t i = 0; i < utf16_length && offset < sizeof(log_buffer) - 1; i++) {
                char character = (char)(utf16_string[i] & 0xFF);
                if (isprint(character)) {
                    log_buffer[offset++] = character;
                } else {
                    log_buffer[offset++] = '.';
                }
            }

            if (offset > 0) {
                log_message(DEBUG, __func__, (const uint8_t *)log_buffer, offset);
            } else {
                const char *debug_msg = "Custom 1 string contains non-printable characters";
                log_message(DEBUG, __func__, (const uint8_t *)debug_msg, strlen(debug_msg));
            }
        }
    }

    uint8_t string_custom2_command = (uint8_t)STRING_CUSTOM2;
    uint16_t size = sizeof(string_custom2_command);
    sendMessage1(&string_custom2_command, size);
}

void handle_string_custom2(const uint8_t *data, uint16_t length) {
    if (length == 0 || (length == 1 && data[0] == 0x00)) {
        device_info.descriptor_lengths[8] = 0;
        device_info.descriptors[8][0] = 0x00;

        if (logger && logger->current_level >= INFO) {
            const char *info_msg = "Custom 2 string descriptor is empty";
            log_message(INFO, __func__, (const uint8_t *)info_msg, strlen(info_msg));
        }
    } else {
        if (length > sizeof(device_info.descriptors[8])) {
            length = sizeof(device_info.descriptors[8]);
        }
        memcpy(device_info.descriptors[8], data, length);
        device_info.descriptor_lengths[8] = length;

        if (logger && logger->current_level >= DEBUG && length > 2) {
            const uint16_t *utf16_string = (const uint16_t *)(data + 2);
            uint16_t utf16_length = (length - 2) / 2;

            char log_buffer[256];
            memset(log_buffer, 0, sizeof(log_buffer));
            size_t offset = 0;

            for (uint16_t i = 0; i < utf16_length && offset < sizeof(log_buffer) - 1; i++) {
                char character = (char)(utf16_string[i] & 0xFF);
                if (isprint(character)) {
                    log_buffer[offset++] = character;
                } else {
                    log_buffer[offset++] = '.';
                }
            }

            if (offset > 0) {
                log_message(DEBUG, __func__, (const uint8_t *)log_buffer, offset);
            } else {
                const char *debug_msg = "Custom 2 string contains non-printable characters";
                log_message(DEBUG, __func__, (const uint8_t *)debug_msg, strlen(debug_msg));
            }
        }
    }

    uint8_t string_custom3_command = (uint8_t)STRING_CUSTOM3;
    uint16_t size = sizeof(string_custom3_command);
    sendMessage1(&string_custom3_command, size);
}

void handle_string_custom3(const uint8_t *data, uint16_t length) {
    if (length == 0 || (length == 1 && data[0] == 0x00)) {
        device_info.descriptor_lengths[9] = 0;
        device_info.descriptors[9][0] = 0x00;

        if (logger && logger->current_level >= INFO) {
            const char *info_msg = "Custom 3 string descriptor is empty";
            log_message(INFO, __func__, (const uint8_t *)info_msg, strlen(info_msg));
        }
    } else {
        if (length > sizeof(device_info.descriptors[9])) {
            length = sizeof(device_info.descriptors[9]);
        }
        memcpy(device_info.descriptors[9], data, length);
        device_info.descriptor_lengths[9] = length;

        if (logger && logger->current_level >= DEBUG && length > 2) {
            const uint16_t *utf16_string = (const uint16_t *)(data + 2);
            uint16_t utf16_length = (length - 2) / 2;

            char log_buffer[256];
            memset(log_buffer, 0, sizeof(log_buffer));
            size_t offset = 0;

            for (uint16_t i = 0; i < utf16_length && offset < sizeof(log_buffer) - 1; i++) {
                char character = (char)(utf16_string[i] & 0xFF);
                if (isprint(character)) {
                    log_buffer[offset++] = character;
                } else {
                    log_buffer[offset++] = '.';
                }
            }

            if (offset > 0) {
                log_message(DEBUG, __func__, (const uint8_t *)log_buffer, offset);
            } else {
                const char *debug_msg = "Custom 3 string contains non-printable characters";
                log_message(DEBUG, __func__, (const uint8_t *)debug_msg, strlen(debug_msg));
            }
        }
    }

    uint8_t string_custom4_command = (uint8_t)STRING_CUSTOM4;
    uint16_t size = sizeof(string_custom4_command);
    sendMessage1(&string_custom4_command, size);
}



void handle_string_custom4(const uint8_t *data, uint16_t length) {
    if (length == 0 || (length == 1 && data[0] == 0x00)) {
        device_info.descriptor_lengths[10] = 0;
        device_info.descriptors[10][0] = 0x00;

        if (logger && logger->current_level >= INFO) {
            const char *info_msg = "Custom 4 string descriptor is empty";
            log_message(INFO, __func__, (const uint8_t *)info_msg, strlen(info_msg));
        }
    } else {
        if (length > sizeof(device_info.descriptors[10])) {
            length = sizeof(device_info.descriptors[10]);
        }
        memcpy(device_info.descriptors[10], data, length);
        device_info.descriptor_lengths[10] = length;

        if (logger && logger->current_level >= DEBUG && length > 2) {
            const uint16_t *utf16_string = (const uint16_t *)(data + 2);
            uint16_t utf16_length = (length - 2) / 2;

            char log_buffer[256];
            memset(log_buffer, 0, sizeof(log_buffer));
            size_t offset = 0;

            for (uint16_t i = 0; i < utf16_length && offset < sizeof(log_buffer) - 1; i++) {
                char character = (char)(utf16_string[i] & 0xFF);
                if (isprint(character)) {
                    log_buffer[offset++] = character;
                } else {
                    log_buffer[offset++] = '.';
                }
            }

            if (offset > 0) {
                log_message(DEBUG, __func__, (const uint8_t *)log_buffer, offset);
            } else {
                const char *debug_msg = "Custom 4 string contains non-printable characters";
                log_message(DEBUG, __func__, (const uint8_t *)debug_msg, strlen(debug_msg));
            }
        }
    }

    uint8_t string_custom5_command = (uint8_t)STRING_CUSTOM5;
    uint16_t size = sizeof(string_custom5_command);
    sendMessage1(&string_custom5_command, size);
}


void handle_string_custom5(const uint8_t *data, uint16_t length) {
    if (length == 0 || (length == 1 && data[0] == 0x00)) {
        device_info.descriptor_lengths[11] = 0;
        device_info.descriptors[11][0] = 0x00;

        if (logger && logger->current_level >= INFO) {
            const char *info_msg = "Custom 5 string descriptor is empty";
            log_message(INFO, __func__, (const uint8_t *)info_msg, strlen(info_msg));
        }
    } else {
        if (length > sizeof(device_info.descriptors[11])) {
            length = sizeof(device_info.descriptors[11]);
        }
        memcpy(device_info.descriptors[11], data, length);
        device_info.descriptor_lengths[11] = length;

        if (logger && logger->current_level >= DEBUG && length > 2) {
            const uint16_t *utf16_string = (const uint16_t *)(data + 2);
            uint16_t utf16_length = (length - 2) / 2;

            char log_buffer[256];
            memset(log_buffer, 0, sizeof(log_buffer));
            size_t offset = 0;

            for (uint16_t i = 0; i < utf16_length && offset < sizeof(log_buffer) - 1; i++) {
                char character = (char)(utf16_string[i] & 0xFF);
                if (isprint(character)) {
                    log_buffer[offset++] = character;
                } else {
                    log_buffer[offset++] = '.';
                }
            }

            if (offset > 0) {
                log_message(DEBUG, __func__, (const uint8_t *)log_buffer, offset);
            } else {
                const char *debug_msg = "Custom 5 string contains non-printable characters";
                log_message(DEBUG, __func__, (const uint8_t *)debug_msg, strlen(debug_msg));
            }
        }
    }

    uint8_t string_custom6_command = (uint8_t)STRING_CUSTOM6;
    uint16_t size = sizeof(string_custom6_command);
    sendMessage1(&string_custom6_command, size);
}

void handle_string_custom6(const uint8_t *data, uint16_t length) {
    if (length == 0 || (length == 1 && data[0] == 0x00)) {
        device_info.descriptor_lengths[12] = 0;
        device_info.descriptors[12][0] = 0x00;

        if (logger && logger->current_level >= INFO) {
            const char *info_msg = "Custom 6 string descriptor is empty";
            log_message(INFO, __func__, (const uint8_t *)info_msg, strlen(info_msg));
        }
    } else {
        if (length > sizeof(device_info.descriptors[12])) {
            length = sizeof(device_info.descriptors[12]);
        }
        memcpy(device_info.descriptors[12], data, length);
        device_info.descriptor_lengths[12] = length;

        if (logger && logger->current_level >= DEBUG && length > 2) {
            const uint16_t *utf16_string = (const uint16_t *)(data + 2);
            uint16_t utf16_length = (length - 2) / 2;

            char log_buffer[256];
            memset(log_buffer, 0, sizeof(log_buffer));
            size_t offset = 0;

            for (uint16_t i = 0; i < utf16_length && offset < sizeof(log_buffer) - 1; i++) {
                char character = (char)(utf16_string[i] & 0xFF);
                if (isprint(character)) {
                    log_buffer[offset++] = character;
                } else {
                    log_buffer[offset++] = '.';
                }
            }

            if (offset > 0) {
                log_message(DEBUG, __func__, (const uint8_t *)log_buffer, offset);
            } else {
                const char *debug_msg = "Custom 6 string contains non-printable characters";
                log_message(DEBUG, __func__, (const uint8_t *)debug_msg, strlen(debug_msg));
            }
        }
    }

    uint8_t string_custom7_command = (uint8_t)STRING_CUSTOM7;
    uint16_t size = sizeof(string_custom7_command);
    sendMessage1(&string_custom7_command, size);
}

void handle_string_custom7(const uint8_t *data, uint16_t length) {
    if (length == 0 || (length == 1 && data[0] == 0x00)) {
        device_info.descriptor_lengths[13] = 0;
        device_info.descriptors[13][0] = 0x00;

        if (logger && logger->current_level >= INFO) {
            const char *info_msg = "Custom 7 string descriptor is empty";
            log_message(INFO, __func__, (const uint8_t *)info_msg, strlen(info_msg));
        }
    } else {
        if (length > sizeof(device_info.descriptors[13])) {
            length = sizeof(device_info.descriptors[13]);
        }
        memcpy(device_info.descriptors[13], data, length);
        device_info.descriptor_lengths[13] = length;

        if (logger && logger->current_level >= DEBUG && length > 2) {
            const uint16_t *utf16_string = (const uint16_t *)(data + 2);
            uint16_t utf16_length = (length - 2) / 2;

            char log_buffer[256];
            memset(log_buffer, 0, sizeof(log_buffer));
            size_t offset = 0;

            for (uint16_t i = 0; i < utf16_length && offset < sizeof(log_buffer) - 1; i++) {
                char character = (char)(utf16_string[i] & 0xFF);
                if (isprint(character)) {
                    log_buffer[offset++] = character;
                } else {
                    log_buffer[offset++] = '.';
                }
            }

            if (offset > 0) {
                log_message(DEBUG, __func__, (const uint8_t *)log_buffer, offset);
            } else {
                const char *debug_msg = "Custom 7 string contains non-printable characters";
                log_message(DEBUG, __func__, (const uint8_t *)debug_msg, strlen(debug_msg));
            }
        }
    }

    uint8_t string_custom8_command = (uint8_t)STRING_CUSTOM8;
    uint16_t size = sizeof(string_custom8_command);
    sendMessage1(&string_custom8_command, size);
}

void handle_string_custom8(const uint8_t *data, uint16_t length) {
    if (length == 0 || (length == 1 && data[0] == 0x00)) {
        device_info.descriptor_lengths[14] = 0;
        device_info.descriptors[14][0] = 0x00;

        if (logger && logger->current_level >= INFO) {
            const char *info_msg = "Custom 8 string descriptor is empty";
            log_message(INFO, __func__, (const uint8_t *)info_msg, strlen(info_msg));
        }
    } else {
        if (length > sizeof(device_info.descriptors[14])) {
            length = sizeof(device_info.descriptors[14]);
        }
        memcpy(device_info.descriptors[14], data, length);
        device_info.descriptor_lengths[14] = length;

        if (logger && logger->current_level >= DEBUG && length > 2) {
            const uint16_t *utf16_string = (const uint16_t *)(data + 2);
            uint16_t utf16_length = (length - 2) / 2;

            char log_buffer[256];
            memset(log_buffer, 0, sizeof(log_buffer));
            size_t offset = 0;

            for (uint16_t i = 0; i < utf16_length && offset < sizeof(log_buffer) - 1; i++) {
                char character = (char)(utf16_string[i] & 0xFF);
                if (isprint(character)) {
                    log_buffer[offset++] = character;
                } else {
                    log_buffer[offset++] = '.';
                }
            }

            if (offset > 0) {
                log_message(DEBUG, __func__, (const uint8_t *)log_buffer, offset);
            } else {
                const char *debug_msg = "Custom 8 string contains non-printable characters";
                log_message(DEBUG, __func__, (const uint8_t *)debug_msg, strlen(debug_msg));
            }
        }
    }

    consolidate_descriptors();
}



void consolidate_descriptors() {
    device_info.usb_descriptor_length = 0;

    if (logger && logger->current_level >= INFO) {
        log_message(INFO, __func__, (const uint8_t *)"Starting descriptor consolidation", strlen("Starting descriptor consolidation"));
    }

    memcpy(device_info.usb_descriptor + device_info.usb_descriptor_length,
           device_info.device_desc, device_info.device_desc_length);
    device_info.usb_descriptor_length += (uint16_t)device_info.device_desc_length;

    memcpy(device_info.usb_descriptor + device_info.usb_descriptor_length,
           device_info.config_desc, device_info.config_desc_length);
    device_info.usb_descriptor_length += (uint16_t)device_info.config_desc_length;

#define APPEND_DESCRIPTOR(descriptor, length, name)                                \
    if ((length) > 0) {                                                            \
        memcpy(device_info.usb_descriptor + device_info.usb_descriptor_length,     \
                (descriptor), (length));                                           \
        device_info.usb_descriptor_length += (uint16_t)(length);                   \
        if (logger && logger->current_level >= DEBUG) {                            \
            char log_buffer[128];                                                  \
            snprintf(log_buffer, sizeof(log_buffer),                               \
                        "Appended %s (length: %u)", (name), (length));             \
            log_message(DEBUG, __func__, (const uint8_t *)log_buffer, strlen(log_buffer)); \
        }                                                                          \
    } else {                                                                       \
        device_info.usb_descriptor[device_info.usb_descriptor_length++] = 0x3; /* bLength = 3*/ \
        device_info.usb_descriptor[device_info.usb_descriptor_length++] = 0x3; /* bDescriptorType = 3 (String)*/ \
        device_info.usb_descriptor[device_info.usb_descriptor_length++] = 0x1; /* Data = 1*/ \
        /* this is an invalid string descriptor, signifying that the descriptor does not exist.*/ \
    } \

    APPEND_DESCRIPTOR(device_info.descriptors[0], device_info.descriptor_lengths[0], "Language ID String");
    APPEND_DESCRIPTOR(device_info.descriptors[1], device_info.descriptor_lengths[1], "Manufacturer String");
    APPEND_DESCRIPTOR(device_info.descriptors[2], device_info.descriptor_lengths[2], "Product String");
    APPEND_DESCRIPTOR(device_info.descriptors[3], device_info.descriptor_lengths[3], "Serial Number String");
    APPEND_DESCRIPTOR(device_info.descriptors[4], device_info.descriptor_lengths[4], "Configuration String");
    APPEND_DESCRIPTOR(device_info.descriptors[5], device_info.descriptor_lengths[5], "Interface String");
    APPEND_DESCRIPTOR(device_info.descriptors[6], device_info.descriptor_lengths[6], "OS String");
    APPEND_DESCRIPTOR(device_info.descriptors[7], device_info.descriptor_lengths[7], "Custom String 1");
    APPEND_DESCRIPTOR(device_info.descriptors[8], device_info.descriptor_lengths[8], "Custom String 2");
    APPEND_DESCRIPTOR(device_info.descriptors[9], device_info.descriptor_lengths[9], "Custom String 3");
    APPEND_DESCRIPTOR(device_info.descriptors[10], device_info.descriptor_lengths[10], "Custom String 4");
    APPEND_DESCRIPTOR(device_info.descriptors[11], device_info.descriptor_lengths[11], "Custom String 5");
    APPEND_DESCRIPTOR(device_info.descriptors[12], device_info.descriptor_lengths[12], "Custom String 6");
    APPEND_DESCRIPTOR(device_info.descriptors[13], device_info.descriptor_lengths[13], "Custom String 7");
    APPEND_DESCRIPTOR(device_info.descriptors[14], device_info.descriptor_lengths[14], "Custom String 8");

#undef APPEND_DESCRIPTOR

// Print raw bytes first
if (logger && logger->current_level >= INFO) {
    snprintf(log_buffer, sizeof(log_buffer), "Total USB descriptor length: %u\nRaw Bytes: ", device_info.usb_descriptor_length);
    log_message(INFO, __func__, (const uint8_t *)log_buffer, strlen(log_buffer));

    // Print the raw bytes of the entire usb_descriptor in one long line
    size_t offset = 0;
    for (size_t i = 0; i < device_info.usb_descriptor_length; ++i) {
        offset += snprintf(log_buffer + offset, sizeof(log_buffer) - offset, "%02X ", device_info.usb_descriptor[i]);
        if (offset >= sizeof(log_buffer) - 3) {
            log_message(INFO, __func__, (const uint8_t *)log_buffer, strlen(log_buffer));
            offset = 0;
        }
    }
    if (offset > 0) {
        log_message(INFO, __func__, (const uint8_t *)log_buffer, strlen(log_buffer));
    }
}

    // Then print the string values
    if (logger && logger->current_level >= INFO) {
        snprintf(log_buffer, sizeof(log_buffer), "Descriptor Strings:\n");
        log_message(INFO, __func__, (const uint8_t *)log_buffer, strlen(log_buffer));

        const char *descriptors[] = {
            "Language ID String",
            "Manufacturer String",
            "Product String",
            "Serial Number String",
            "Custom 1 String"
        };

        for (int i = 0; i < 5; ++i) {
            snprintf(log_buffer, sizeof(log_buffer), "%s:", descriptors[i]);
            log_message(INFO, __func__, (const uint8_t *)log_buffer, strlen(log_buffer));

            // Print the hex values of the descriptor
            size_t offset = 0;
            for (size_t j = 0; j < device_info.descriptor_lengths[i]; ++j) {
                offset += snprintf(log_buffer + offset, sizeof(log_buffer) - offset, "%02X ", device_info.descriptors[i][j]);
                if (offset >= sizeof(log_buffer) - 3) {
                    log_message(INFO, __func__, (const uint8_t *)log_buffer, strlen(log_buffer));
                    offset = 0;
                }
            }
            if (offset > 0) {
                log_message(INFO, __func__, (const uint8_t *)log_buffer, strlen(log_buffer));
            }
        }
    }

    uint8_t hid_command = (uint8_t)REPORT_DESC;
    uint16_t size = sizeof(hid_command);
    sendMessage1(&hid_command, size);

    usbd_desc_register(0, device_info.usb_descriptor);

    if (logger && logger->current_level >= INFO) {
        log_message(INFO, __func__, (const uint8_t *)"Descriptor consolidation complete", strlen("Descriptor consolidation complete"));
    }
}


void setup_interfaces(uint8_t endpoint_index, const uint8_t* report_desc, uint16_t report_desc_length) {
    if (endpoint_index >= MAX_INTERFACES) {
        if (logger && logger->current_level >= ERROR) {
            const char* error_msg = "Invalid endpoint index";
            log_message(ERROR, __func__, (const uint8_t*)error_msg, strlen(error_msg));
        }
        return;
    }

    struct usbd_interface* intf = &interfaces[endpoint_index];

    if (usbd_hid_init_intf(0, intf, report_desc, report_desc_length) == NULL) {
        if (logger && logger->current_level >= ERROR) {
            const char* error_msg = "Failed to initialize HID interface";
            log_message(ERROR, __func__, (const uint8_t*)error_msg, strlen(error_msg));
        }
        return;
    }

    usbd_add_interface(0, intf);

    if (logger && logger->current_level >= INFO) {
        char log_buffer[128];
        snprintf(log_buffer, sizeof(log_buffer), "Interface %u setup successfully", endpoint_index);
        log_message(INFO, __func__, (const uint8_t*)log_buffer, strlen(log_buffer));
    }
}


void configure_endpoints(DeviceInfo* device_info, uint8_t endpoint_index) {
    if (device_info == NULL) {
        if (logger && logger->current_level >= ERROR) {
            const char* error_msg = "DeviceInfo is NULL";
            log_message(ERROR, __func__, (const uint8_t*)error_msg, strlen(error_msg));
        }
        return;
    }

    if (endpoint_index >= MAX_ENDPOINTS) {
        if (logger && logger->current_level >= ERROR) {
            char log_buffer[64];
            snprintf(log_buffer, sizeof(log_buffer), "Invalid endpoint index: %u", endpoint_index);
            log_message(ERROR, __func__, (const uint8_t*)log_buffer, strlen(log_buffer));
        }
        return;
    }

    EndpointDescriptor* endpoint = &endpoint_descriptors[endpoint_index];


    // Debug log the current endpoint being processed
    if (logger && logger->current_level >= DEBUG) {
        char log_buffer[128];
        snprintf(log_buffer, sizeof(log_buffer),
                 "Processing Endpoint Index: %u, IN=0x%02X, OUT=0x%02X",
                 endpoint_index,
                 endpoint->in_endpoint,
                 endpoint->out_endpoint);
        log_message(DEBUG, __func__, (const uint8_t*)log_buffer, strlen(log_buffer));
    }

    // Configure IN endpoint
    if (endpoint->in_endpoint != INVALID_ENDPOINT) {
        struct usbd_endpoint hid_in_ep = {.ep_addr = endpoint->in_endpoint, .ep_cb = usb_transfer_complete_callback};
        usbd_add_endpoint(0, &hid_in_ep);

        if (logger && logger->current_level >= INFO) {
            char log_buffer[128];
            snprintf(log_buffer, sizeof(log_buffer),
                     "Configured IN endpoint: 0x%02X for endpoint index: %u",
                     endpoint->in_endpoint, endpoint_index);
            log_message(INFO, __func__, (const uint8_t*)log_buffer, strlen(log_buffer));
        }
    }

    // Configure OUT endpoint
    if (endpoint->out_endpoint != INVALID_ENDPOINT) {
        struct usbd_endpoint hid_out_ep = {.ep_addr = endpoint->out_endpoint, .ep_cb = generic_out_callback};
        usbd_add_endpoint(0, &hid_out_ep);

        if (logger && logger->current_level >= INFO) {
            char log_buffer[128];
            snprintf(log_buffer, sizeof(log_buffer),
                     "Configured OUT endpoint: 0x%02X for endpoint index: %u",
                     endpoint->out_endpoint, endpoint_index);
            log_message(INFO, __func__, (const uint8_t*)log_buffer, strlen(log_buffer));
        }
    }

    // Log if no valid endpoints were found for the index
    if (endpoint->in_endpoint == INVALID_ENDPOINT && endpoint->out_endpoint == INVALID_ENDPOINT) {
        if (logger && logger->current_level >= WARNING) {
            char log_buffer[128];
            snprintf(log_buffer, sizeof(log_buffer),
                     "No valid IN or OUT endpoints found for endpoint index: %u", endpoint_index);
            log_message(WARNING, __func__, (const uint8_t*)log_buffer, strlen(log_buffer));
        }
    }
}



void handle_report_desc(DeviceInfo* device_info, const uint8_t* data, uint16_t length) {
    static int processedEndpoints = 0;  // Tracks total endpoints processed (IN + OUT)

    if (device_info == NULL) {
        const char* error_msg = "DeviceInfo is NULL";
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__, (const uint8_t*)error_msg, strlen(error_msg));
        }
        return;
    }

    if (device_info->endpoint_count >= MAX_ENDPOINTS) {
        const char* warn_msg = "Maximum endpoint count reached";
        if (logger && logger->current_level >= WARNING) {
            log_message(WARNING, __func__, (const uint8_t*)warn_msg, strlen(warn_msg));
        }
        return;
    }

    if (logger && logger->current_level >= INFO) {
        memcpy(handle_report_desc_buf, data, length);
        log_message(INFO, __func__, handle_report_desc_buf, length);
    }

    // Process IN Endpoint
    if (data[0] != 0xFF) { // Assuming 0xFF indicates an invalid endpoint
        if (device_info->endpoint_count >= MAX_ENDPOINTS) {
            const char* warn_msg = "Cannot assign IN endpoint; max endpoints reached";
            if (logger && logger->current_level >= WARNING) {
                log_message(WARNING, __func__, (const uint8_t*)warn_msg, strlen(warn_msg));
            }
        } else {
            EndpointDescriptor* in_endpoint = &endpoint_descriptors[device_info->endpoint_count];
            in_endpoint->in_endpoint = data[0];
            in_endpoint->out_endpoint = INVALID_ENDPOINT;
            in_endpoint->in_buffer_size = MAX_BUFFER_SIZE;
            in_endpoint->out_buffer_size = 0;

            // Copy HID Report Descriptor for IN endpoint
            uint16_t report_desc_length = (length > 2) ? length - 2 : 0;
            report_desc_length = (report_desc_length > sizeof(in_endpoint->report_desc)) ? sizeof(in_endpoint->report_desc) : report_desc_length;
            memcpy(in_endpoint->report_desc, data + 2, report_desc_length);
            in_endpoint->report_desc_length = report_desc_length;

            // Detect if Mouse Device for IN endpoint
            bool is_mouse_device = false;
            for (uint16_t i = 0; i < in_endpoint->report_desc_length - 3; i++) {
                if (in_endpoint->report_desc[i] == 0x05 && in_endpoint->report_desc[i + 1] == 0x01 &&
                    in_endpoint->report_desc[i + 2] == 0x09 && in_endpoint->report_desc[i + 3] == 0x02) {
                    is_mouse_device = true;
                    break;
                }
            }
            in_endpoint->is_mouse = is_mouse_device;

            if (logger && logger->current_level >= INFO) {
                const char* device_type_msg = is_mouse_device ? "Mouse device detected (IN endpoint)" : "Non-mouse device detected (IN endpoint)";
                log_message(INFO, __func__, (const uint8_t*)device_type_msg, strlen(device_type_msg));
            }

            if (is_mouse_device) {
                if (!parse_hid_report(in_endpoint, in_endpoint->report_desc, in_endpoint->report_desc_length)) {
                    const char* error_msg = "Failed to parse HID report for mouse IN endpoint";
                    if (logger && logger->current_level >= ERROR) {
                        log_message(ERROR, __func__, (const uint8_t*)error_msg, strlen(error_msg));
                    }
                }
            } else {
                in_endpoint->mouse_report_data = NULL;
            }

            setup_interfaces(device_info->endpoint_count, in_endpoint->report_desc, in_endpoint->report_desc_length);
            configure_endpoints(device_info, device_info->endpoint_count);

            device_info->endpoint_count++;  // Increment IN endpoint counter
            processedEndpoints++;           // Update total processed endpoints
        }
    }

    // Process OUT Endpoint: Only log detection, skip parsing and configuration
    if (data[1] != 0xFF) { // Assuming 0xFF indicates an invalid endpoint
        if (logger && logger->current_level >= INFO) {
            const char* device_type_msg = "OUT endpoint detected. Skipping parsing.";
            log_message(INFO, __func__, (const uint8_t*)device_type_msg, strlen(device_type_msg));
        }
        processedEndpoints++;  // Update total processed endpoints for OUT
        // Do not increment endpoint_count or process further for OUT endpoints
    }

    // After processing, check if all endpoints have been processed
    if (processedEndpoints == device_info->max_endpoints) {
        const char* info_msg = "All endpoints configured, initializing USB";
        if (logger && logger->current_level >= INFO) {
            log_message(INFO, __func__, (const uint8_t*)info_msg, strlen(info_msg));
        }
        initUSB();

        // Reset the static counter if this function will be used for multiple devices/sessions.
        processedEndpoints = 0;
    }
}







void generic_out_callback(uint8_t busid, uint8_t ep, uint32_t nbytes) {
    if (nbytes < 3) return;
    const uint8_t header_size = 3;
    uint8_t send_frame[256];
    send_frame[0] = (uint8_t)OUT;
    send_frame[1] = busid;
    send_frame[2] = ep;
    usbd_ep_start_read(busid, ep, out_buffer, nbytes);
    memcpy(&send_frame[header_size], out_buffer, nbytes);
    uint16_t size = header_size + nbytes;
    sendMessage1(send_frame, size);
    sendMessage0(send_frame, size, true);
}



void usbd_event_handler(uint8_t busid, uint8_t event) {
    switch (event) {
        case USBD_EVENT_RESET:
    //        printf("USB event: RESET on bus %d\n", busid);
            break;
        case USBD_EVENT_CONNECTED:
    //        printf("USB event: CONNECTED on bus %d\n", busid);
            break;
        case USBD_EVENT_DISCONNECTED:
    //        printf("USB event: DISCONNECTED on bus %d\n", busid);
            break;
        case USBD_EVENT_RESUME:
    //        printf("USB event: RESUME on bus %d\n", busid);
            break;
        case USBD_EVENT_SUSPEND:
    //        printf("USB event: SUSPEND on bus %d\n", busid);
            break;
        case USBD_EVENT_CONFIGURED:
     //       printf("USB event: CONFIGURED on bus %d\n", busid);
            break;
        case USBD_EVENT_INIT:
      //      printf("USB event: INIT on bus %d\n", busid);
            break;
        default:
    //        printf("USB event: UNKNOWN (event ID: %d) on bus %d\n", event, busid);
            break;
    }
}
