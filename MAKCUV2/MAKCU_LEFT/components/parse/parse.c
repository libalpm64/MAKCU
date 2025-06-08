#include "parse.h"

DeviceInfo device_info = {0};
EndpointDescriptor endpoint_descriptors[MAX_ENDPOINTS] = {0};
esp_timer_handle_t button_timer_handle = NULL;



bool add_usage(PendingUsages *pending, uint16_t usage) {
    if (pending->usage_count >= pending->max_usages) {
        if (logger && logger->current_level >= ERROR) {
            const char *error_msg = "Exceeded maximum number of usages";
            log_message(ERROR, __func__, (const uint8_t *)error_msg, strlen(error_msg));
        }
        return false;
    }

    pending->usages[pending->usage_count++] = usage;

    if (logger && logger->current_level >= DEBUG) {
        char debug_message[50];
        snprintf(debug_message, sizeof(debug_message), "Added usage 0x%04X to PendingUsages", usage);
        log_message(DEBUG, __func__, (const uint8_t *)debug_message, strlen(debug_message));
    }
    return true;
}


bool add_usage_range(PendingUsages *pending, uint16_t usage_min, uint16_t usage_max) {
    if (usage_max < usage_min) {
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__, (const uint8_t *)"Invalid Usage Range: min > max", 35);
        }
        return false;
    }

    for (uint16_t u = usage_min; u <= usage_max; u++) {
        if (!add_usage(pending, u)) {
            return false;
        }
    }

    if (logger && logger->current_level >= DEBUG) {
        char debug_message[70];
        snprintf(debug_message, sizeof(debug_message), "Added range 0x%04X to 0x%04X to PendingUsages", usage_min, usage_max);
        log_message(DEBUG, __func__, (const uint8_t *)debug_message, strlen(debug_message));
    }
    return true;
}

uint32_t extract_bits(const uint8_t *data, int bit_offset, int bit_size, uint16_t report_size) {
    if (bit_size <= 0 || bit_size > 32) {
        if (logger && logger->current_level >= ERROR) {
            char error_message[50];
            snprintf(error_message, sizeof(error_message), "Invalid bit size %d", bit_size);
            log_message(ERROR, __func__, (const uint8_t *)error_message, strlen(error_message));
        }
        return 0;
    }

    int byte_offset = bit_offset / 8;
    int start_bit = bit_offset % 8;
    uint32_t value = 0;

    for (int i = 0; i < bit_size; i++)
    {
        if (byte_offset >= report_size)
        {
            if (logger && logger->current_level >= ERROR)
            {
                log_message(ERROR, __func__, (const uint8_t *)"Bit extraction exceeds report bounds", 39);
            }
            return 0;
        }

        int current_bit = (data[byte_offset] >> start_bit) & 0x01;
        value |= (current_bit << i);

        start_bit++;
        if (start_bit >= 8)
        {
            start_bit = 0;
            byte_offset++;
        }
    }

    return value;
}

int32_t extract_bits_signed(const uint8_t *data, int bit_offset, int bit_size, uint16_t report_size, const EndpointDescriptor *endpoint) {
    if (bit_size <= 0 || bit_size > 32) {
        if (logger && logger->current_level >= ERROR) {
            char error_message[50];
            snprintf(error_message, sizeof(error_message), "Invalid bit size %d", bit_size);
            log_message(ERROR, __func__, (const uint8_t *)error_message, strlen(error_message));
        }
        return 0;
    }

    if (endpoint->has_report_id) {
        bit_offset += 8;
    }

    uint32_t unsigned_value = extract_bits(data, bit_offset, bit_size, report_size);

    if (bit_size == 32) {
        return (int32_t)unsigned_value;
    }

 if (unsigned_value & (1U << (bit_size - 1))) {
    unsigned_value |= (~0U) << bit_size;
}

if (logger && logger->current_level >= DEBUG) {
    char debug_message[100];
    snprintf(debug_message, sizeof(debug_message),
             "Extracted signed value: 0x%08X from bit_offset: %d, bit_size: %d",
             (unsigned int)unsigned_value, bit_offset, bit_size);
    log_message(DEBUG, __func__, (const uint8_t *)debug_message, strlen(debug_message));
}
return (int32_t)unsigned_value;
}



void set_bits_in_buffer(uint8_t *buffer, uint16_t bit_offset, uint8_t bit_size, uint32_t value, uint16_t buffer_bit_size) {
    if ((bit_offset + bit_size) > buffer_bit_size) {
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__, (const uint8_t *)"Attempting to set bits outside buffer bounds.", 50);
        }
        return;
    }

    for (uint8_t i = 0; i < bit_size; i++) {
        uint16_t current_bit = bit_offset + i;
        uint8_t byte_index = current_bit / 8;
        uint8_t bit_index = current_bit % 8;

        if (value & (1U << i)) {
            buffer[byte_index] |= (1U << bit_index);
        } else {
            buffer[byte_index] &= ~(1U << bit_index);
        }

        if (logger && logger->current_level >= DEBUG) {
            char debug_message[100];
            snprintf(debug_message, sizeof(debug_message),
                     "Set bit at byte %d, bit %d to %lu",
                     byte_index, bit_index, (value >> i) & 0x01);
            log_message(DEBUG, __func__, (const uint8_t *)debug_message, strlen(debug_message));
        }
    }
}


bool initialize_pending_usages(PendingUsages * pending, uint8_t max_usages) {
  pending -> usages = calloc(max_usages, sizeof(uint16_t));
  if (!pending -> usages) return false;
  pending -> usage_count = 0;
  pending -> usage_min = 0;
  pending -> max_usages = max_usages;
  pending -> usage_page = 0;
  return true;
}

void free_pending_usages(PendingUsages * pending) {
  free(pending -> usages);
  pending -> usages = NULL;
  pending -> usage_count = 0;
  pending -> usage_min = 0;
  pending -> max_usages = 0;
}

