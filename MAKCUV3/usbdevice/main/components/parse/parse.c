#define DEBUG
// #define DEBUG_KEYBOARD // Comment out to disable keyboard logs

#include "parse.h"
#include <stdlib.h>
#include <string.h>

// Global Variables
DeviceInfo device_info = { 0 };
EndpointDescriptor endpoint_descriptors[MAX_ENDPOINTS] = { 0 };
static GlobalState global_state_stack[MAX_GLOBAL_PUSH_DEPTH];
static int global_state_stack_index = 0;

// Helper: Create & Initialize Context Stack
ParsingContext *create_context_stack(void)
{
    ParsingContext *stack = malloc(MAX_COLLECTION_DEPTH * sizeof(ParsingContext));
    if (stack) {
        memset(stack, 0, MAX_COLLECTION_DEPTH * sizeof(ParsingContext));
    } else {
#ifdef DEBUG
        ESP_LOGE("PARSE", "Failed to allocate memory for context_stack");
#endif
    }
    return stack;
}

// Helper: Skip Constant Item
static inline void skip_constant_item(size_t *bit_index, uint8_t report_size, uint8_t report_count, const char *item_type)
{
    size_t total_bits = report_size * report_count;
    *bit_index += total_bits;
#ifdef DEBUG
    ESP_LOGI("PARSE", "%s Item marked constant; skipping custom assignment", item_type);
#endif
}

// Inline Helper Functions
static inline bool check_bounds(size_t index, size_t required, size_t length)
{
    return ((uint32_t)index + required) <= length;
}

static inline bool check_bit_bounds(size_t bit_offset, uint8_t bit_size, size_t report_length_bytes)
{
    return ((uint32_t)bit_offset + bit_size) <= ((uint32_t)report_length_bytes * 8);
}

// Item Flag Check Helpers
static inline bool is_item_constant(uint8_t flags)
{
    return (flags & 0x01) != 0;
}

static inline bool is_item_variable(uint8_t flags)
{
    return (flags & 0x02) != 0;
}

static inline bool is_item_array(uint8_t flags)
{
    return (flags & 0x02) == 0;
}

// Helper Function: sign_extend()
static inline int32_t sign_extend(uint32_t value, uint8_t size)
{
    if (size == DESCRIPTOR_SIZE_8) {
        return (int32_t)((int8_t)(value & 0xFF));
    } else if (size == DESCRIPTOR_SIZE_16) {
        return (int32_t)((int16_t)(value & 0xFFFF));
    } else if (size == DESCRIPTOR_SIZE_32) {
        return (int32_t)value;
    }
    return (int32_t)value;
}

// Read Descriptor Data
bool read_descriptor_data(const uint8_t *report_desc,
                          size_t length,
                          size_t *index,
                          uint8_t size,
                          int32_t *data)
{
    *data = 0;
    if (size == 0)
        return true;
    if (size == DESCRIPTOR_SIZE_8) {
        if (!check_bounds(*index, 1, length))
            return false;
        uint8_t val = report_desc[*index];
        *data = val;
        (*index)++;
        return true;
    } else if (size == DESCRIPTOR_SIZE_16) {
        if (!check_bounds(*index, 2, length))
            return false;
        size_t raw = report_desc[*index] | (report_desc[*index + 1] << 8);
        *data = raw;
        (*index) += 2;
        return true;
    } else if (size == DESCRIPTOR_SIZE_32) {
        if (!check_bounds(*index, 4, length))
            return false;
        uint32_t raw = report_desc[*index] |
                       (report_desc[*index + 1] << 8) |
                       (report_desc[*index + 2] << 16) |
                       (report_desc[*index + 3] << 24);
        *data = raw;
        (*index) += 4;
        return true;
    }
    return false;
}

// Bit Extraction Functions
uint32_t extract_bits(const uint8_t *data, int bit_offset, int bit_size, size_t report_length)
{
    if (bit_size <= 0 || bit_size > 32)
        return 0;
    if (!check_bit_bounds(bit_offset, bit_size, report_length))
        return 0;
    uint32_t value = 0;
    for (int i = 0; i < bit_size; i++) {
        int current_bit_pos = bit_offset + i;
        int byte_index = current_bit_pos / 8;
        int bit_in_byte = current_bit_pos % 8;
        int bit_val = (data[byte_index] >> bit_in_byte) & 0x01;
        value |= (bit_val << i);
    }
    return value;
}

void set_bits_in_buffer(uint8_t *buffer, size_t bit_offset, uint8_t bit_size, uint32_t value, size_t buffer_bit_size)
{
    size_t start_byte = bit_offset / 8;
    size_t end_byte = (bit_offset + bit_size + 7) / 8;
    if (!check_bounds(start_byte, end_byte - start_byte, buffer_bit_size / 8))
        return;
    for (uint8_t i = 0; i < bit_size; i++) {
        size_t current_bit = bit_offset + i;
        uint8_t byte_index = current_bit / 8;
        uint8_t bit_index = current_bit % 8;
        if (value & (1U << i))
            buffer[byte_index] |= (1U << bit_index);
        else
            buffer[byte_index] &= ~(1U << bit_index);
    }
}

int32_t extract_bits_signed(const uint8_t *data,
                            int bit_offset,
                            int bit_size,
                            size_t report_size,
                            int32_t logical_min,
                            const EndpointDescriptor *endpoint)
{
    if (bit_size <= 0 || bit_size > 32) {
#ifdef DEBUG
        ESP_LOGE("PARSE", "Invalid bit size %d", (int)bit_size);
#endif
        return 0;
    }
    if (endpoint->has_report_id) {
        bit_offset += 8;
    }
    uint32_t raw_value = extract_bits(data, bit_offset, bit_size, report_size);
    if (bit_size == 32) {
        return (int32_t)raw_value;
    }
    if (logical_min < 0) {
        if (raw_value & (1U << (bit_size - 1))) {
            raw_value |= (~0U) << bit_size;
        }
#ifdef DEBUG
        ESP_LOGI("PARSE",
                 "Extracted signed value: 0x%08X from bit_offset: %d, bit_size: %d (logical_min=%d)",
                 (unsigned int)raw_value, (int)bit_offset, (int)bit_size, (int)logical_min);
#endif
        return (int32_t)raw_value;
    } else {
#ifdef DEBUG
        ESP_LOGI("PARSE",
                 "Extracted unsigned value (treated as signed): 0x%08X from bit_offset: %d, bit_size: %d (logical_min=%d)",
                 (unsigned int)raw_value, (int)bit_offset, (int)bit_size, (int)logical_min);
#endif
        return (int32_t)raw_value;
    }
}

