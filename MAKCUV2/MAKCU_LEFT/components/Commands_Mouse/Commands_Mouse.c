#include "Commands_Mouse.h"  // or whatever headers you use

atomic_uintptr_t mouse_endpoint_atomic = ATOMIC_VAR_INIT((uintptr_t)NULL);
atomic_bool suppress_send_state = ATOMIC_VAR_INIT(false);



SemaphoreHandle_t frame_mutex;

bool is_frame_empty(const uint8_t *buffer, uint16_t length);



void update_cached_frame(EndpointDescriptor *ep_desc, const uint8_t *data, uint16_t length) {
    if (!ep_desc || !data || length > MAX_DESCRIPTOR_SIZE) {
        return;
    }

    // Copy the full frame data into the cached frame.
    memcpy(ep_desc->cached_frame, data, length);
    ep_desc->cached_frame_length = length;

    // If this is a mouse endpoint and we have mouse report data,
    // zero out the axis values so that only the button mask remains.
    if (ep_desc->is_mouse && ep_desc->mouse_report_data) {
        MouseReportData *mouse_data = ep_desc->mouse_report_data;
        uint16_t offset_shift_bits = ep_desc->has_report_id ? 8 : 0;

        // Zero out the X axis bits.
        zero_axis_in_buffer(ep_desc->cached_frame, length,
                            mouse_data->x_offset + offset_shift_bits,
                            mouse_data->x_size);

        // Zero out the Y axis bits.
        zero_axis_in_buffer(ep_desc->cached_frame, length,
                            mouse_data->y_offset + offset_shift_bits,
                            mouse_data->y_size);

        // Zero out the Wheel axis bits.
        zero_axis_in_buffer(ep_desc->cached_frame, length,
                            mouse_data->wheel_offset + offset_shift_bits,
                            mouse_data->wheel_size);
        
        if (mouse_data->pan_size > 0) {
            zero_axis_in_buffer(ep_desc->cached_frame, length,
                                mouse_data->pan_offset + offset_shift_bits,
                                mouse_data->pan_size);
        }
        if (mouse_data->tilt_size > 0) {
            zero_axis_in_buffer(ep_desc->cached_frame, length,
                                mouse_data->tilt_offset + offset_shift_bits,
                                mouse_data->tilt_size);
        }
        
    }

    // Update the flag to reflect whether the sanitized (axis-zeroed) frame is empty.
    ep_desc->last_frame_was_empty = is_frame_empty(ep_desc->cached_frame, length);
}






void set_bitmap_bits(uint16_t *bitmap, uint16_t offset, uint16_t size) {
    for (uint16_t bit = 0; bit < size; bit++) {
        if ((offset + bit) < 16) {
            *bitmap |= (1 << (offset + bit));
        }
    }
}

void clear_bitmap_bits(uint16_t *bitmap, uint16_t offset, uint16_t size) {
    for (uint16_t bit = 0; bit < size; bit++) {
        if ((offset + bit) < 16) {
            *bitmap &= ~(1 << (offset + bit));
        }
    }
}

uint8_t extract_bits_from_buffer(const uint8_t *buffer, uint16_t offset, uint8_t size) {
    uint16_t byte_index = offset / 8;
    uint8_t bit_index = offset % 8;
    uint16_t mask = (1 << size) - 1;
    return (buffer[byte_index] >> bit_index) & mask;
}

void set_bits_in_endpoint_buffer(uint8_t *buffer, uint16_t offset, uint8_t size) {
    for (uint8_t bit = 0; bit < size; bit++) {
        uint16_t current_offset = offset + bit;
        uint16_t byte_index = current_offset / 8;
        uint8_t bit_index = current_offset % 8;
        buffer[byte_index] |= (1 << bit_index);
    }
}

void clear_bits_in_endpoint_buffer(uint8_t *buffer, uint16_t offset, uint8_t size) {
    for (uint8_t bit = 0; bit < size; bit++) {
        uint16_t current_offset = offset + bit;
        uint16_t byte_index = current_offset / 8;
        uint8_t bit_index = current_offset % 8;
        buffer[byte_index] &= ~(1 << bit_index);
    }
}