const char * get_input_flags(uint8_t flags) {
  static char buffer[256];
  buffer[0] = '\0';

  if (flags & 0x01) strcat(buffer, "Const, ");
  else strcat(buffer, "Data, ");

  if (flags & 0x02) strcat(buffer, "Var, ");
  else strcat(buffer, "Arr, ");

  if (flags & 0x04) strcat(buffer, "Rel, ");
  else strcat(buffer, "Abs, ");

  if (flags & 0x08) strcat(buffer, "Wrap, ");
  else strcat(buffer, "No Wrap, ");

  if (flags & 0x10) strcat(buffer, "Nonlinear, ");
  else strcat(buffer, "Linear, ");

  if (flags & 0x20) strcat(buffer, "No Preferred State, ");
  else strcat(buffer, "Preferred State, ");

  if (flags & 0x40) strcat(buffer, "Null State, ");
  else strcat(buffer, "No Null Position, ");

  if (flags & 0x80) strcat(buffer, "Buffered Bytes");
  else strcat(buffer, "No Buffered Bytes");

  size_t len = strlen(buffer);
  if (len >= 2 && buffer[len - 2] == ',') {
    buffer[len - 2] = '\0';
  }

  return buffer;
}

void log_input_flags(uint8_t flags) {
    const char *flags_str = get_input_flags(flags);

    if (logger && logger->current_level >= DEBUG) {
        char debug_message[300];
        snprintf(debug_message, sizeof(debug_message), "Input Flags: %s", flags_str);
        log_message(DEBUG, __func__, (const uint8_t *)debug_message, strlen(debug_message));
    }
}


bool read_descriptor_data(const uint8_t *report_desc,
                          uint16_t length,
                          uint16_t *index,
                          uint8_t size,
                          int32_t *data)
{
    // At entry, (*index) points to the first data byte (already advanced past the prefix).
    // We'll read `size` bytes (with HID-specific meaning: 1=1 byte, 2=2 bytes, 3 or 4=4 bytes, etc.).

    // Zero out data first
    *data = 0;

    if (size == 0) {
        // 0 = no payload
        return true;
    }
    else if (size == 1) {
        if ((*index + 1) > length) {
            goto malformed;
        }
        // 1-byte payload
        *data = (int8_t)report_desc[*index];
        (*index)++;
        return true;
    }
    else if (size == 2) {
        if ((*index + 2) > length) {
            goto malformed;
        }
        // 2-byte payload (little-endian)
        uint8_t low  = report_desc[*index];
        uint8_t high = report_desc[*index + 1];
        *data = (int16_t)((high << 8) | low);
        (*index) += 2;
        return true;
    }
    else if (size == 3) {
        // In HID usage, "size == 3" often means a 4-byte payload (long item).
        // Some devices do 3 actual bytes, others do 4. The official HID spec
        // for short items doesn't strictly define a 3-byte payload. Often:
        //   - size=3 => read 4 bytes.
        if ((*index + 4) > length) {
            goto malformed;
        }
        uint8_t b0 = report_desc[*index + 0];
        uint8_t b1 = report_desc[*index + 1];
        uint8_t b2 = report_desc[*index + 2];
        uint8_t b3 = report_desc[*index + 3];
        *data = (int32_t)((b3 << 24) | (b2 << 16) | (b1 <<  8) | b0);
        (*index) += 4; 
        return true;
    }

malformed:
    if (logger && logger->current_level >= WARNING) {
        char warning_message[80];
        snprintf(warning_message, sizeof(warning_message),
                 "Malformed descriptor at index %u (size=%u).", *index, size);
        log_message(WARNING, __func__, (const uint8_t *)warning_message, strlen(warning_message));
    }
    return false;
}



void update_report_id(ParsingContext *current_context, EndpointDescriptor *endpoint, uint8_t report_id) {
    if (current_context == NULL) {
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__, (const uint8_t *)"current_context is NULL", strlen("current_context is NULL"));
        }
        return;
    }

    if (endpoint == NULL) {
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__, (const uint8_t *)"endpoint is NULL", strlen("endpoint is NULL"));
        }
        return;
    }

    current_context->report_id = report_id;
    endpoint->report_id = report_id;
    endpoint->has_report_id = (report_id != DEFAULT_REPORT_ID);

    if (logger && logger->current_level >= DEBUG) {
        char log_message_buffer[100];
        snprintf(log_message_buffer, sizeof(log_message_buffer),
                 "Updated Report ID to: 0x%02X", report_id);
        log_message(DEBUG, __func__, (const uint8_t *)log_message_buffer, strlen(log_message_buffer));
    }
}