// Context Management Functions
bool push_context(ParsingContext *stack,
                  int *index,
                  int max_depth,
                  const ParsingContext *current_context)
{
    if (*index >= max_depth - 1) {
#ifdef DEBUG
        ESP_LOGE("PARSE", "Context stack overflow");
#endif
        return false;
    }
    (*index)++;
    stack[*index] = *current_context;
    return true;
}

bool pop_context(ParsingContext *stack, int *index)
{
    if (*index <= 0) {
#ifdef DEBUG
        ESP_LOGW("PARSE", "Context stack underflow");
#endif
        return false;
    }
    (*index)--;
    return true;
}

// HID Report Parsing Functions
bool parse_hid_report(EndpointDescriptor *endpoint,
                      const uint8_t *report_desc,
                      size_t length)
{
    // Allocate MouseReportData if not already allocated
    if (endpoint->mouse_report_data == NULL) {
        endpoint->mouse_report_data = calloc(1, sizeof(MouseReportData));
        if (!endpoint->mouse_report_data) {
#ifdef DEBUG
            ESP_LOGE("PARSE", "Failed to allocate MouseReportData up-front");
#endif
            return false;
        }
    }

    // Allocate KeyboardReportData if not already allocated
    if (endpoint->keyboard_report_data == NULL) {
        endpoint->keyboard_report_data = calloc(1, sizeof(KeyboardReportData));
        if (!endpoint->keyboard_report_data) {
#ifdef DEBUG
            ESP_LOGE("PARSE", "Failed to allocate KeyboardReportData up-front");
#endif
            free(endpoint->mouse_report_data);
            endpoint->mouse_report_data = NULL;
            return false;
        }
        // Initialize keyboard_report_data fields
        endpoint->keyboard_report_data->keycode_count = 0;
        endpoint->keyboard_report_data->modifier_size = 0;
        endpoint->keyboard_report_data->led_size = 0;
    }

    bool supported_report_found = false;
    bool should_exit = false;
    endpoint->has_parsed = false;
    endpoint->is_mouse = false;
    endpoint->is_keyboard = false;
    endpoint->has_report_id = false;
#ifdef DEBUG
    ESP_LOGI("PARSE", "Parsing HID report descriptor for Endpoint IN: 0x%02X, OUT: 0x%02X",
             endpoint->in_endpoint, endpoint->out_endpoint);
#endif

    ParsingContext *context_stack = create_context_stack();
    if (!context_stack) {
        goto cleanup;
    }
    int context_stack_index = 0;
    ParsingContext *current_context = &context_stack[0];
    current_context->local.count = 0;
    current_context->skip_pointer_header = false;

    size_t bit_index = 0;
    size_t i = 0;

    while (i < length && !should_exit) {
        if (i >= length)
            break;
        uint8_t prefix = report_desc[i++];
        ItemType item_type = (ItemType)((prefix >> 2) & 0x03);
        uint8_t tag_value = (prefix >> 4) & 0x0F;
        uint8_t size = (prefix & 0x03);
        int32_t data_val = 0;
        if (!read_descriptor_data(report_desc, length, &i, size, &data_val)) {
#ifdef DEBUG
            ESP_LOGE("PARSE", "Descriptor data read failed");
#endif
            goto cleanup;
        }
#ifdef DEBUG
        ESP_LOGI("PARSE", "Processing Item: Type=0x%02X, Tag=0x%02X, Data=0x%08X",
                 item_type, tag_value, (unsigned int)data_val);
#endif
        switch (item_type) {
            case ITEM_TYPE_MAIN:
                if (!process_main_item(endpoint,
                                       endpoint->mouse_report_data,
                                       endpoint->keyboard_report_data,
                                       &(current_context->local),
                                       (MainItemTag)tag_value,
                                       data_val,
                                       context_stack,
                                       &context_stack_index,
                                       &bit_index,
                                       current_context,
                                       &supported_report_found,
                                       &should_exit)) {
#ifdef DEBUG
                    ESP_LOGE("PARSE", "Failed to process MAIN item at index %d", (int)i);
#endif
                    goto cleanup;
                }
                current_context = &context_stack[context_stack_index];
                break;
            case ITEM_TYPE_GLOBAL:
                process_global_item(current_context, endpoint, (GlobalItemTag)tag_value, data_val, size);
                break;
            case ITEM_TYPE_LOCAL:
                process_local_item(&(current_context->local), current_context, (LocalItemTag)tag_value, data_val);
                break;
            case ITEM_TYPE_RESERVED:
            default:
#ifdef DEBUG
                ESP_LOGW("PARSE", "Encountered reserved/unknown item type");
#endif
                break;
        }
    }

#ifdef DEBUG
    ESP_LOGI("PARSE", "Finished processing descriptor. i=%d, length=%d", (int)i, (int)length);
#endif

    if (!(endpoint->is_mouse || endpoint->is_keyboard)) {
#ifdef DEBUG
        ESP_LOGE("PARSE", "Neither Mouse nor Keyboard Report Descriptor found for this endpoint");
#endif
        goto cleanup;
    } else {
        supported_report_found = true;
        if (endpoint->is_mouse) {
            atomic_store_explicit(&mouse_endpoint_atomic, endpoint, memory_order_relaxed);
#ifdef DEBUG
            ESP_LOGI("PARSE", "Set mouse_endpoint_atomic to %p for endpoint 0x%02X", endpoint, endpoint->in_endpoint);
#endif
        }
        if (endpoint->is_keyboard) {
            atomic_store_explicit(&keyboard_endpoint_atomic, endpoint, memory_order_relaxed);
#ifdef DEBUG_KEYBOARD
            ESP_LOGI("PARSE", "Set keyboard_endpoint_atomic to %p for endpoint 0x%02X", endpoint, endpoint->in_endpoint);
#endif
        }
        if (endpoint->is_mouse) {
#ifdef DEBUG
            print_mouse_report_summary(endpoint);
#endif
        }
#ifdef DEBUG_KEYBOARD
        else if (endpoint->is_keyboard) {
            print_keyboard_report_summary(endpoint);
        }
#endif
        free(context_stack);
        endpoint->has_parsed = true;
#ifdef DEBUG
        ESP_LOGI("PARSE", "Endpoint 0x%02X parsed successfully; has_parsed flag set to true",
                 endpoint->in_endpoint);
#endif
        return true;
    }
cleanup:
    free(context_stack);
    if (endpoint->mouse_report_data) {
        free(endpoint->mouse_report_data);
        endpoint->mouse_report_data = NULL;
    }
    if (endpoint->keyboard_report_data) {
        free(endpoint->keyboard_report_data);
        endpoint->keyboard_report_data = NULL;
    }
    return false;
}