EndpointDescriptor* find_endpoint_by_id(uint8_t endpoint_id) {
    for (int i = 0; i < MAX_ENDPOINTS; i++) {
        uintptr_t in_ep = atomic_load(&endpoint_descriptors[i].in_endpoint);
        uintptr_t out_ep = atomic_load(&endpoint_descriptors[i].out_endpoint);
        if (in_ep == endpoint_id || out_ep == endpoint_id) {
            return &endpoint_descriptors[i];
        }
    }
    return NULL;
}


bool insert_data_at_offset(uint8_t *buffer, size_t buffer_size, size_t offset,
                           const uint8_t *data, size_t data_size) {
    if (offset + data_size > buffer_size) {
        return false;
    }
    memcpy(buffer + offset, data, data_size);
    return true;
}

void pack_bits_into_bytes(const uint16_t *states, size_t num_buttons,
                          uint8_t *buffer, size_t buffer_size) {
    size_t required_size = (num_buttons / 8) + ((num_buttons % 8) ? 1 : 0);
    if (buffer_size < required_size) {
        if (logger && logger->current_level >= WARNING) {
            log_message(WARNING, __func__,
                        (const uint8_t *)"Insufficient buffer size for packing bits.", 43);
        }
        return;
    }

    memset(buffer, 0, buffer_size);

    for (size_t i = 0; i < num_buttons; i++) {
        if (states[i] & 0x01) {
            buffer[i / 8] |= (1 << (i % 8));
        }
    }
}

void get_button_states(EndpointDescriptor *endpoint, uint8_t *state_buffer, size_t buffer_size) {
    if (endpoint == NULL || endpoint->mouse_report_data == NULL) {
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__,
                        (const uint8_t *)"Invalid endpoint or mouse_report_data is NULL", 47);
        }
        return;
    }
    pack_bits_into_bytes(endpoint->mouse_report_data->button_states,
                         MAX_BUTTONS, state_buffer, buffer_size);
}

void get_button_locks(EndpointDescriptor *endpoint, uint8_t *lock_buffer, size_t buffer_size) {
    if (endpoint == NULL || endpoint->mouse_report_data == NULL) {
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__,
                        (const uint8_t *)"Invalid endpoint or mouse_report_data is NULL", 47);
        }
        return;
    }
    pack_bits_into_bytes(endpoint->mouse_report_data->button_locks,
                         MAX_BUTTONS, lock_buffer, buffer_size);
}

bool get_axis_locks(EndpointDescriptor *endpoint, uint8_t *axis_lock_buffer, size_t buffer_size) {
    if (endpoint == NULL || endpoint->mouse_report_data == NULL) {
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__,
                        (const uint8_t *)"Invalid endpoint or mouse_report_data is NULL", 47);
        }
        return false;
    }

    if (buffer_size < 2) {
        if (logger && logger->current_level >= WARNING) {
            log_message(WARNING, __func__,
                        (const uint8_t *)"Insufficient buffer size for axis locks.", 46);
        }
        return false;
    }

    axis_lock_buffer[0] = endpoint->mouse_report_data->axis_lock_x;
    axis_lock_buffer[1] = endpoint->mouse_report_data->axis_lock_y;

    return true;
}


void Get_Actual_button_states(MouseReportData *mouse_data,
                              const uint8_t *buffer, size_t buffer_length,
                              uint16_t offset_shift_bits) {
    if (mouse_data == NULL || buffer == NULL) {
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__,
                        (const uint8_t *)"mouse_data or buffer is NULL in Get_Actual_button_states",
                        47);
        }
        return;
    }

    // Use size_t for the loop
    for (size_t btn = 0; btn < MAX_BUTTONS; btn++) {
        uint16_t button_bit_position = mouse_data->button_offsets[btn] + offset_shift_bits;
        uint16_t byte_pos = button_bit_position / 8;
        uint8_t bit_pos = button_bit_position % 8;

        if (byte_pos < buffer_length) {
            uint8_t buffer_value = buffer[byte_pos];
            uint8_t bit_mask = (1 << bit_pos);
            uint8_t button_state = (buffer_value & bit_mask) ? 1 : 0;
            mouse_data->cached_button_states[btn] = button_state;
        } else {
            mouse_data->cached_button_states[btn] = 0;
            if (logger && logger->current_level >= WARNING) {
                char log_msg[128];
                snprintf(log_msg, sizeof(log_msg),
                         "Button %zu bit position (%u) out of buffer bounds (buffer_length=%zu).",
                         btn + 1, button_bit_position, buffer_length);
                log_message(WARNING, __func__, (const uint8_t *)log_msg, strlen(log_msg));
            }
        }
    }
}