bool parse_hid_report(EndpointDescriptor *endpoint,
                      const uint8_t *report_desc,
                      uint16_t length)
{
    // Basic init
    bool mouse_report_found = false;
    bool should_exit = false;
    endpoint->is_mouse = false;
    endpoint->has_report_id = false;

    if (logger && logger->current_level >= INFO) {
        char info_message[100];
        snprintf(info_message, sizeof(info_message),
                 "Parsing HID report descriptor for Endpoint IN: 0x%02X, OUT: 0x%02X.",
                 endpoint->in_endpoint, endpoint->out_endpoint);
        log_message(INFO, __func__, (const uint8_t *)info_message, strlen(info_message));
    }

    // Allocate memory for MouseReportData if needed
    if (endpoint->mouse_report_data == NULL) {
        endpoint->mouse_report_data = (MouseReportData *)calloc(1, sizeof(MouseReportData));
        if (!endpoint->mouse_report_data) {
            if (logger && logger->current_level >= ERROR) {
                log_message(ERROR, __func__, 
                            (const uint8_t *)"Memory allocation failed for MouseReportData.", 
                            strlen("Memory allocation failed for MouseReportData."));
            }
            return false;
        }
    }

    // Prepare the parsing context stack, etc.
    ParsingContext context_stack[MAX_COLLECTION_DEPTH] = {0};
    int context_stack_index = 0;
    ParsingContext *current_context = &context_stack[0];
    uint16_t bit_index = 0; // keep track of bits assigned to items

    // We'll also have a 'pending_usages' structure
    PendingUsages pending_usages = {0};
    if (!initialize_pending_usages(&pending_usages, MAX_USAGES)) {
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__, 
                        (const uint8_t *)"Failed to initialize PendingUsages.", 
                        strlen("Failed to initialize PendingUsages."));
        }
        goto cleanup;
    }

    uint16_t i = 0; // our main index into report_desc
    while ((i < length) && (!should_exit)) {

        // 1) Check we have at least 1 byte left for the item prefix
        if (i >= length) {
            break;
        }

        // 2) Read the item prefix from the descriptor
        uint8_t prefix = report_desc[i];
        i += 1; // consume that prefix byte

        // 3) Decode type/tag/size from prefix
        ItemType item_type = (ItemType)((prefix >> 2) & 0x03);
        uint8_t tag_value = (prefix >> 4) & 0x0F;
        uint8_t size     =  prefix       & 0x03;

        // 4) Fetch the payload data for this item
        int32_t data = 0;
        if (!read_descriptor_data(report_desc, length, &i, size, &data)) {
            if (logger && logger->current_level >= ERROR) {
                log_message(ERROR, __func__, 
                            (const uint8_t *)"Descriptor data read failed.", 
                            strlen("Descriptor data read failed."));
            }
            goto cleanup;
        }

        // 5) [Optional] debug logging:
        if (logger && logger->current_level >= DEBUG) {
            char debug_message[128];
            snprintf(debug_message, sizeof(debug_message),
                     "Processing Item: Type=0x%02X, Tag=0x%02X, Data=0x%08X",
                     (unsigned int)item_type,
                     (unsigned int)tag_value,
                     (unsigned int)data);
            log_message(DEBUG, __func__, (const uint8_t *)debug_message, strlen(debug_message));
        }

        // 6) Now handle the item
        switch (item_type) {

            case ITEM_TYPE_MAIN:
                if (!process_main_item(endpoint,
                                       endpoint->mouse_report_data,
                                       &pending_usages,
                                       (MainItemTag)tag_value,
                                       data,
                                       context_stack,
                                       &context_stack_index,
                                       &bit_index,
                                       current_context,
                                       &mouse_report_found,
                                       &should_exit)) {
                    // process_main_item returned false => error
                    if (logger && logger->current_level >= ERROR) {
                        char error_message[60];
                        snprintf(error_message, sizeof(error_message),
                                 "Failed to process MAIN item at index %d.", i);
                        log_message(ERROR, __func__, 
                                    (const uint8_t *)error_message, strlen(error_message));
                    }
                    goto cleanup;
                }
                // current_context might have changed if we pushed/popped collection
                current_context = &context_stack[context_stack_index];
                break;

            case ITEM_TYPE_GLOBAL:
                // e.g. if we have usage page, report size, etc.
                process_global_item(current_context, endpoint, (GlobalItemTag)tag_value, data);
                break;

            case ITEM_TYPE_LOCAL:
                // e.g. if we have usage, usage min/max, etc.
                process_local_item(&pending_usages, current_context, (LocalItemTag)tag_value, data);
                break;

            case ITEM_TYPE_RESERVED:
            default:
                if (logger && logger->current_level >= WARNING) {
                    log_message(WARNING, __func__,
                                (const uint8_t *)"Encountered reserved/unknown item type.",
                                strlen("Encountered reserved/unknown item type."));
                }
                break;
        }
    }

    // If we get here, either we ran out of bytes or should_exit was set
    if (!mouse_report_found) {
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__,
                        (const uint8_t *)"Mouse Report Descriptor not found for this endpoint.",
                        strlen("Mouse Report Descriptor not found for this endpoint."));
        }
        goto cleanup;
    }
    else {
        // Possibly finalize the parse, e.g. set endpoint->mouse_report_data->mouse_urb_report_size
        // ...
        if (logger && logger->current_level >= INFO) {
            log_message(INFO, __func__,
                        (const uint8_t *)"Successfully parsed HID Mouse Report.",
                        strlen("Successfully parsed HID Mouse Report."));
        }
    }

    free_pending_usages(&pending_usages);
    return true;

cleanup:
    if (endpoint->mouse_report_data) {
        free(endpoint->mouse_report_data);
        endpoint->mouse_report_data = NULL;
    }
    free_pending_usages(&pending_usages);
    return false;
}




bool push_context(ParsingContext *stack, int *index, int max_depth, const ParsingContext *current_context) {
    if (*index >= max_depth - 1) {
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__, (const uint8_t *)"Context stack overflow", 25);
        }
        return false;
    }

    (*index)++;
    stack[*index] = *current_context;
    return true;
}

bool pop_context(ParsingContext *stack, int *index) {
    if (*index <= 0) {
        if (logger && logger->current_level >= WARNING) {
            log_message(WARNING, __func__, (const uint8_t *)"Context stack underflow", 25);
        }
        return false;
    }

    (*index)--;
    return true;
}