void process_keyboard_input_item(EndpointDescriptor *endpoint,
                                 KeyboardReportData *keyboard_report_data,
                                 ParsingContext *context,
                                 size_t *bit_index,
                                 uint8_t input_flags)
{
    if (is_item_constant(input_flags)) {
        size_t total_bits = context->report_size * context->report_count;
        *bit_index += total_bits;
#ifdef DEBUG_KEYBOARD
        ESP_LOGI("PARSE", "Keyboard input item marked constant; skipping");
#endif
        return;
    }

    if (context->usage_page == USAGE_PAGE_KEYBOARD && context->local.count > 0) {
        LocalState *ls = &context->local.states[context->local.count - 1];
        if (is_item_variable(input_flags)) {
            if (ls->usage_min >= 0xE0 && ls->usage_max <= 0xE7) {
                keyboard_report_data->modifier_offset = *bit_index;
                keyboard_report_data->modifier_size = context->report_size * context->report_count;
#ifdef DEBUG_KEYBOARD
                ESP_LOGI("PARSE", "Assigned modifier_offset: %d bits, size: %d bits",
                         (int)*bit_index, (int)(context->report_size * context->report_count));
#endif
            }
        } else if (is_item_array(input_flags)) {
            if (ls->usage_min <= 0xA4) {
                int count = context->report_count;
                if (count > 16)
                    count = 16;
                for (int i = 0; i < count; i++) {
                    keyboard_report_data->keycode_offsets[i] = *bit_index + i * context->report_size;
                    keyboard_report_data->keycode_sizes[i] = context->report_size;
                }
                keyboard_report_data->keycode_count = count;
#ifdef DEBUG_KEYBOARD
                ESP_LOGI("PARSE", "Assigned %d keycodes starting at offset %d bits, size %d bits each",
                         count, (int)keyboard_report_data->keycode_offsets[0], context->report_size);
#endif
            } else {
#ifdef DEBUG_KEYBOARD
                ESP_LOGW("PARSE", "Keycode array skipped: usage_min=0x%04X, usage_max=0x%04X not in expected range",
                         (unsigned)ls->usage_min, (unsigned)ls->usage_max);
#endif
            }
        }
    } else {
#ifdef DEBUG_KEYBOARD
        ESP_LOGW("PARSE", "Skipping input item: usage_page=0x%04X, local.count=%d",
                 (unsigned)context->usage_page, (int)context->local.count);
#endif
    }

    *bit_index += context->report_size * context->report_count;
}