int get_endpoint_descriptors(uint8_t ep_num, int *desc_indices, int max_entries) {
    if (ep_num >= MAX_ENDPOINTS) {
        if (logger && logger->current_level >= WARNING) {
            char log_buffer[128];
            snprintf(log_buffer, sizeof(log_buffer),
                     "Attempted to retrieve descriptors for invalid endpoint number: %u",
                     ep_num);
            log_message(WARNING, __func__, (const uint8_t *)log_buffer, strlen(log_buffer));
        }
        return 0;
    }

    int count = 0;
    for (int j = 0; j < MAX_DESCRIPTOR_ENTRIES && count < max_entries; j++) {
        int desc_index = endpoint_lookup[ep_num][j];
        if (desc_index != -1) {
            if (desc_index < 0 || desc_index >= MAX_ENDPOINT_DESCRIPTORS) {
                if (logger && logger->current_level >= WARNING) {
                    char log_buffer[128];
                    snprintf(log_buffer, sizeof(log_buffer),
                             "Descriptor index %d out of bounds for endpoint %u",
                             desc_index, ep_num);
                    log_message(WARNING, __func__, (const uint8_t *)log_buffer,
                                strlen(log_buffer));
                }
                continue;
            }
            desc_indices[count++] = desc_index;
        }
    }

    return count;
}

void clear_bit_in_buffer(uint8_t *buffer, size_t buffer_size, size_t bit_pos) {
    if (bit_pos >= buffer_size * 8) {
        if (logger && logger->current_level >= ERROR) {
            char log_msg[64];
            snprintf(log_msg, sizeof(log_msg),
                     "Error: Bit position %zu out of buffer bounds.", bit_pos);
            log_message(ERROR, __func__, (const uint8_t *)log_msg, strlen(log_msg));
        }
        return;
    }
    size_t byte_pos = bit_pos / 8;
    size_t bit_in_byte = bit_pos % 8;
    buffer[byte_pos] &= ~(1 << bit_in_byte);
}

void clear_data_in_buffer(uint8_t *buffer, size_t buffer_size, size_t byte_offset, size_t size) {
    if (byte_offset + size > buffer_size) {
        if (logger && logger->current_level >= ERROR) {
            char log_msg[64];
            snprintf(log_msg, sizeof(log_msg),
                     "Error: Data range [%zu, %zu] out of buffer bounds.",
                     byte_offset, byte_offset + size);
            log_message(ERROR, __func__, (const uint8_t *)log_msg, strlen(log_msg));
        }
        return;
    }
    memset(buffer + byte_offset, 0, size);
}

void set_bit_in_buffer(uint8_t *buffer, size_t buffer_size, size_t bit_pos) {
    if (bit_pos >= buffer_size * 8) {
        if (logger && logger->current_level >= ERROR) {
            char log_msg[64];
            snprintf(log_msg, sizeof(log_msg),
                     "Error: Bit position %zu out of buffer bounds.", bit_pos);
            log_message(ERROR, __func__, (const uint8_t *)log_msg, strlen(log_msg));
        }
        return;
    }
    size_t byte_pos = bit_pos / 8;
    size_t bit_in_byte = bit_pos % 8;
    buffer[byte_pos] |= (1 << bit_in_byte);
}