void handle_input_item(EndpointDescriptor *endpoint, MouseReportData *mouse_report_data, PendingUsages *pending_usages,
                       uint8_t input_flags, ParsingContext *current_context, uint16_t *bit_index) {
    if (current_context->in_mouse_collection) {
        if (logger && logger->current_level >= DEBUG) {
        char log_message_buffer[85];
        snprintf(log_message_buffer, sizeof(log_message_buffer),
                 "Found Main Item: Input within Mouse Collection.");
        log_message(DEBUG, __func__, (const uint8_t *)log_message_buffer, strlen(log_message_buffer));
        
        snprintf(log_message_buffer, sizeof(log_message_buffer),
                 "Current Report Size: %d, Report Count: %d before processing input",
                 current_context->report_size, current_context->report_count);
        log_message(DEBUG, __func__, (const uint8_t *)log_message_buffer, strlen(log_message_buffer));
        }

        if (current_context->report_size > 0 && current_context->report_count > 0) {
            process_input_item(endpoint, mouse_report_data, pending_usages, input_flags, current_context,
                               bit_index, current_context->report_size, current_context->report_count);
        } else if (logger && logger->current_level >= DEBUG) {
            char log_message_buffer[80];
            snprintf(log_message_buffer, sizeof(log_message_buffer),
                     "Skipping Input with zero report size or count within Mouse Collection.");
            log_message(DEBUG, __func__, (const uint8_t *)log_message_buffer, strlen(log_message_buffer));
        } else {
            if (logger && logger->current_level >= DEBUG) {
                char log_message_buffer[62];
                snprintf(log_message_buffer, sizeof(log_message_buffer),
                         "Found Main Item: Input outside Mouse Collection. Skipping.");
                log_message(DEBUG, __func__, (const uint8_t *)log_message_buffer, strlen(log_message_buffer));
            }

            if (current_context->report_size > 0 && current_context->report_count > 0)
            {
                uint16_t total_bits = current_context->report_size * current_context->report_count;
                *bit_index += total_bits;

                if (logger && logger->current_level >= DEBUG)
                {
                    char log_message_buffer[60];
                    snprintf(log_message_buffer, sizeof(log_message_buffer),
                             "Skipping Input Item, updating bit_index by %d bits.", total_bits);
                    log_message(DEBUG, __func__, (const uint8_t *)log_message_buffer, strlen(log_message_buffer));
                }
            }
            else if (logger && logger->current_level >= DEBUG)
            {
                char log_message_buffer[65];
                snprintf(log_message_buffer, sizeof(log_message_buffer),
                         "Skipping Input Item due to invalid report size or count.");
                log_message(DEBUG, __func__, (const uint8_t *)log_message_buffer, strlen(log_message_buffer));
            }
        }
    }
}

bool process_main_item(EndpointDescriptor *endpoint, MouseReportData *mouse_report_data, PendingUsages *pending_usages,
                       MainItemTag tag, int32_t data, ParsingContext *context_stack, int *context_stack_index,
                       uint16_t *bit_index, ParsingContext *current_context,
                       bool *mouse_report_found, bool *should_exit) {
    switch (tag) {
        case MAIN_ITEM_COLLECTION:
            if (!push_context(context_stack, context_stack_index, MAX_COLLECTION_DEPTH, current_context)) {
                return false;
            }
            ParsingContext *new_context = &context_stack[*context_stack_index];
            new_context->collection_depth++;

            if (pending_usages->usage_count > 0) {
                new_context->usage = pending_usages->usages[--pending_usages->usage_count];
            } else {
                new_context->usage = 0;
            }

            if (new_context->usage_page == USAGE_PAGE_GENERIC_DESKTOP && new_context->usage == USAGE_MOUSE) {
                endpoint->is_mouse = true;
                new_context->in_mouse_collection = true;

                if (logger && logger->current_level >= DEBUG) {
                    char log_message_buffer[128];
                    snprintf(log_message_buffer, sizeof(log_message_buffer),
                             "Entered Mouse Collection with Report ID: 0x%02X",
                             endpoint->report_id);
                    log_message(DEBUG, __func__, (const uint8_t *)log_message_buffer, strlen(log_message_buffer));
                }
            }
            break;

        case MAIN_ITEM_END_COLLECTION:
            if (!pop_context(context_stack, context_stack_index))
            {
                if (logger && logger->current_level >= WARNING)
                {
                    log_message(WARNING, __func__,
                                (const uint8_t *)"Unbalanced End Collection.", 26);
                }
                return false;
            }

            ParsingContext *exiting_context = &context_stack[*context_stack_index + 1];

            // Check if exiting the mouse collection
            if (exiting_context->in_mouse_collection)
            {
                // Perform critical assignments outside the debug condition
                *mouse_report_found = true;
                *should_exit = true;
                mouse_report_data->mouse_report_id = endpoint->report_id;

                mouse_report_data->mouse_urb_report_size = (*bit_index + 7) / 8;


                // Log the exit actions conditionally
                if (logger && logger->current_level >= DEBUG)
                {
                    char log_message_buffer[100];
                    snprintf(log_message_buffer, sizeof(log_message_buffer), "Exiting Mouse Collection");
                    log_message(DEBUG, __func__, (const uint8_t *)log_message_buffer, strlen(log_message_buffer));

                    snprintf(log_message_buffer, sizeof(log_message_buffer),
                             "Mouse report found and parsing will exit. Report ID set to 0x%02X.",
                             mouse_report_data->mouse_report_id);
                    log_message(DEBUG, __func__, (const uint8_t *)log_message_buffer, strlen(log_message_buffer));
                }
            }
            else
            {
                // Log exiting non-mouse collections conditionally
                if (logger && logger->current_level >= DEBUG)
                {
                    char log_message_buffer[60];
                    snprintf(log_message_buffer, sizeof(log_message_buffer),
                             "Exiting Collection (Usage Page: 0x%04X, Usage: 0x%04X)",
                             exiting_context->usage_page, exiting_context->usage);
                    log_message(DEBUG, __func__, (const uint8_t *)log_message_buffer, strlen(log_message_buffer));
                }
            }
            break;

        case MAIN_ITEM_INPUT:
            handle_input_item(endpoint, mouse_report_data, pending_usages, data, current_context, bit_index);
            break;

        case MAIN_ITEM_OUTPUT:
            process_output_item(bit_index, current_context->report_size, current_context->report_count);
            break;

        case MAIN_ITEM_FEATURE:
            process_feature_item(bit_index, current_context->report_size, current_context->report_count);
            break;

        default:
            if (logger && logger->current_level >= DEBUG) {
                char log_message_buffer[35];
                snprintf(log_message_buffer, sizeof(log_message_buffer), 
                         "Skipping Main Item tag: 0x%X", tag);
                log_message(DEBUG, __func__, (const uint8_t *)log_message_buffer, strlen(log_message_buffer));

                if (current_context->report_size > 0 && current_context->report_count > 0) {
                    uint16_t total_bits = current_context->report_size * current_context->report_count;
                    *bit_index += total_bits;
                    snprintf(log_message_buffer, sizeof(log_message_buffer), 
                             "Updating bit_index by %d bits.", total_bits);
                    log_message(DEBUG, __func__, (const uint8_t *)log_message_buffer, strlen(log_message_buffer));
                } else {
                    log_message(DEBUG, __func__, 
                                (const uint8_t *)"No report size or count, bit_index not updated.", 48);
                }
            }
            break;
    }

    return true;
}