bool process_main_item(EndpointDescriptor *endpoint,
                       MouseReportData *mouse_report_data,
                       KeyboardReportData *keyboard_report_data,
                       LocalStateContainer *local,
                       MainItemTag tag,
                       int32_t data,
                       ParsingContext *context_stack,
                       int *context_stack_index,
                       size_t *bit_index,
                       ParsingContext *current_context,
                       bool *supported_report_found,
                       bool *should_exit)
{
    switch (tag) {
        case MAIN_ITEM_COLLECTION: {
            if (!push_context(context_stack, context_stack_index, MAX_COLLECTION_DEPTH, current_context))
                return false;
            ParsingContext *new_context = &context_stack[*context_stack_index];
            new_context->collection_depth++;
            if (local->count > 0)
                new_context->usage = local->states[local->count - 1].usage;
            else
                new_context->usage = 0;
            if (new_context->usage_page == USAGE_PAGE_GENERIC_DESKTOP &&
                new_context->usage == USAGE_MOUSE) {
                endpoint->is_mouse = true;
                new_context->in_mouse_collection = true;
                new_context->skip_pointer_header = true;
#ifdef DEBUG
                ESP_LOGI("PARSE", "Entered Mouse Collection with Report ID: 0x%02X", endpoint->report_id);
#endif
                if (mouse_report_data == NULL) {
                    mouse_report_data = (MouseReportData *)calloc(1, sizeof(MouseReportData));
                    if (!mouse_report_data) {
#ifdef DEBUG
                        ESP_LOGE("PARSE", "Failed to allocate MouseReportData in process_main_item");
#endif
                        return false;
                    }
                    endpoint->mouse_report_data = mouse_report_data;
                }
            } else if (new_context->usage_page == USAGE_PAGE_GENERIC_DESKTOP &&
                       new_context->usage == USAGE_KEYBOARD) {
                endpoint->is_keyboard = true;
#ifdef DEBUG_KEYBOARD
                ESP_LOGI("PARSE", "Entered Keyboard Collection with Report ID: 0x%02X", endpoint->report_id);
#endif
                if (endpoint->keyboard_report_data == NULL) {
                    endpoint->keyboard_report_data = (KeyboardReportData *)calloc(1, sizeof(KeyboardReportData));
                    if (!endpoint->keyboard_report_data) {
#ifdef DEBUG_KEYBOARD
                        ESP_LOGE("PARSE", "Failed to allocate KeyboardReportData");
#endif
                        return false;
                    }
                }
            }
            local->count = 0;
            break;
        }
        case MAIN_ITEM_END_COLLECTION: {
            ParsingContext exiting_context = context_stack[*context_stack_index];
            if (!pop_context(context_stack, context_stack_index)) {
#ifdef DEBUG
                ESP_LOGW("PARSE", "Unbalanced End Collection");
#endif
                return false;
            }
            if (exiting_context.in_mouse_collection) {
                *supported_report_found = true;
                *should_exit = true;
                mouse_report_data->mouse_report_id = endpoint->report_id;
                mouse_report_data->mouse_urb_report_size = (*bit_index + 7) / 8;
#ifdef DEBUG
                ESP_LOGI("PARSE", "Exiting Mouse Collection; Report ID: 0x%02X", endpoint->report_id);
#endif
            } else if (endpoint->is_keyboard) {
                *supported_report_found = true;
                *should_exit = true;
                keyboard_report_data->report_id = endpoint->report_id;
                keyboard_report_data->keyboard_urb_report_size = (*bit_index + 7) / 8;
#ifdef DEBUG_KEYBOARD
                ESP_LOGI("PARSE", "Exiting Keyboard Collection; Report ID: 0x%02X", endpoint->report_id);
#endif
            } else {
#ifdef DEBUG
                ESP_LOGI("PARSE", "Exiting Collection (Usage Page: 0x%04X, Usage: 0x%04X)",
                         (int)current_context->usage_page, (int)current_context->usage);
#endif
            }
            break;
        }
        case MAIN_ITEM_INPUT: {
            uint8_t input_flags = (uint8_t)data;
            if (is_item_constant(input_flags)) {
                skip_constant_item(bit_index, current_context->report_size, current_context->report_count, "Input");
                break;
            }
            if (current_context->in_mouse_collection) {
                int start_index = 0;
                if (current_context->skip_pointer_header) {
                    if (local->count > 0) {
                        if (local->states[0].usage == 0x01 &&
                            local->states[0].usage_page == USAGE_PAGE_GENERIC_DESKTOP) {
#ifdef DEBUG
                            ESP_LOGI("PARSE", "Pointer header detected and skipped");
#endif
                            start_index = 1;
                        } else {
#ifdef DEBUG
                            ESP_LOGI("PARSE", "Pointer header not detected; processing all local states");
#endif
                        }
                    }
                } else {
#ifdef DEBUG
                    ESP_LOGI("PARSE", "Pointer header skip disabled; processing all local states");
#endif
                }
                int fieldsProcessed = 0;
                for (int s = start_index; s < local->count; s++) {
                    LocalState *ls = &local->states[s];
                    if (ls->usage_page != current_context->usage_page) {
#ifdef DEBUG
                        ESP_LOGI("PARSE", "Skipping local->states[%d], usage_page=0x%04X (our page=0x%04X)",
                                 s, ls->usage_page, current_context->usage_page);
#endif
                        continue;
                    }
                    int usageCount = ls->count;
                    if (usageCount <= 0)
                        continue;
                    int fieldsRemaining = current_context->report_count - fieldsProcessed;
                    if (fieldsRemaining <= 0)
                        break;
                    int fieldsToParse = (usageCount < fieldsRemaining) ? usageCount : fieldsRemaining;
                    switch (current_context->usage_page) {
                        case USAGE_PAGE_BUTTON:
                            for (int f = 0; f < fieldsToParse; f++) {
                                size_t usage = ls->usage_min + f;
                                assign_button_usage(mouse_report_data, bit_index, current_context->report_size, usage);
                                fieldsProcessed++;
                            }
                            break;
                        case USAGE_PAGE_GENERIC_DESKTOP:
                            for (int f = 0; f < fieldsToParse; f++) {
                                size_t usage = ls->usage_min + f;
                                assign_axis_usage(mouse_report_data, bit_index, current_context->report_size, usage);
                                fieldsProcessed++;
                            }
                            break;
                        case USAGE_PAGE_CONSUMER:
                            for (int f = 0; f < fieldsToParse; f++) {
                                size_t usage = ls->usage_min + f;
                                assign_consumer_usage(mouse_report_data, bit_index, current_context->report_size, usage);
                                fieldsProcessed++;
                            }
                            break;
                        default: {
                            size_t bitsToSkip = fieldsToParse * current_context->report_size;
                            *bit_index += bitsToSkip;
                            fieldsProcessed += fieldsToParse;
#ifdef DEBUG
                            ESP_LOGI("PARSE", "Skipping unknown usage page 0x%04X for %d fields => %d bits",
                                     current_context->usage_page, fieldsToParse, bitsToSkip);
#endif
                            break;
                        }
                    }
                }
                int leftover = current_context->report_count - fieldsProcessed;
                if (leftover > 0) {
                    *bit_index += leftover * current_context->report_size;
#ifdef DEBUG
                    ESP_LOGI("PARSE", "Skipping leftover %d fields => %d bits", leftover, leftover * current_context->report_size);
#endif
                }
                local->count = 0;
            } else if (endpoint->is_keyboard) {
                process_keyboard_input_item(endpoint, keyboard_report_data, current_context, bit_index, input_flags);
            } else {
                size_t total_bits = current_context->report_size * current_context->report_count;
                *bit_index += total_bits;
#ifdef DEBUG
                ESP_LOGI("PARSE", "Skipping Input Item outside mouse/keyboard collection");
#endif
            }
            break;
        }
        case MAIN_ITEM_OUTPUT: {
            uint8_t output_flags = (uint8_t)data;
            if (!is_item_constant(output_flags)) {
                if (endpoint->is_keyboard && current_context->usage_page == USAGE_PAGE_LED) {
                    keyboard_report_data->led_offset = *bit_index;
                    keyboard_report_data->led_size = current_context->report_size * current_context->report_count;
#ifdef DEBUG_KEYBOARD
                    ESP_LOGI("PARSE", "Assigned led_offset: %d bits, size: %d bits",
                             (int)*bit_index, (int)(current_context->report_size * current_context->report_count));
#endif
                }
                *bit_index += current_context->report_size * current_context->report_count;
            }
            break;
        }
        case MAIN_ITEM_FEATURE: {
            uint8_t feature_flags = (uint8_t)data;
            if (is_item_constant(feature_flags)) {
                skip_constant_item(bit_index, current_context->report_size, current_context->report_count, "Feature");
                break;
            }
            bool variable_feature = is_item_variable(feature_flags);
            if (current_context->usage_page == USAGE_PAGE_VENDOR_DEFINED)
                variable_feature = true;
            if (!variable_feature) {
                skip_constant_item(bit_index, current_context->report_size, current_context->report_count, "Feature (array)");
                break;
            }
            process_feature_item(bit_index, current_context->report_size, current_context->report_count);
            break;
        }
        default: {
            if (current_context->report_size > 0 && current_context->report_count > 0) {
                size_t total_bits = current_context->report_size * current_context->report_count;
                *bit_index += total_bits;
#ifdef DEBUG
                ESP_LOGI("PARSE", "Updating bit_index by %d bits for unknown MAIN item", (int)total_bits);
#endif
            } else {
#ifdef DEBUG
                ESP_LOGI("PARSE", "No report size or count, bit_index not updated for unknown MAIN item");
#endif
            }
            break;
        }
    }
    return true;
}