void write_pending_move(EndpointDescriptor *endpoint, int16_t x_move, int16_t y_move) {
    if (!endpoint || !endpoint->mouse_report_data) {
        return;
    }
    MouseReportData *mouse_data = endpoint->mouse_report_data;

    if (xSemaphoreTake(frame_mutex, portMAX_DELAY) == pdTRUE) { // Acquire frame_mutex
        mouse_data->pending_x_move = x_move;
        mouse_data->pending_y_move = y_move;
        xSemaphoreGive(frame_mutex); // Release mutex
    }
}


void write_pending_wheel_move(EndpointDescriptor *endpoint, int8_t wheel_move) {
    if (!endpoint || !endpoint->mouse_report_data) {
        return;
    }
    MouseReportData *mouse_data = endpoint->mouse_report_data;

    if (xSemaphoreTake(frame_mutex, portMAX_DELAY) == pdTRUE) { // Acquire frame_mutex
        mouse_data->pending_wheel_move = wheel_move;
        xSemaphoreGive(frame_mutex); // Release mutex
    }
}


void set_button_state(EndpointDescriptor *endpoint, uint16_t button, bool state) {
    if (!endpoint || !endpoint->mouse_report_data) {
        return;
    }
    MouseReportData *mouse_data = endpoint->mouse_report_data;

    if (button < BUTTON_LEFT || button > BUTTON_MAX) {
        if (logger && logger->current_level >= WARNING) {
            char log_msg[64];
            snprintf(log_msg, sizeof(log_msg), "Button %u is out of range.", button);
            log_message(WARNING, __func__, (const uint8_t *)log_msg, strlen(log_msg));
        }
        return;
    }

    uint16_t button_index = button - 1;
    atomic_store(&mouse_data->button_states[button_index], state ? 1 : 0);
    
    if (!state) {
        clear_button_in_last_cached_frame(endpoint, button);
    }
}

void set_button_lock(EndpointDescriptor *endpoint, uint16_t button_enum, uint8_t lock_state) {
    if (!endpoint || !endpoint->mouse_report_data) {
        return;
    }
    MouseReportData *mouse_data = endpoint->mouse_report_data;

    if (button_enum < BUTTON_LEFT || button_enum > MAX_BUTTONS) {
        if (logger && logger->current_level >= ERROR) {
            const char *error_message = "Invalid button_enum value";
            log_message(ERROR, __func__, (const uint8_t *)error_message,
                        strlen(error_message));
        }
        return;
    }

    if (xSemaphoreTake(frame_mutex, portMAX_DELAY) == pdTRUE) { // Acquire frame_mutex
        uint16_t button_index = button_enum - 1;
        mouse_data->button_locks[button_index] = lock_state;
        xSemaphoreGive(frame_mutex); // Release mutex
    }
}


const char* get_axis_lock_name(AxisLocks axis_lock_enum) {
    switch (axis_lock_enum) {
        case AXIS_LOCK_MX:
            return "axis_lock_x(";
        case AXIS_LOCK_MY:
            return "axis_lock_y(";
        default:
            return "UNKNOWN_AXIS_LOCK";
    }
}

void set_axis_lock_x(EndpointDescriptor *endpoint, bool lock) {
    if (xSemaphoreTake(frame_mutex, portMAX_DELAY) == pdTRUE) {
        endpoint->mouse_report_data->axis_lock_x = lock ? 1 : 0;
        xSemaphoreGive(frame_mutex);
    }
}

void set_axis_lock_y(EndpointDescriptor *endpoint, bool lock) {
    if (xSemaphoreTake(frame_mutex, portMAX_DELAY) == pdTRUE) {
        endpoint->mouse_report_data->axis_lock_y = lock ? 1 : 0;
        xSemaphoreGive(frame_mutex);
    }
}