static void log_global_item(GlobalItemTag tag, const char *message, int32_t data) {
    if (logger && logger->current_level >= DEBUG) {
        char log_message_buffer[35];
        snprintf(log_message_buffer, sizeof(log_message_buffer), "%s: Tag: 0x%02X, Data: %" PRId32, message, tag, data);
        log_message(DEBUG, __func__, (const uint8_t *)log_message_buffer, strlen(log_message_buffer));
    }
}

bool process_global_item(ParsingContext *current_context, EndpointDescriptor *endpoint, GlobalItemTag tag, int32_t data) {
    switch (tag) {
        case GLOBAL_ITEM_REPORT_ID:
            update_report_id(current_context, endpoint, (uint8_t)data);
            if (logger && logger->current_level >= DEBUG) {
                char debug_message[50];
                snprintf(debug_message, sizeof(debug_message), 
                         "Found Report ID: 0x%02X (Raw Data: 0x%08X)", (uint8_t)data, (unsigned int)data);
                log_message(DEBUG, __func__, (const uint8_t *)debug_message, strlen(debug_message));
            }
            break;

        case GLOBAL_ITEM_USAGE_PAGE:
            current_context->usage_page = (uint16_t)data;
            log_global_item(tag, "Found Usage Page", data);
            break;

        case GLOBAL_ITEM_REPORT_SIZE:
            current_context->report_size = (uint8_t)data;
            log_global_item(tag, "Found Report Size", data);
            break;

        case GLOBAL_ITEM_REPORT_COUNT:
            current_context->report_count = (uint8_t)data;
            log_global_item(tag, "Found Report Count", data);
            break;

        case GLOBAL_ITEM_LOGICAL_MINIMUM:
            log_global_item(tag, "Found Logical Minimum", data);
            break;

        case GLOBAL_ITEM_LOGICAL_MAXIMUM:
            log_global_item(tag, "Found Logical Maximum", data);
            break;

        default:
            if (logger && logger->current_level >= DEBUG) {
                char unknown_message[69];
                snprintf(unknown_message, sizeof(unknown_message), 
                         "Skipping unknown Global item tag: Tag: 0x%02X, Data: 0x%08X", tag, (unsigned int)data);
                log_message(DEBUG, __func__, (const uint8_t *)unknown_message, strlen(unknown_message));
            }
            break;
        }

    return true;
}


bool process_local_item(PendingUsages *pending_usages, ParsingContext *current_context, LocalItemTag tag, int32_t data) {
    switch (tag) {
    case LOCAL_ITEM_USAGE:
        if (!add_usage(pending_usages, (uint16_t)data)) {
            if (logger && logger->current_level >= ERROR) {
                log_message(ERROR, __func__, 
                            (const uint8_t *)"Failed to add usage", strlen("Failed to add usage"));
            }
            return false;
        }
        current_context->usage = (uint16_t)data;
        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, 
                        (const uint8_t *)"Found Usage", strlen("Found Usage"));
        }
        break;

    case LOCAL_ITEM_USAGE_MINIMUM:
        pending_usages->usage_min = (uint16_t)data;
        pending_usages->usage_count = 0;
        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, 
                        (const uint8_t *)"Found Usage Minimum", strlen("Found Usage Minimum"));
        }
        break;

    case LOCAL_ITEM_USAGE_MAXIMUM:
        if (pending_usages->usage_min == 0) {
            if (logger && logger->current_level >= ERROR) {
                log_message(ERROR, __func__, 
                            (const uint8_t *)"USAGE_MAXIMUM without USAGE_MINIMUM", strlen("USAGE_MAXIMUM without USAGE_MINIMUM"));
            }
            return false;
        }
        if (!add_usage_range(pending_usages, pending_usages->usage_min, (uint16_t)data)) {
            if (logger && logger->current_level >= ERROR) {
                log_message(ERROR, __func__, 
                            (const uint8_t *)"Failed to add usage range", strlen("Failed to add usage range"));
            }
            return false;
        }
        pending_usages->usage_min = 0;
        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, 
                        (const uint8_t *)"Found Usage Maximum", strlen("Found Usage Maximum"));
        }
        break;

    default:
        if (logger && logger->current_level >= WARNING) {
            log_message(WARNING, __func__, 
                        (const uint8_t *)"Unknown Local item tag encountered", strlen("Unknown Local item tag encountered"));
        }
        break;
    }
    return true;
}


const char *get_button_name_enum(MouseButtons button) {
    switch (button) {
        case BUTTON_LEFT: return "BUTTON_LEFT";
        case BUTTON_RIGHT: return "BUTTON_RIGHT";
        case BUTTON_MIDDLE: return "BUTTON_MIDDLE";
        case BUTTON_SIDE1: return "BUTTON_SIDE1";
        case BUTTON_SIDE2: return "BUTTON_SIDE2";
        case BUTTON_6: return "BUTTON_6";
        case BUTTON_7: return "BUTTON_7";
        case BUTTON_8: return "BUTTON_8";
        case BUTTON_9: return "BUTTON_9";
        case BUTTON_10: return "BUTTON_10";
        case BUTTON_11: return "BUTTON_11";
        case BUTTON_12: return "BUTTON_12";
        case BUTTON_13: return "BUTTON_13";
        case BUTTON_14: return "BUTTON_14";
        case BUTTON_15: return "BUTTON_15";
        case BUTTON_16: return "BUTTON_16";
        default: return "UNKNOWN_BUTTON";
    }
}


void assign_button_usage(MouseReportData *mouse_report_data, uint16_t *bit_index, uint8_t size, uint16_t usage) {
    int button_index = usage - BUTTON_LEFT;
    if (button_index >= 0 && button_index <= BUTTON_MAX) {
        mouse_report_data->button_offsets[button_index] = *bit_index;
        mouse_report_data->button_sizes[button_index] = size;

        if (logger && logger->current_level >= INFO) {
            char info_msg[45];
            snprintf(info_msg, sizeof(info_msg),
                     "Assigned %s: Offset %d bits, Size %d bits",
                     get_button_name_enum((MouseButtons)usage),
                     *bit_index, size);
            log_message(INFO, __func__, (const uint8_t *)info_msg, strlen(info_msg));
        }
        *bit_index += size;
    }
}