bool process_global_item(ParsingContext *current_context,
                         EndpointDescriptor *endpoint,
                         GlobalItemTag tag,
                         int32_t data,
                         uint8_t data_size)
{
    switch (tag) {
        case GLOBAL_ITEM_REPORT_ID:
            update_report_id(current_context, endpoint, (uint8_t)data);
#ifdef DEBUG
            ESP_LOGI("PARSE", "Found Report ID: 0x%02X (Raw Data: 0x%08X)",
                     (unsigned int)data, (unsigned int)data);
#endif
            break;
        case GLOBAL_ITEM_USAGE_PAGE:
            current_context->usage_page = (size_t)(data & 0xFFFF);
#ifdef DEBUG
            ESP_LOGI("PARSE", "Found Usage Page: 0x%04X", current_context->usage_page);
#endif
            break;
        case GLOBAL_ITEM_REPORT_SIZE:
            current_context->report_size = (uint8_t)data;
#ifdef DEBUG
            ESP_LOGI("PARSE", "Found Report Size: %d", (int)data);
#endif
            break;
        case GLOBAL_ITEM_REPORT_COUNT:
            current_context->report_count = (uint8_t)data;
#ifdef DEBUG
            ESP_LOGI("PARSE", "Found Report Count: %d", (int)data);
#endif
            break;
        case GLOBAL_ITEM_LOGICAL_MINIMUM:
            current_context->logical_minimum = sign_extend((uint32_t)data, data_size);
#ifdef DEBUG
            ESP_LOGI("PARSE", "Found Logical Minimum: %d", (int)current_context->logical_minimum);
#endif
            break;
        case GLOBAL_ITEM_LOGICAL_MAXIMUM:
            current_context->logical_maximum = sign_extend((uint32_t)data, data_size);
#ifdef DEBUG
            ESP_LOGI("PARSE", "Found Logical Maximum: %d", (int)current_context->logical_maximum);
#endif
            break;
        case GLOBAL_ITEM_PHYSICAL_MINIMUM:
            current_context->physical_minimum = sign_extend((uint32_t)data, data_size);
#ifdef DEBUG
            ESP_LOGI("PARSE", "Found Physical Minimum: %d", (int)current_context->physical_minimum);
#endif
            break;
        case GLOBAL_ITEM_PHYSICAL_MAXIMUM:
            current_context->physical_maximum = sign_extend((uint32_t)data, data_size);
#ifdef DEBUG
            ESP_LOGI("PARSE", "Found Physical Maximum: %d", (int)current_context->physical_maximum);
#endif
            break;
        case GLOBAL_ITEM_UNIT_EXPONENT:
            current_context->unit_exponent = sign_extend((uint32_t)data, data_size);
#ifdef DEBUG
            ESP_LOGI("PARSE", "Found Unit Exponent: %d", (int)current_context->unit_exponent);
#endif
            break;
        case GLOBAL_ITEM_UNIT:
            current_context->unit = (uint32_t)data;
#ifdef DEBUG
            ESP_LOGI("PARSE", "Found Unit: %d", (int)current_context->unit);
#endif
            break;
        case GLOBAL_ITEM_PUSH:
            if (global_state_stack_index < MAX_GLOBAL_PUSH_DEPTH) {
                global_state_stack[global_state_stack_index].usage_page = current_context->usage_page;
                global_state_stack[global_state_stack_index].report_size = current_context->report_size;
                global_state_stack[global_state_stack_index].report_count = current_context->report_count;
                global_state_stack[global_state_stack_index].logical_minimum = current_context->logical_minimum;
                global_state_stack[global_state_stack_index].logical_maximum = current_context->logical_maximum;
                global_state_stack[global_state_stack_index].physical_minimum = current_context->physical_minimum;
                global_state_stack[global_state_stack_index].physical_maximum = current_context->physical_maximum;
                global_state_stack[global_state_stack_index].unit_exponent = current_context->unit_exponent;
                global_state_stack[global_state_stack_index].unit = current_context->unit;
                global_state_stack_index++;
#ifdef DEBUG
                ESP_LOGI("PARSE", "Global PUSH: Data = %d", (int)data);
#endif
            } else {
#ifdef DEBUG
                ESP_LOGE("PARSE", "Global state stack overflow");
#endif
            }
            break;
        case GLOBAL_ITEM_POP:
            if (global_state_stack_index > 0) {
                global_state_stack_index--;
                current_context->usage_page = global_state_stack[global_state_stack_index].usage_page;
                current_context->report_size = global_state_stack[global_state_stack_index].report_size;
                current_context->report_count = global_state_stack[global_state_stack_index].report_count;
                current_context->logical_minimum = global_state_stack[global_state_stack_index].logical_minimum;
                current_context->logical_maximum = global_state_stack[global_state_stack_index].logical_maximum;
                current_context->physical_minimum = global_state_stack[global_state_stack_index].physical_minimum;
                current_context->physical_maximum = global_state_stack[global_state_stack_index].physical_maximum;
                current_context->unit_exponent = global_state_stack[global_state_stack_index].unit_exponent;
                current_context->unit = global_state_stack[global_state_stack_index].unit;
#ifdef DEBUG
                ESP_LOGI("PARSE", "Global POP: Data = %d", (int)data);
#endif
            } else {
#ifdef DEBUG
                ESP_LOGE("PARSE", "Global state stack underflow");
#endif
            }
            break;
        default:
#ifdef DEBUG
            ESP_LOGI("PARSE", "Skipping unknown Global item tag: 0x%02X, Data=0x%08X",
                     tag, (unsigned int)data);
#endif
            break;
    }
    return true;
}

bool process_local_item(LocalStateContainer *local,
                        ParsingContext *current_context,
                        LocalItemTag tag,
                        int32_t data)
{
    switch (tag) {
        case LOCAL_ITEM_USAGE_MINIMUM: {
            if (local->count < MAX_LOCAL_STATES) {
                LocalState *ls = &local->states[local->count];
                ls->usage_page = current_context->usage_page;
                ls->usage_min = (size_t)data;
                ls->usage_max = (size_t)data;
                ls->usage = (size_t)data;
                ls->count = 1;
                ls->size = current_context->report_size;
                ls->flags = 0;
#ifdef DEBUG
                ESP_LOGI("PARSE", "UsageMin = %u started new local state at index %d (page=0x%04X)",
                         (unsigned)data, local->count, ls->usage_page);
#endif
            } else {
#ifdef DEBUG
                ESP_LOGE("PARSE", "Local state container overflow at UsageMin");
#endif
                return false;
            }
            break;
        }
        case LOCAL_ITEM_USAGE_MAXIMUM: {
            if (local->count < MAX_LOCAL_STATES) {
                LocalState *ls = &local->states[local->count];
                if (ls->usage_min == 0 && ls->count == 0) {
                    ls->usage_page = current_context->usage_page;
                    ls->usage_min = (size_t)data;
                }
                ls->usage_max = (size_t)data;
                ls->count = (ls->usage_max - ls->usage_min + 1);
                ls->usage = ls->usage_min;
                local->count++;
#ifdef DEBUG
                ESP_LOGI("PARSE", "UsageMax = %u finalized entry; usage_count=%u at index %d (page=0x%04X)",
                         (unsigned)data, (unsigned)ls->count, (int)(local->count - 1), ls->usage_page);
#endif
            } else {
#ifdef DEBUG
                ESP_LOGE("PARSE", "Local state container overflow at UsageMax");
#endif
                return false;
            }
            break;
        }
        case LOCAL_ITEM_USAGE: {
            if (local->count < MAX_LOCAL_STATES) {
                LocalState *ls = &local->states[local->count];
                ls->usage_page = current_context->usage_page;
                ls->usage = (size_t)data;
                ls->usage_min = (size_t)data;
                ls->usage_max = (size_t)data;
                ls->count = 1;
                ls->size = current_context->report_size;
                ls->flags = 0;
                local->count++;
#ifdef DEBUG
                ESP_LOGI("PARSE", "Single Usage = %u recorded at index %d (count now %d, page=0x%04X)",
                         (unsigned)data, (int)(local->count - 1), (int)local->count, ls->usage_page);
#endif
            } else {
#ifdef DEBUG
                ESP_LOGE("PARSE", "Local state container overflow at single Usage");
#endif
                return false;
            }
            break;
        }
        default:
#ifdef DEBUG
            ESP_LOGW("PARSE", "Unknown Local item tag 0x%02X (data=0x%" PRIx32 ") encountered",
                     tag, (uint32_t)data);
#endif
            break;
    }
    if (local->count > 0) {
        current_context->usage = local->states[local->count - 1].usage;
    }
    return true;
}