void handle_com_command(DeviceInfo *dev_info, uint8_t *buffer, uint16_t length) {
    uint8_t ep_id = dev_info->last_ep;

    if (ep_id == 0x00) {
        if (logger && logger->current_level >= DEBUG) {
            const char *msg = "Invalid last_ep value. Command not handled.";
            log_message(DEBUG, __func__, (const uint8_t *)msg, strlen(msg));
        }
        return;
    }

    EndpointDescriptor *endpoint = find_endpoint_by_id(ep_id);
    if (endpoint == NULL) {
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__,
                        (const uint8_t *)"Failed to find EndpointDescriptor for last_ep.", 46);
        }
        return;
    }

    if (!add_to_queue(0, ep_id, buffer, length, true, false)) {
        if (logger && logger->current_level >= ERROR) {
            const char *error_msg = "Failed to add COM command to queue.";
            log_message(ERROR, __func__, (const uint8_t *)error_msg, strlen(error_msg));
        }
    }

    // Optionally, submit a frame commit if necessary
    uint8_t ep_num = ep_id & 0x0F;
    FrameBuilder_SubmitCommit(0, ep_num, endpoint, buffer, length);
}


void clear_button_in_last_cached_frame(EndpointDescriptor *endpoint, MouseButtons button_enum) {
    if (!endpoint || !endpoint->mouse_report_data) {
        log_message(ERROR, __func__,
                    (const uint8_t *)"[ERROR] Invalid endpoint or mouse_report_data is NULL", 60);
        return;
    }
    if (button_enum < BUTTON_LEFT || button_enum > MAX_BUTTONS) {
        log_message(WARNING, __func__,
                    (const uint8_t *)"[WARNING] button_enum out of range in clear_button_in_last_cached_frame",
                    70);
        return;
    }

    MouseReportData *mouse_data = endpoint->mouse_report_data;
    uint16_t offset_shift_bits = endpoint->has_report_id ? 8 : 0;
    uint16_t button_index = button_enum - 1;

    uint16_t effective_offset_bits = mouse_data->button_offsets[button_index] + offset_shift_bits;
    clear_bit_in_buffer(endpoint->cached_frame, endpoint->cached_frame_length, effective_offset_bits);

}


// We still use this for final commit
void commit_frame_changes_with_cached_frame(uint8_t ep_num, EndpointDescriptor *ep_desc) {
    const uint8_t busid = 0;
    FrameBuilder_SubmitCommit(busid, ep_num, ep_desc, NULL, 0);
}

static bool mouse_has_pending_changes(const MouseReportData *mouse_data)
{
    if (!mouse_data) {
        return false;
    }

    if (mouse_data->pending_x_move != 0 ||
        mouse_data->pending_y_move != 0 ||
        mouse_data->pending_wheel_move != 0)
    {
        return true;
    }
    if (mouse_data->axis_lock_x != 0 || mouse_data->axis_lock_y != 0) {
        return true;
    }

    // Use size_t for these loops, fix off-by-one
    for (size_t btn = 0; btn < MAX_BUTTONS; btn++) {
        if (mouse_data->button_locks[btn] == 1) {
            return true;
        }
    }
    for (size_t btn = 0; btn < MAX_BUTTONS; btn++) {
        if (mouse_data->button_states[btn] != mouse_data->actual_button_states[btn]) {
            return true;
        }
    }
    return false;
}