void assign_axis_usage(MouseReportData *mouse_report_data, uint16_t *bit_index, uint8_t size, uint16_t usage) {
    const char *axis_name = NULL;
    uint16_t offset = *bit_index;
    switch (usage) {
    case USAGE_X_AXIS:
        mouse_report_data->x_offset = offset;
        mouse_report_data->x_size = size;
        axis_name = "X-axis";
        break;

    case USAGE_Y_AXIS:
        mouse_report_data->y_offset = offset;
        mouse_report_data->y_size = size;
        axis_name = "Y-axis";
        break;

    case USAGE_WHEEL:
        mouse_report_data->wheel_offset = offset;
        mouse_report_data->wheel_size = size;
        axis_name = "Wheel";
        break;

    default:
        log_message(DEBUG, __func__,
                    (const uint8_t *)"Unhandled Generic Desktop Usage", strlen("Unhandled Generic Desktop Usage"));
        *bit_index += size;
        return;
    }

    if (logger && logger->current_level >= INFO) {
        char log_message_buffer[50];
        snprintf(log_message_buffer, sizeof(log_message_buffer),
                 "Assigned %s: Offset %d bits, Size %d bits", axis_name, offset, size);
        log_message(INFO, __func__, (const uint8_t *)log_message_buffer, strlen(log_message_buffer));
    }

    *bit_index += size;
}

void assign_consumer_usage(MouseReportData *mouse_report_data, uint16_t *bit_index, uint8_t size, uint16_t usage) {
    const char *consumer_name = NULL;
    uint16_t offset = *bit_index;

    switch (usage) {
    case USAGE_AC_PAN:
        mouse_report_data->pan_offset = offset;
        mouse_report_data->pan_size = size;
        consumer_name = "Pan";
        break;

    case USAGE_AC_TILT:
        mouse_report_data->tilt_offset = offset;
        mouse_report_data->tilt_size = size;
        consumer_name = "Tilt";
        break;

    default:
        log_message(DEBUG, __func__,
                    (const uint8_t *)"Unhandled Consumer Usage", strlen("Unhandled Consumer Usage"));
        *bit_index += size;
        return;
    }

    if (logger && logger->current_level >= INFO) {
        char log_message_buffer[55];
        snprintf(log_message_buffer, sizeof(log_message_buffer),
                 "Assigned %s: Offset %d bits, Size %d bits", consumer_name, offset, size);
        log_message(INFO, __func__, (const uint8_t *)log_message_buffer, strlen(log_message_buffer));
    }

    *bit_index += size;
}

void skip_unknown_usage(uint16_t *bit_index, uint8_t size) {
    if (logger && logger->current_level >= DEBUG) {
        log_message(DEBUG, __func__, 
                    (const uint8_t *)"Skipping Unknown Usage", strlen("Skipping Unknown Usage"));
    }
    *bit_index += size;
}

void process_input_item(EndpointDescriptor *endpoint,
                        MouseReportData *mouse_report_data,
                        PendingUsages *pending_usages,
                        uint8_t input_flags,
                        ParsingContext *context,
                        uint16_t *bit_index,
                        uint8_t current_report_size,
                        uint8_t current_report_count)
{
    // If we’re inside the mouse collection and we have a valid report_count
    if (context->in_mouse_collection && current_report_count > 0)
    {
        // We'll iterate over each "field" (report_count).
        // HID says: if you have fewer usages than fields, you replicate the last usage.
        // If you have more usages than fields, you only apply as many as fit within report_count.
        int usage_index = 0;
        int fields_to_process = current_report_count;

        // If no usages at all, just skip these bits:
        if (pending_usages->usage_count == 0)
        {
            uint16_t total_bits = current_report_size * current_report_count;
            *bit_index += total_bits;

            if (logger && logger->current_level >= DEBUG)
            {
                log_message(DEBUG, __func__,
                            (const uint8_t *)"Skipping Input Item (no usages found)",
                            strlen("Skipping Input Item (no usages found)"));
            }
            return;
        }

        for (int field = 0; field < fields_to_process; field++)
        {
            // If we still have fresh usages left, use them.
            // Otherwise, replicate the last usage in the array. ?????????? sus LOL ??????????
            uint16_t usage = 0;
            if (usage_index < pending_usages->usage_count)
            {
                usage = pending_usages->usages[usage_index++];
            }
            else
            {
                usage = pending_usages->usages[pending_usages->usage_count - 1];
            }

            switch (context->usage_page)
            {
                case USAGE_PAGE_BUTTON:
                    assign_button_usage(mouse_report_data, bit_index, current_report_size, usage);
                    break;

                case USAGE_PAGE_GENERIC_DESKTOP:
                    assign_axis_usage(mouse_report_data, bit_index, current_report_size, usage);
                    break;

                case USAGE_PAGE_CONSUMER:
                    assign_consumer_usage(mouse_report_data, bit_index, current_report_size, usage);
                    break;

                default:
                    skip_unknown_usage(bit_index, current_report_size);
                    break;
            }
        }

        // Once we’ve assigned usages for all fields, clear them
        pending_usages->usage_count = 0;
    }
    else
    {
        // Not in mouse collection OR no valid report_count
        // Just skip the bits so we don’t mess up future offsets
        uint16_t total_bits = current_report_size * current_report_count;
        *bit_index += total_bits;

        if (logger && logger->current_level >= DEBUG)
        {
            log_message(DEBUG, __func__,
                        (const uint8_t *)"Skipping Input Item",
                        strlen("Skipping Input Item"));
        }
    }
}