void update_report_id(ParsingContext *current_context,
                      EndpointDescriptor *endpoint,
                      uint8_t report_id)
{
    if (!current_context) {
#ifdef DEBUG
        ESP_LOGE("PARSE", "current_context is NULL");
#endif
        return;
    }
    if (!endpoint) {
#ifdef DEBUG
        ESP_LOGE("PARSE", "endpoint is NULL");
#endif
        return;
    }
    current_context->report_id = report_id;
    endpoint->report_id = report_id;
    endpoint->has_report_id = (report_id != DEFAULT_REPORT_ID);
#ifdef DEBUG
    ESP_LOGI("PARSE", "Updated Report ID to: 0x%02X", report_id);
#endif
}

// HID Usage Assignments
const char *get_button_name_enum(MouseButtons button)
{
    switch (button) {
        case BUTTON_LEFT:
            return "BUTTON_LEFT";
        case BUTTON_RIGHT:
            return "BUTTON_RIGHT";
        case BUTTON_MIDDLE:
            return "BUTTON_MIDDLE";
        case BUTTON_SIDE1:
            return "BUTTON_SIDE1";
        case BUTTON_SIDE2:
            return "BUTTON_SIDE2";
        case BUTTON_6:
            return "BUTTON_6";
        case BUTTON_7:
            return "BUTTON_7";
        case BUTTON_8:
            return "BUTTON_8";
        case BUTTON_9:
            return "BUTTON_9";
        case BUTTON_10:
            return "BUTTON_10";
        case BUTTON_11:
            return "BUTTON_11";
        case BUTTON_12:
            return "BUTTON_12";
        case BUTTON_13:
            return "BUTTON_13";
        case BUTTON_14:
            return "BUTTON_14";
        case BUTTON_15:
            return "BUTTON_15";
        case BUTTON_16:
            return "BUTTON_16";
        default:
            return "UNKNOWN_BUTTON";
    }
}

void assign_button_usage(MouseReportData *mouse_report_data,
                         size_t *bit_index,
                         uint8_t size,
                         size_t usage)
{
    int button_index = usage - 1;
    if (button_index < 0 || button_index > BUTTON_MAX) {
#ifdef DEBUG
        ESP_LOGW("PARSE", "Button usage 0x%04X out of range", usage);
#endif
        *bit_index += size;
        return;
    }
    mouse_report_data->button_offsets[button_index] = *bit_index;
    mouse_report_data->button_sizes[button_index] = size;
    MouseButtons btn = (MouseButtons)(button_index + 1);
#ifdef DEBUG
    ESP_LOGI("PARSE", "Assigned %s: Offset %d bits, Size %d bits",
             get_button_name_enum(btn), (int)*bit_index, (int)size);
#endif
    *bit_index += size;
}

void assign_axis_usage(MouseReportData *mouse_report_data,
                       size_t *bit_index,
                       uint8_t size,
                       size_t usage)
{
    const char *axis_name = NULL;
    size_t offset = *bit_index;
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
#ifdef DEBUG
            ESP_LOGI("PARSE", "Unhandled Generic Desktop Usage 0x%04X", usage);
#endif
            *bit_index += size;
            return;
    }
#ifdef DEBUG
    ESP_LOGI("PARSE", "Assigned %s: Offset %d bits, Size %d bits",
             axis_name, (int)offset, (int)size);
#endif
    *bit_index += size;
}

void assign_consumer_usage(MouseReportData *mouse_report_data,
                           size_t *bit_index,
                           uint8_t size,
                           size_t usage)
{
    const char *consumer_name = NULL;
    size_t offset = *bit_index;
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
#ifdef DEBUG
            ESP_LOGI("PARSE", "Unhandled Consumer Usage 0x%04X", usage);
#endif
            *bit_index += size;
            return;
    }
#ifdef DEBUG
    ESP_LOGI("PARSE", "Assigned %s: Offset %d bits, Size %d bits",
             consumer_name, (int)offset, (int)size);
#endif
    *bit_index += size;
}

void skip_unknown_usage(size_t *bit_index, uint8_t size)
{
#ifdef DEBUG
    ESP_LOGI("PARSE", "Skipping Unknown Usage");
#endif
    *bit_index += size;
}