void handle_endpoint_transfer(const uint8_t *data, uint16_t length) {
    if (length < 2) {
        return;
    }

    uint8_t busid = data[0];
    uint8_t ep_address = data[1];
    uint8_t ep_num = ep_address & 0x0F; // Extract endpoint number (1-based)

    // Validate endpoint number
    if (ep_num == 0 || ep_num > MAX_ENDPOINTS) {
        return;
    }

    // Adjust to 0-based index for structs
    uint8_t ep_index = ep_num - 1;

    // Get the descriptor using 0-based ep_index
    EndpointDescriptor *ep_desc = &endpoint_descriptors[ep_index];

    uint16_t data_offset = 2; // First two bytes are busid and ep_address
    uint16_t copy_length = (length > data_offset) ? (length - data_offset) : 0;
    const uint8_t *input_data = (copy_length > 0) ? &data[data_offset] : NULL;

    if (input_data) {
        // Handle input data
    }

    // If it's a mouse:
    if (ep_desc->is_mouse) {
        // Atomically load the current mouse_endpoint
        uintptr_t current = atomic_load(&mouse_endpoint_atomic);
        if (current != (uintptr_t)ep_desc) {
            atomic_store(&mouse_endpoint_atomic, (uintptr_t)ep_desc);
        }

        MouseReportData *mouse_data = ep_desc->mouse_report_data;
        if (!mouse_data) {
            return;
        }

        Get_Actual_button_states(mouse_data, input_data, copy_length, 
                                 ep_desc->has_report_id ? 8 : 0);

        memcpy(mouse_data->actual_button_states,
               mouse_data->cached_button_states,
               sizeof(mouse_data->actual_button_states));

        get_all_catches(ep_desc);

        if (!mouse_has_pending_changes(mouse_data)) {
            if (input_data && copy_length > 0) {
                FrameBuilder_SubmitCommit(busid, ep_address, ep_desc, input_data, copy_length);

                if (copy_length <= MAX_DESCRIPTOR_SIZE) {
                    memcpy(ep_desc->cached_frame, input_data, copy_length);
                    ep_desc->cached_frame_length = copy_length;
                    ep_desc->last_frame_was_empty = is_frame_empty(input_data, copy_length);
                }
            }
            return; // Mouse has no pending changes, so we're done
        }

        // Handle pending changes and commit frame
        FrameBuilder_SubmitCommit(busid, ep_address, ep_desc, input_data, copy_length);


        
        
    } else {
        // Non-mouse => pass directly
        if (input_data && copy_length > 0) {
            FrameBuilder_SubmitCommit(busid, ep_address, ep_desc, input_data, copy_length);
        }
    }
}






bool is_frame_empty(const uint8_t *buffer, uint16_t length) {
    for (uint16_t i = 0; i < length; i++) {
        if (buffer[i] != 0) {
            return false;
        }
    }
    return true;
}

// Corrected commit_frame_changes Function
void commit_frame_changes(uint8_t busid, uint8_t ep_address, EndpointDescriptor *ep_desc,
                          const uint8_t *input_data, uint16_t input_length) {
    if (!ep_desc) return;

    uint8_t final_buffer[MAX_DESCRIPTOR_SIZE];
    memset(final_buffer, 0, sizeof(final_buffer));

    // Determine the base frame and its length
    const uint8_t *base_frame = (input_data && input_length > 0)
                                ? input_data
                                : ep_desc->cached_frame;
    uint16_t base_length = (input_data && input_length > 0)
                            ? input_length
                            : ep_desc->cached_frame_length;

    // Copy data to the final buffer
    uint16_t length_to_copy = (base_length < MAX_DESCRIPTOR_SIZE)
                                ? base_length
                                : MAX_DESCRIPTOR_SIZE;
    memcpy(final_buffer, base_frame, length_to_copy);

    // Apply locks and changes
    bool frame_is_empty_local = apply_locks_and_changes(ep_desc, final_buffer, length_to_copy);

    // Skip sending if the frame is empty and the last one was also empty
    if (frame_is_empty_local && ep_desc->last_frame_was_empty) {
        return;
    }

    // Update the last frame empty flag
    ep_desc->last_frame_was_empty = frame_is_empty_local;

    // Update cached frame
    update_cached_frame(ep_desc, final_buffer, length_to_copy);

    // Add to queue using the correct ep_address with 'from_isr = false'
    add_to_queue(busid, ep_address, final_buffer, length_to_copy, false, false); // <--- Fixed 'from_isr' parameter
}







static bool get_bit_from_buffer(const uint8_t *buffer, size_t buffer_size, size_t bit_pos)
{
    if (!buffer || bit_pos >= buffer_size * 8) {
        return false;
    }
    size_t byte_pos = bit_pos / 8;
    size_t bit_in_byte = bit_pos % 8;
    return (buffer[byte_pos] & (1 << bit_in_byte)) != 0;
}

void zero_axis_in_buffer(uint8_t *buffer, size_t buffer_length,
                         uint16_t bit_offset, uint8_t axis_size_bits)
{
    if (!buffer) {
        return;
    }
    uint16_t end_bit = bit_offset + axis_size_bits;
    for (uint16_t bit_pos = bit_offset; bit_pos < end_bit; bit_pos++) {
        if (bit_pos >= buffer_length * 8) {
            break;
        }
        size_t byte_index = bit_pos / 8;
        uint8_t bit_index = bit_pos % 8;
        buffer[byte_index] &= ~(1 << bit_index);
    }
}