void process_item(uint16_t *bit_index, uint8_t report_size, uint8_t report_count, const char *item_type) {
    if (report_size > 0 && report_count > 0) {
        uint16_t total_bits = report_size * report_count;
        *bit_index += total_bits;

        if (logger && logger->current_level >= DEBUG) {
            char log_message_buffer[70];
            snprintf(log_message_buffer, sizeof(log_message_buffer),
                     "Skipping %d bits for %s Item (Report Size: %d, Report Count: %d).",
                     total_bits, item_type, report_size, report_count);
            log_message(DEBUG, __func__, (const uint8_t *)log_message_buffer, strlen(log_message_buffer));
        }
    } else {
        if (logger && logger->current_level >= WARNING) {
            char log_message_buffer[90];
            snprintf(log_message_buffer, sizeof(log_message_buffer),
                     "%s Item has invalid Report Size (%d) or Report Count (%d). Bit index not updated.",
                     item_type, report_size, report_count);
            log_message(WARNING, __func__, (const uint8_t *)log_message_buffer, strlen(log_message_buffer));
        }
    }
}

void process_output_item(uint16_t *bit_index, uint8_t current_report_size, uint8_t current_report_count) {
    process_item(bit_index, current_report_size, current_report_count, "Output");
}

void process_feature_item(uint16_t *bit_index, uint8_t current_report_size, uint8_t current_report_count) {
    process_item(bit_index, current_report_size, current_report_count, "Feature");
}

void log_button_info(const MouseReportData *mouse_report_data) {
    if (logger && logger->current_level >= INFO) {
        log_message(INFO, __func__, (const uint8_t *)"  Buttons:", 12);
        for (int i = 1; i <= BUTTON_MAX; i++) {
            if (mouse_report_data->button_sizes[i] > 0) {
                char info_message[45];
                snprintf(info_message, sizeof(info_message),
                         "    Button %d: Offset %d, Size %d bits",
                         i, mouse_report_data->button_offsets[i], mouse_report_data->button_sizes[i]);
                log_message(INFO, __func__, (const uint8_t *)info_message, strlen(info_message));
            }
        }
    }
}

void log_axis_info(const MouseReportData *mouse_report_data) {
    if (logger && logger->current_level >= INFO) {
        if (mouse_report_data->x_size > 0) {
            char info_message[40];
            snprintf(info_message, sizeof(info_message),
                     "  X-axis: Offset %d, Size %d bits",
                     mouse_report_data->x_offset, mouse_report_data->x_size);
            log_message(INFO, __func__, (const uint8_t *)info_message, strlen(info_message));
        }
        if (mouse_report_data->y_size > 0) {
            char info_message[40];
            snprintf(info_message, sizeof(info_message),
                     "  Y-axis: Offset %d, Size %d bits",
                     mouse_report_data->y_offset, mouse_report_data->y_size);
            log_message(INFO, __func__, (const uint8_t *)info_message, strlen(info_message));
        }
        if (mouse_report_data->wheel_size > 0) {
            char info_message[40];
            snprintf(info_message, sizeof(info_message),
                     "  Wheel: Offset %d, Size %d bits",
                     mouse_report_data->wheel_offset, mouse_report_data->wheel_size);
            log_message(INFO, __func__, (const uint8_t *)info_message, strlen(info_message));
        }
        if (mouse_report_data->pan_size > 0) {
            char info_message[35];
            snprintf(info_message, sizeof(info_message),
                     "  Pan: Offset %d, Size %d bits",
                     mouse_report_data->pan_offset, mouse_report_data->pan_size);
            log_message(INFO, __func__, (const uint8_t *)info_message, strlen(info_message));
        }
        if (mouse_report_data->tilt_size > 0) {
            char info_message[40];
            snprintf(info_message, sizeof(info_message),
                     "  Tilt: Offset %d, Size %d bits",
                     mouse_report_data->tilt_offset, mouse_report_data->tilt_size);
            log_message(INFO, __func__, (const uint8_t *)info_message, strlen(info_message));
        }
    }
}

void log_report_id(const EndpointDescriptor *endpoint) {
    if (endpoint->is_mouse) {
        char info_message[35];
        snprintf(info_message, sizeof(info_message),
                 "Report ID Present: %s (0x%02X)",
                 endpoint->report_id != 0x00 ? "Yes" : "No", endpoint->report_id);
        log_message(INFO, __func__, (const uint8_t *)info_message, strlen(info_message));
    } else {
        log_message(INFO, __func__, (const uint8_t *)"Report ID Present: No", 24);
    }
}

bool finalize_parse(EndpointDescriptor *endpoint) {
    if (endpoint == NULL) {
        log_message(ERROR, __func__, (const uint8_t *)"Invalid EndpointDescriptor", 30);
        return false;
    }

    if (endpoint->mouse_report_data == NULL) {
        log_message(ERROR, __func__, (const uint8_t *)"MouseReportData is NULL", 27);
        return false;
    }

    MouseReportData *mouse_report_data = endpoint->mouse_report_data;

    if (logger && logger->current_level >= INFO) {
        char info_message[55];
        snprintf(info_message, sizeof(info_message),
                 "Report layout for Endpoint IN: 0x%02X, OUT: 0x%02X",
                 endpoint->in_endpoint, endpoint->out_endpoint);
        log_message(INFO, __func__, (const uint8_t *)info_message, strlen(info_message));

        log_button_info(mouse_report_data);
        log_axis_info(mouse_report_data);
        log_report_id(endpoint);
    }

    return true;
}


void log_usage_info(const char *category, const char *usage_name, uint16_t usage) {
    if (logger && logger->current_level >= INFO) {
        char info_message[30];
        snprintf(info_message, sizeof(info_message),
                 "%s Usage: %s (0x%04X)", category, usage_name, usage);
        log_message(INFO, __func__, (const uint8_t *)info_message, strlen(info_message));
    }
}