void process_input_item(EndpointDescriptor *endpoint,
                        MouseReportData *mouse_report_data,
                        LocalStateContainer *local,
                        uint8_t input_flags,
                        ParsingContext *context,
                        size_t *bit_index,
                        uint8_t current_report_size,
                        uint8_t current_report_count)
{
    if (is_item_constant(input_flags)) {
        size_t total_bits = current_report_size * current_report_count;
        *bit_index += total_bits;
#ifdef DEBUG
        ESP_LOGI("PARSE", "Processing Input Item marked constant; skipping custom assignment");
#endif
        return;
    }
    if (!is_item_variable(input_flags)) {
        size_t total_bits = current_report_size * current_report_count;
        *bit_index += total_bits;
#ifdef DEBUG
        ESP_LOGI("PARSE", "Processing Input Item as array (non-variable); skipping custom assignment");
#endif
        return;
    }
    if (!context->in_mouse_collection || current_report_count == 0) {
        size_t total_bits = current_report_size * current_report_count;
        *bit_index += total_bits;
#ifdef DEBUG
        ESP_LOGI("PARSE", "Skipping Input Item outside mouse collection or with zero fields");
#endif
        return;
    }
    int start_index = 0;
    if (context->skip_pointer_header) {
        if (local->count > 0 && context->in_mouse_collection) {
            if (local->states[0].usage == 0x01 && local->states[0].usage_page == USAGE_PAGE_GENERIC_DESKTOP) {
#ifdef DEBUG
                ESP_LOGI("PARSE", "Skipping pointer header usage");
#endif
                start_index = 1;
            } else {
#ifdef DEBUG
                ESP_LOGI("PARSE", "Pointer header not detected; processing all local states");
#endif
            }
        }
    } else {
#ifdef DEBUG
        ESP_LOGI("PARSE", "Pointer header skip disabled; processing all local states");
#endif
    }
    int fieldsProcessed = 0;
    for (int s = start_index; s < local->count; s++) {
        LocalState *ls = &local->states[s];
        if (ls->usage_page != context->usage_page) {
#ifdef DEBUG
            ESP_LOGI("PARSE", "Skipping local->states[%d], usage_page=0x%04X (our page=0x%04X)",
                     s, ls->usage_page, context->usage_page);
#endif
            continue;
        }
        int usageCount = ls->count;
        if (usageCount <= 0)
            continue;
        int fieldsRemaining = context->report_count - fieldsProcessed;
        if (fieldsRemaining <= 0)
            break;
        int fieldsToParse = (usageCount < fieldsRemaining) ? usageCount : fieldsRemaining;
        switch (context->usage_page) {
            case USAGE_PAGE_BUTTON:
                for (int f = 0; f < fieldsToParse; f++) {
                    size_t usage = ls->usage_min + f;
                    assign_button_usage(mouse_report_data, bit_index, current_report_size, usage);
                    fieldsProcessed++;
                }
                break;
            case USAGE_PAGE_GENERIC_DESKTOP:
                for (int f = 0; f < fieldsToParse; f++) {
                    size_t usage = ls->usage_min + f;
                    assign_axis_usage(mouse_report_data, bit_index, current_report_size, usage);
                    fieldsProcessed++;
                }
                break;
            case USAGE_PAGE_CONSUMER:
                for (int f = 0; f < fieldsToParse; f++) {
                    size_t usage = ls->usage_min + f;
                    assign_consumer_usage(mouse_report_data, bit_index, current_report_size, usage);
                    fieldsProcessed++;
                }
                break;
            default: {
                size_t bitsToSkip = fieldsToParse * current_report_size;
                *bit_index += bitsToSkip;
                fieldsProcessed += fieldsToParse;
#ifdef DEBUG
                ESP_LOGI("PARSE", "Skipping unknown usage page 0x%04X for %d fields => %d bits",
                         context->usage_page, fieldsToParse, bitsToSkip);
#endif
                break;
            }
        }
    }
    int leftover = current_report_count - fieldsProcessed;
    if (leftover > 0) {
        *bit_index += leftover * current_report_size;
#ifdef DEBUG
        ESP_LOGI("PARSE", "Skipping leftover %d fields => %d bits", leftover, leftover * current_report_size);
#endif
    }
    local->count = 0;
}

void process_output_item(size_t *bit_index,
                         uint8_t current_report_size,
                         uint8_t current_report_count)
{
    *bit_index += current_report_size * current_report_count;
}

void process_feature_item(size_t *bit_index,
                          uint8_t current_report_size,
                          uint8_t current_report_count)
{
    *bit_index += current_report_size * current_report_count;
}

void log_button_info(const MouseReportData *mouse_report_data)
{
#ifdef DEBUG
    ESP_LOGI("PARSE", "  Buttons:");
    for (int i = 0; i < BUTTON_MAX; i++) {
        if (mouse_report_data->button_sizes[i] > 0) {
            ESP_LOGI("PARSE", "    Button %d: Offset %d, Size %d bits",
                     i + 1, (int)mouse_report_data->button_offsets[i],
                     (int)mouse_report_data->button_sizes[i]);
        }
    }
#endif
}

void log_axis_info(const MouseReportData *mouse_report_data)
{
#ifdef DEBUG
    if (mouse_report_data->x_size > 0) {
        ESP_LOGI("PARSE", "  X-axis: Offset %d, Size %d bits",
                 (int)mouse_report_data->x_offset, (int)mouse_report_data->x_size);
    }
    if (mouse_report_data->y_size > 0) {
        ESP_LOGI("PARSE", "  Y-axis: Offset %d, Size %d bits",
                 (int)mouse_report_data->y_offset, (int)mouse_report_data->y_size);
    }
    if (mouse_report_data->wheel_size > 0) {
        ESP_LOGI("PARSE", "  Wheel: Offset %d, Size %d bits",
                 (int)mouse_report_data->wheel_offset, (int)mouse_report_data->wheel_size);
    }
    if (mouse_report_data->pan_size > 0) {
        ESP_LOGI("PARSE", "  Pan: Offset %d, Size %d bits",
                 (int)mouse_report_data->pan_offset, (int)mouse_report_data->pan_size);
    }
    if (mouse_report_data->tilt_size > 0) {
        ESP_LOGI("PARSE", "  Tilt: Offset %d, Size %d bits",
                 (int)mouse_report_data->tilt_offset, (int)mouse_report_data->tilt_size);
    }
#endif
}

void log_report_id(const EndpointDescriptor *endpoint)
{
#ifdef DEBUG
    if (endpoint->is_mouse) {
        ESP_LOGI("PARSE", "Report ID Present: %s (0x%02X)",
                 endpoint->report_id != 0x00 ? "Yes" : "No", endpoint->report_id);
    } else {
        ESP_LOGI("PARSE", "Report ID Present: No");
    }
#endif
}

void log_usage_info(const char *category, const char *usage_name, size_t usage)
{
#ifdef DEBUG
    ESP_LOGI("PARSE", "%s Usage: %s (0x%04X)", category, usage_name, usage);
#endif
}