static inline void write_axis_value(uint8_t *buffer, 
                                    uint16_t buffer_length, 
                                    uint16_t offset, 
                                    uint8_t size, 
                                    int16_t value, 
                                    const char *axis_name)
{
    int16_t tmpVal = (int16_t)(value);
    uint16_t mask = (1 << size) - 1;
    uint16_t shifted = tmpVal & mask;

    for (uint8_t bit = 0; bit < size; bit++) {
        uint16_t bitPos = offset + bit;
        if (bitPos >= buffer_length * 8) {
            break; // Prevent buffer overflow
        }

        size_t byteIndex = bitPos / 8;
        uint8_t bitIndex = bitPos % 8;
        uint8_t bitVal = (shifted & (1 << bit)) ? 1 : 0;

        if (bitVal) {
            buffer[byteIndex] |= (1 << bitIndex);
        } else {
            buffer[byteIndex] &= ~(1 << bitIndex);
        }
    }
}

bool apply_locks_and_changes(EndpointDescriptor *ep_desc,
                             uint8_t *buffer, uint16_t buffer_length)
{
    if (!ep_desc || !ep_desc->is_mouse)
    {
        return false;
    }

    MouseReportData *mouse_data = ep_desc->mouse_report_data;
    uint16_t offset_shift_bits = (ep_desc->has_report_id) ? 8 : 0;

    // Acquire mutex to safely read and modify shared data
    if (xSemaphoreTake(frame_mutex, portMAX_DELAY) != pdTRUE) {
        return false; // Failed to acquire mutex
    }

    // X Axis
    if (mouse_data->axis_lock_x) {
        zero_axis_in_buffer(buffer, buffer_length,
                            mouse_data->x_offset + offset_shift_bits,
                            mouse_data->x_size);
    }

    if (mouse_data->pending_x_move != 0) {
        write_axis_value(buffer, buffer_length,
                         mouse_data->x_offset + offset_shift_bits,
                         mouse_data->x_size,
                         mouse_data->pending_x_move, "X");
        mouse_data->pending_x_move = 0;
    }

    // Y Axis
    if (mouse_data->axis_lock_y) {
        zero_axis_in_buffer(buffer, buffer_length,
                            mouse_data->y_offset + offset_shift_bits,
                            mouse_data->y_size);
    }

    if (mouse_data->pending_y_move != 0) {
        write_axis_value(buffer, buffer_length,
                         mouse_data->y_offset + offset_shift_bits,
                         mouse_data->y_size,
                         mouse_data->pending_y_move, "Y");
        mouse_data->pending_y_move = 0;
    }

    // Wheel
    if (mouse_data->pending_wheel_move != 0) {
        write_axis_value(buffer, buffer_length,
                         mouse_data->wheel_offset + offset_shift_bits,
                         mouse_data->wheel_size,
                         mouse_data->pending_wheel_move, "Wheel");
        mouse_data->pending_wheel_move = 0;
    }

    // Buttons
    for (size_t btn = 0; btn < MAX_BUTTONS; btn++) {
        bool locked = (mouse_data->button_locks[btn] == 1);
        bool local_pressed = (mouse_data->button_states[btn] == 1);

        uint16_t bit_offset = mouse_data->button_offsets[btn] + offset_shift_bits;
        bool host_pressed = get_bit_from_buffer(buffer, buffer_length, bit_offset);

        bool final_pressed = locked ? false : (local_pressed ? true : host_pressed);

        if (final_pressed) {
            set_bit_in_buffer(buffer, buffer_length, bit_offset);
        } else {
            clear_bit_in_buffer(buffer, buffer_length, bit_offset);
        }
    }

    bool frame_is_empty_local = is_frame_empty(buffer, buffer_length);

    // Release mutex after modifications
    xSemaphoreGive(frame_mutex);

    return frame_is_empty_local;
}