void print_mouse_report_summary(const EndpointDescriptor *endpoint) {
    if (endpoint == NULL) {
        log_message(ERROR, __func__, (const uint8_t *)"Endpoint is NULL", 17);
        return;
    }

    if (!endpoint->is_mouse) {
        // Skip non-mouse endpoints
        if (logger && logger->current_level >= DEBUG) {
            log_message(DEBUG, __func__, (const uint8_t *)"Endpoint is not associated with a mouse. Skipping.", 51);
        }
        return;
    }

    const MouseReportData *report_data = endpoint->mouse_report_data;
    if (report_data == NULL) {
        log_message(ERROR, __func__, (const uint8_t *)"Mouse report data is NULL for this endpoint.", 44);
        return;
    }

    log_message(INFO, __func__, (const uint8_t *)"=== Mouse Report Summary ===", 29);

    // Log button and axis information
    log_button_info(report_data);
    log_axis_info(report_data);

    // Log endpoint details
    if (logger && logger->current_level >= INFO) {
        char info_message[100]; // Adjust size as needed
        snprintf(info_message, sizeof(info_message),
                 "Endpoints:\n"
                 "  IN Endpoint: 0x%02X\n"
                 "  OUT Endpoint: 0x%02X\n"
                 "  Report ID: 0x%02X\n",
                 endpoint->in_endpoint,
                 endpoint->out_endpoint,
                 endpoint->report_id);
        log_message(INFO, __func__, (const uint8_t *)info_message, strlen(info_message));
    }
}

void log_mouse_report_data(EndpointDescriptor *endpoint_descriptors, int num_endpoints) {
    bool any_mouse_found = false;

    // Wrap all detailed logging within INFO level check
    if (logger && logger->current_level >= INFO) {
        // Log the header
        const char *header = "\n\n********** MOUSE REPORT SUMMARY **********\n\n";
        log_message(INFO, __func__, (const uint8_t *)header, strlen(header));

        // First Pass: Log detailed mouse report data
        for (int i = 0; i < num_endpoints; i++) {
            EndpointDescriptor *endpoint = &endpoint_descriptors[i];

            if (endpoint->is_mouse && endpoint->mouse_report_data != NULL) {
                any_mouse_found = true;
                MouseReportData *data = endpoint->mouse_report_data;

                // Log Endpoint Header
                char endpoint_header[45];
                int header_length = snprintf(endpoint_header, sizeof(endpoint_header),
                                             "Endpoint %d - Detailed Mouse Report:", i);
                if (header_length > 0 && header_length < (int)sizeof(endpoint_header)) {
                    log_message(INFO, __func__, (const uint8_t *)endpoint_header, (size_t)header_length);
                }

                // Log Button Details
                for (int j = 0; j <= BUTTON_MAX; j++) {
                    if (data->button_sizes[j] > 0) {
                        char button_info[60];
                        int button_length = snprintf(button_info, sizeof(button_info),
                                                     "  Button %d: Offset %d bits, Size %d bits, Locked: %s",
                                                     j,
                                                     data->button_offsets[j],
                                                     data->button_sizes[j],
                                                     data->button_locks[j] ? "Yes" : "No");
                        if (button_length > 0 && button_length < (int)sizeof(button_info)) {
                            log_message(INFO, __func__, (const uint8_t *)button_info, (size_t)button_length);
                        }
                    }
                }

                // Define an array of axes with their names and corresponding data
                struct {
                    const char *name;
                    int offset;
                    int size;
                } axes[] = {
                    {"X", data->x_offset, data->x_size},
                    {"Y", data->y_offset, data->y_size},
                    {"Wheel", data->wheel_offset, data->wheel_size},
                    {"Pan", data->pan_offset, data->pan_size},
                    {"Tilt", data->tilt_offset, data->tilt_size}
                };

                // Log Axis Details
                for (size_t a = 0; a < sizeof(axes)/sizeof(axes[0]); a++) {
                    if (axes[a].size > 0) {
                        char axis_info[64];
                        int axis_length = snprintf(axis_info, sizeof(axis_info),
                                                   "  %s-axis: Offset %d bits, Size %d bits",
                                                   axes[a].name,
                                                   axes[a].offset,
                                                   axes[a].size);
                        if (axis_length > 0 && axis_length < (int)sizeof(axis_info)) {
                            log_message(INFO, __func__, (const uint8_t *)axis_info, (size_t)axis_length);
                        }
                    }
                }

                // Log Endpoint Detailed Information
                char detailed_info[80];
                int detailed_length = snprintf(detailed_info, sizeof(detailed_info),
                                               "  IN 0x%02X, OUT 0x%02X; Mouse Report Size: %d bytes; Report ID: 0x%02X",
                                               endpoint->in_endpoint,
                                               endpoint->out_endpoint,
                                               data->mouse_urb_report_size,
                                               data->mouse_report_id);
                if (detailed_length > 0 && detailed_length < (int)sizeof(detailed_info)) {
                    log_message(INFO, __func__, (const uint8_t *)detailed_info, (size_t)detailed_length);
                }


                const char *separator = "----------------------------------------";
                log_message(INFO, __func__, (const uint8_t *)separator, strlen(separator));
            }
        }


        const char *summary_header = "********** ENDPOINT SUMMARY **********\n";
        log_message(INFO, __func__, (const uint8_t *)summary_header, strlen(summary_header));

        for (int i = 0; i < num_endpoints; i++) {
            EndpointDescriptor *endpoint = &endpoint_descriptors[i];
            char summary_info[45];
            int summary_length = snprintf(summary_info, sizeof(summary_info),
                                          "Endpoint %d - is_mouse: %s, IN 0x%02X, OUT 0x%02X",
                                          i,
                                          endpoint->is_mouse ? "Yes" : "No",
                                          endpoint->in_endpoint,
                                          endpoint->out_endpoint);
            if (summary_length > 0 && summary_length < (int)sizeof(summary_info)) {
                log_message(INFO, __func__, (const uint8_t *)summary_info, (size_t)summary_length);
            }
        }

        const char *final_separator = "========================================\n";
        log_message(INFO, __func__, (const uint8_t *)final_separator, strlen(final_separator));
    }

    if (!any_mouse_found && logger->current_level >= DEBUG)
    {
        const char *no_mouse = "No mouse endpoints found.";
        log_message(DEBUG, __func__, (const uint8_t *)no_mouse, strlen(no_mouse));
    }
}