bool finalize_parse(EndpointDescriptor *endpoint)
{
    if (endpoint == NULL) {
#ifdef DEBUG
        ESP_LOGE("PARSE", "Invalid EndpointDescriptor");
#endif
        return false;
    }
    if (endpoint->is_mouse && endpoint->mouse_report_data == NULL) {
#ifdef DEBUG
        ESP_LOGE("PARSE", "MouseReportData is NULL for mouse endpoint");
#endif
        return false;
    }
    if (endpoint->is_keyboard && endpoint->keyboard_report_data == NULL) {
#ifdef DEBUG_KEYBOARD
        ESP_LOGE("PARSE", "KeyboardReportData is NULL for keyboard endpoint");
#endif
        return false;
    }
#ifdef DEBUG
    ESP_LOGI("PARSE", "Report layout for Endpoint IN: 0x%02X, OUT: 0x%02X",
             endpoint->in_endpoint, endpoint->out_endpoint);
#endif
    if (endpoint->is_mouse) {
#ifdef DEBUG
        log_button_info(endpoint->mouse_report_data);
        log_axis_info(endpoint->mouse_report_data);
#endif
    }
#ifdef DEBUG
    log_report_id(endpoint);
#endif
    return true;
}

void print_mouse_report_summary(const EndpointDescriptor *endpoint)
{
    if (endpoint == NULL) {
#ifdef DEBUG
        ESP_LOGE("PARSE", "Endpoint is NULL");
#endif
        return;
    }
    if (!endpoint->is_mouse) {
#ifdef DEBUG
        ESP_LOGI("PARSE", "Endpoint is not associated with a mouse. Skipping.");
#endif
        return;
    }
    const MouseReportData *report_data = endpoint->mouse_report_data;
    if (report_data == NULL) {
#ifdef DEBUG
        ESP_LOGE("PARSE", "Mouse report data is NULL for this endpoint.");
#endif
        return;
    }
#ifdef DEBUG
    ESP_LOGI("PARSE", "=== Mouse Report Summary ===");
    log_button_info(report_data);
    log_axis_info(report_data);
    ESP_LOGI("PARSE", "Endpoints:\n  IN Endpoint: 0x%02X\n  OUT Endpoint: 0x%02X\n  Report ID: 0x%02X",
             endpoint->in_endpoint, endpoint->out_endpoint, endpoint->report_id);
#endif
}

void log_mouse_report_data(EndpointDescriptor *endpoint_descriptors, int num_endpoints)
{
    bool any_mouse_found = false;
#ifdef DEBUG
    ESP_LOGI("PARSE", "\n\n********** MOUSE REPORT SUMMARY **********\n");
#endif
    for (int i = 0; i < num_endpoints; i++) {
        EndpointDescriptor *endpoint = &endpoint_descriptors[i];
        if (endpoint->is_mouse && endpoint->mouse_report_data != NULL) {
            any_mouse_found = true;
            MouseReportData *data = endpoint->mouse_report_data;
#ifdef DEBUG
            ESP_LOGI("PARSE", "Endpoint %d - Detailed Mouse Report:", i);
#endif
            for (int j = 0; j < BUTTON_MAX; j++) {
                if (data->button_sizes[j] > 0) {
#ifdef DEBUG
                    ESP_LOGI("PARSE", "  Button %d: Offset %d bits, Size %d bits, Locked: %s",
                             j + 1, (int)data->button_offsets[j],
                             (int)data->button_sizes[j],
                             data->button_locks[j] ? "Yes" : "No");
#endif
                }
            }
#ifdef DEBUG
            ESP_LOGI("PARSE", "  IN 0x%02X, OUT 0x%02X; Mouse Report Size: %d bytes; Report ID: 0x%02X",
                     endpoint->in_endpoint, endpoint->out_endpoint,
                     (int)data->mouse_urb_report_size, endpoint->report_id);
            ESP_LOGI("PARSE", "----------------------------------------");
#endif
        }
    }
#ifdef DEBUG
    ESP_LOGI("PARSE", "********** ENDPOINT SUMMARY **********");
#endif
    for (int i = 0; i < num_endpoints; i++) {
        EndpointDescriptor *endpoint = &endpoint_descriptors[i];
#ifdef DEBUG
        ESP_LOGI("PARSE", "Endpoint %d - is_mouse: %s, IN 0x%02X, OUT: 0x%02X",
                 i, endpoint->is_mouse ? "Yes" : "No",
                 endpoint->in_endpoint, endpoint->out_endpoint);
#endif
    }
#ifdef DEBUG
    ESP_LOGI("PARSE", "========================================");
    if (!any_mouse_found)
        ESP_LOGI("PARSE", "No mouse endpoints found.");
#endif
}

void print_keyboard_report_summary(const EndpointDescriptor *endpoint)
{
    if (endpoint == NULL) {
#ifdef DEBUG_KEYBOARD
        ESP_LOGE("PARSE", "Endpoint is NULL");
#endif
        return;
    }
    if (!endpoint->is_keyboard) {
#ifdef DEBUG_KEYBOARD
        ESP_LOGI("PARSE", "Endpoint is not associated with a keyboard. Skipping.");
#endif
        return;
    }
    const KeyboardReportData *report_data = endpoint->keyboard_report_data;
    if (report_data == NULL) {
#ifdef DEBUG_KEYBOARD
        ESP_LOGE("PARSE", "Keyboard report data is NULL for this endpoint.");
#endif
        return;
    }
#ifdef DEBUG_KEYBOARD
    ESP_LOGI("PARSE", "=== Keyboard Report Summary ===");
    ESP_LOGI("PARSE", "Endpoint: IN 0x%02X, OUT: 0x%02X; Report ID: 0x%02X; Report Size: %d bytes",
             endpoint->in_endpoint, endpoint->out_endpoint, endpoint->report_id,
             report_data->keyboard_urb_report_size);

    // Log Modifier if present
    if (report_data->modifier_size > 0) {
        ESP_LOGI("PARSE", "  Modifier: Offset %d bits, Size %d bits",
                 (int)report_data->modifier_offset, (int)report_data->modifier_size);
    } else {
        ESP_LOGI("PARSE", "  No Modifier found");
    }

    // Log Keycodes if present
    if (report_data->keycode_count > 0) {
        ESP_LOGI("PARSE", "  Keycodes: Count %d", report_data->keycode_count);
        for (int i = 0; i < report_data->keycode_count; i++) {
            if (report_data->keycode_sizes[i] > 0) {
                ESP_LOGI("PARSE", "    Keycode %d: Offset %d bits, Size %d bits",
                         i + 1, (int)report_data->keycode_offsets[i], (int)report_data->keycode_sizes[i]);
            }
        }
    } else {
        ESP_LOGI("PARSE", "  No Keycodes found");
    }

    // Log LEDs if present
    if (report_data->led_size > 0) {
        ESP_LOGI("PARSE", "  LEDs: Offset %d bits, Size %d bits",
                 (int)report_data->led_offset, (int)report_data->led_size);
    } else {
        ESP_LOGI("PARSE", "  No LEDs found");
    }
#endif
}