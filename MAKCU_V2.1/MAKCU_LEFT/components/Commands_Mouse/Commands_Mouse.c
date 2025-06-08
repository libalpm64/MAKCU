#include "Commands_Mouse.h"

CachedFrame last_cached_frame = { {0}, 0 };

bool frame_is_empty = false;

MouseInstance g_mice[MAX_MICE] = {
    [0 ... MAX_MICE-1] = {
        .in_use = false,
        .ep_desc = NULL,
        .ep_num = -1,
        .ep_active = false,
        .last_frame_was_empty = false
    }
};

int active_mouse_index = -1;

SemaphoreHandle_t g_mice_lock = NULL;

int find_mouse_index_by_descriptor(EndpointDescriptor *desc);

void init_mice_lock(void) {
    if (!g_mice_lock) {
        g_mice_lock = xSemaphoreCreateMutex();
    }
}

void lock_mice_array(void) {
    if (g_mice_lock) {
        xSemaphoreTake(g_mice_lock, portMAX_DELAY);
    }
}

void unlock_mice_array(void) {
    if (g_mice_lock) {
        xSemaphoreGive(g_mice_lock);
    }
}

void set_mouse_endpoint_active(int index) {
    if (index >= 0 && index < MAX_MICE) {
        atomic_store(&g_mice[index].in_use, true);
    }
}

void activate_mouse(int index)
{
    if (index < 0 || index >= MAX_MICE) {
        if (logger && logger->current_level >= DEBUG) {
            char dbg[80];
            snprintf(dbg, sizeof(dbg),
                     "activate_mouse called with invalid index=%d", index);
            log_message(DEBUG, __func__, (const uint8_t *)dbg, strlen(dbg));
        }
        return;
    }

    lock_mice_array();

    if (logger && logger->current_level >= DEBUG) {
        char dbg[80];
        snprintf(dbg, sizeof(dbg),
                 "Activating mouse %d (was_in_use=%s)",
                 index, atomic_load(&g_mice[index].in_use) ? "true" : "false");
        log_message(DEBUG, __func__, (const uint8_t *)dbg, strlen(dbg));
    }

    atomic_store(&g_mice[index].in_use, true);
    g_mice[index].ep_active = true;

    // Mark this as the single active mouse
    int old_active = active_mouse_index;
    active_mouse_index = index;

    unlock_mice_array();

    if (logger && logger->current_level >= INFO) {
        char msg[120];
        snprintf(msg, sizeof(msg), 
                 "Activated mouse %d as active_mouse_index (old active was %d).", 
                 index, old_active);
        log_message(INFO, __func__, (const uint8_t *)msg, strlen(msg));
    }
}

void deactivate_mouse(int index)
{
    if (index < 0 || index >= MAX_MICE) {
        return;
    }
    lock_mice_array();

    atomic_store(&g_mice[index].in_use, false);
    g_mice[index].ep_active = false;

    // If this was the active mouse, unset it
    if (active_mouse_index == index) {
        active_mouse_index = -1;
    }

    unlock_mice_array();

    if (logger && logger->current_level >= INFO) {
        char msg[80];
        snprintf(msg, sizeof(msg), "Deactivated mouse %d.", index);
        log_message(INFO, __func__, (const uint8_t *)msg, strlen(msg));
    }
}


int find_mouse_index_by_descriptor(EndpointDescriptor *desc) {
    if (!desc) return -1;

    for (int i = 0; i < MAX_MICE; i++) {
        // Remove the in_use check:
        if (g_mice[i].ep_desc == desc) {
            return i;
        }
    }
    return -1;
}

void initialize_endpoint_lookup() {
    // If we haven’t already, create our lock
    init_mice_lock();

    // Initialize the endpoint lookup table
    for (int i = 0; i < MAX_ENDPOINTS; i++) {
        for (int j = 0; j < MAX_DESCRIPTOR_ENTRIES; j++) {
            endpoint_lookup[i][j] = -1;
        }
    }

    // Loop through each endpoint descriptor
    for (int i = 0; i < MAX_ENDPOINTS; i++) {
        uint8_t in_ep_address = endpoint_descriptors[i].in_endpoint;
        uint8_t ep_num = in_ep_address & 0x0F;

        // Skip EP 0 or out-of-bounds
        if (ep_num == 0 || ep_num >= MAX_ENDPOINTS) {
            continue;
        }

        // If it's a mouse endpoint, store it
        if (endpoint_descriptors[i].is_mouse) {
            // Add the index to endpoint_lookup
            int j = 0;
            while ((j < MAX_DESCRIPTOR_ENTRIES) && (endpoint_lookup[ep_num][j] != -1)) {
                j++;
            }
            if (j < MAX_DESCRIPTOR_ENTRIES) {
                endpoint_lookup[ep_num][j] = i;
            }

            // Also place the descriptor into g_mice[] if there's an empty slot
            lock_mice_array();
            for (int k = 0; k < MAX_MICE; k++) {
                if (!atomic_load(&g_mice[k].in_use) && (g_mice[k].ep_desc == NULL)) {
                    g_mice[k].ep_desc = &endpoint_descriptors[i];
                    unlock_mice_array();

                    if (logger && logger->current_level >= INFO) {
                        char msg[128];
                        snprintf(msg, sizeof(msg),
                                 "Assigned mouse endpoint descriptor %d to g_mice[%d]. Not yet active.",
                                 i, k);
                        log_message(INFO, __func__, (const uint8_t *)msg, strlen(msg));
                    }

                    goto done_assign; 
                }
            }
            unlock_mice_array();
done_assign:;
        }
    }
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
        if (endpoint_descriptors[i].in_endpoint == endpoint_id ||
            endpoint_descriptors[i].out_endpoint == endpoint_id) {
            return &endpoint_descriptors[i];
        }
    }
    return NULL;
}

bool insert_data_at_offset(uint8_t *buffer, size_t buffer_size, size_t offset, const uint8_t *data, size_t data_size) {
    if (offset + data_size > buffer_size) {
        return false;
    }
    memcpy(buffer + offset, data, data_size);
    return true;
}

void pack_bits_into_bytes(const uint16_t *states, size_t num_buttons, uint8_t *buffer, size_t buffer_size) {
    size_t required_size = (num_buttons / 8) + ((num_buttons % 8) ? 1 : 0);
    if (buffer_size < required_size) {
        if (logger && logger->current_level >= WARNING) {
            log_message(WARNING, __func__, (const uint8_t *)"Insufficient buffer size for packing bits.", 43);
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
            log_message(ERROR, __func__, (const uint8_t *)"Invalid endpoint or mouse_report_data is NULL", 47);
        }
        return;
    }
    pack_bits_into_bytes(endpoint->mouse_report_data->button_states, MAX_BUTTONS, state_buffer, buffer_size);
}

void get_button_locks(EndpointDescriptor *endpoint, uint8_t *lock_buffer, size_t buffer_size) {
    if (endpoint == NULL || endpoint->mouse_report_data == NULL) {
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__, (const uint8_t *)"Invalid endpoint or mouse_report_data is NULL", 47);
        }
        return;
    }
    pack_bits_into_bytes(endpoint->mouse_report_data->button_locks, MAX_BUTTONS, lock_buffer, buffer_size);
}

bool get_axis_locks(EndpointDescriptor *endpoint, uint8_t *axis_lock_buffer, size_t buffer_size) {
    if (endpoint == NULL || endpoint->mouse_report_data == NULL) {
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__, (const uint8_t *)"Invalid endpoint or mouse_report_data is NULL", 47);
        }
        return false;
    }

    if (buffer_size < 2) {
        if (logger && logger->current_level >= WARNING) {
            log_message(WARNING, __func__, (const uint8_t *)"Insufficient buffer size for axis locks.", 46);
        }
        return false;
    }

    axis_lock_buffer[0] = endpoint->mouse_report_data->axis_lock_x;
    axis_lock_buffer[1] = endpoint->mouse_report_data->axis_lock_y;

    return true;
}


void Get_Actual_button_states(MouseReportData *mouse_data, const uint8_t *buffer, size_t buffer_length, uint16_t offset_shift_bits) {
    if (mouse_data == NULL || buffer == NULL) {
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__, (const uint8_t *)"mouse_data or buffer is NULL in Get_Actual_button_states", 47);
        }
        return;
    }

    // Log initial state
    if (logger && logger->current_level >= DEBUG) {
        char initial_log[128];
        snprintf(initial_log, sizeof(initial_log),
                 "Starting Get_Actual_button_states with offset_shift_bits: %u, buffer_length: %zu",
                 offset_shift_bits, buffer_length);
        log_message(DEBUG, __func__, (const uint8_t *)initial_log, strlen(initial_log));


        // Optionally, log the entire buffer in hexadecimal
        char buffer_log[256] = {0};
        strcat(buffer_log, "Buffer Content: ");
        for (size_t i = 0; i < buffer_length; i++) {
            char byte_str[4];
            snprintf(byte_str, sizeof(byte_str), "%02X ", buffer[i]);
            strcat(buffer_log, byte_str);
        }
        log_message(DEBUG, __func__, (const uint8_t *)buffer_log, strlen(buffer_log)); //
    }

    // Iterate through valid button range (0 to MAX_BUTTONS - 1)
    for (int btn = 0; btn < MAX_BUTTONS; btn++) {  // Correct loop range to avoid invalid index
        uint16_t button_bit_position = mouse_data->button_offsets[btn] + offset_shift_bits;
        uint16_t byte_pos = button_bit_position / 8;
        uint8_t bit_pos = button_bit_position % 8;

        // Debug: Log button bit calculations
        if (logger && logger->current_level >= DEBUG) {
            char btn_log[128];
            snprintf(btn_log, sizeof(btn_log),
                     "Button %d: button_bit_position=%u, byte_pos=%u, bit_pos=%u",
                     btn + 1, button_bit_position, byte_pos, bit_pos);
            log_message(DEBUG, __func__, (const uint8_t *)btn_log, strlen(btn_log));
        }

        if (byte_pos < buffer_length) {
            uint8_t buffer_value = buffer[byte_pos];
            uint8_t bit_mask = (1 << bit_pos);
            uint8_t button_state = (buffer_value & bit_mask) ? 1 : 0;
            mouse_data->cached_button_states[btn] = button_state;

            // Debug: Log the state extraction
            if (logger && logger->current_level >= DEBUG) {
                char state_log[128];
                snprintf(state_log, sizeof(state_log),
                         "Button %d: buffer[%u]=0x%02X, mask=0x%02X, state=%d",
                         btn + 1, byte_pos, buffer_value, bit_mask, button_state);
                log_message(DEBUG, __func__, (const uint8_t *)state_log, strlen(state_log));
            }
        } else {
            mouse_data->cached_button_states[btn] = 0;
            if (logger && logger->current_level >= WARNING) {
                char log_msg[128];
                snprintf(log_msg, sizeof(log_msg),
                         "Button %d bit position (%u) out of buffer bounds (buffer_length=%zu).",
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
                    log_message(WARNING, __func__, (const uint8_t *)log_buffer, strlen(log_buffer));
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

    if (logger && logger->current_level >= DEBUG) {
        char log_msg[64];
        snprintf(log_msg, sizeof(log_msg),
                 "Cleared bit at position %zu in buffer.", bit_pos);
        log_message(DEBUG, __func__, (const uint8_t *)log_msg, strlen(log_msg));
    }
}

void clear_data_in_buffer(uint8_t *buffer, size_t buffer_size, size_t byte_offset, size_t size) {
    if (byte_offset + size > buffer_size) {
        if (logger && logger->current_level >= ERROR) {
            char log_msg[64];
            snprintf(log_msg, sizeof(log_msg),
                     "Error: Data range [%zu, %zu] out of buffer bounds.", byte_offset, byte_offset + size);
            log_message(ERROR, __func__, (const uint8_t *)log_msg, strlen(log_msg));
        }
        return;
    }
    memset(buffer + byte_offset, 0, size);

    if (logger && logger->current_level >= DEBUG) {
        char log_msg[64];
        snprintf(log_msg, sizeof(log_msg),
                 "Cleared data in buffer from offset %zu with size %zu.", byte_offset, size);
        log_message(DEBUG, __func__, (const uint8_t *)log_msg, strlen(log_msg));
    }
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

    if (logger && logger->current_level >= DEBUG) {
        char log_msg[64];
        snprintf(log_msg, sizeof(log_msg),
                 "Set bit at position %zu in buffer.", bit_pos);
        log_message(DEBUG, __func__, (const uint8_t *)log_msg, strlen(log_msg));
    }
}

int find_mouse_index(EndpointDescriptor *endpoint, MouseReportData **mouse_data) {
    if (endpoint == NULL) {
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__, (const uint8_t *)"Error: Endpoint is NULL", 22);
        }
        return -1;
    }

    for (int i = 0; i < MAX_MICE; i++) {
        if (atomic_load(&g_mice[i].in_use) && g_mice[i].ep_desc == endpoint) { 
            if (g_mice[i].ep_desc->mouse_report_data != NULL) {
                *mouse_data = g_mice[i].ep_desc->mouse_report_data;
                return i;
            } else {
                if (logger && logger->current_level >= ERROR) {
                    log_message(ERROR, __func__, (const uint8_t *)"Error: MouseReportData is NULL", 30);
                }
                return -1;
            }
        }
    }

    if (logger && logger->current_level >= ERROR) {
        log_message(ERROR, __func__, (const uint8_t *)"Error: No matching mouse found for the given endpoint", 55);
    }
    return -1;
}



void write_pending_move(EndpointDescriptor *endpoint, int16_t x_move, int16_t y_move)
{
    MouseReportData *mouse_data = NULL;
    int mouse_index = find_mouse_index(endpoint, &mouse_data);

    if (mouse_index == -1 || mouse_data == NULL) {
        return;
    }

    mouse_data->pending_x_move = x_move;
    mouse_data->pending_y_move = y_move;

    if (logger && logger->current_level >= DEBUG) {
        char log_msg[80];
        snprintf(log_msg, sizeof(log_msg), 
                 "Mouse %d: Pending move updated to X: %d, Y: %d", 
                 mouse_index, x_move, y_move);
        log_message(DEBUG, __func__, (const uint8_t *)log_msg, strlen(log_msg));
    }
}



void write_pending_wheel_move(EndpointDescriptor *endpoint, int8_t wheel_move)
{
    MouseReportData *mouse_data = NULL;
    int mouse_index = find_mouse_index(endpoint, &mouse_data);

    if (mouse_index == -1 || mouse_data == NULL) {
        // Error already logged in helper
        return;
    }

    mouse_data->pending_wheel_move = wheel_move;

    if (logger && logger->current_level >= DEBUG) {
        char log_msg[80];
        snprintf(log_msg, sizeof(log_msg), 
                 "Mouse %d: Pending wheel move updated to %d", 
                 mouse_index, wheel_move);
        log_message(DEBUG, __func__, (const uint8_t *)log_msg, strlen(log_msg));
    }
}


void set_button_state(EndpointDescriptor *endpoint, uint16_t button, bool state) {

    if (logger && logger->current_level >= DEBUG) {
        printf("set_button_state called with endpoint: %p, button: %u, state: %s\n", 
               (void *)endpoint, 
               button, 
               state ? "true" : "false");
    }

    MouseReportData *mouse_data = NULL;
    int mouse_index = find_mouse_index(endpoint, &mouse_data);

    if (mouse_index == -1 || mouse_data == NULL) {
        // Error already logged in helper
        return;
    }

    // Ensure the button_enum is within the valid range (1 to BUTTON_MAX)
    if (button < BUTTON_LEFT || button > BUTTON_MAX)
    {
        if (logger && logger->current_level >= WARNING)
        {
            char log_msg[64];
            snprintf(log_msg, sizeof(log_msg), "Button %u is out of range.", button);
            log_message(WARNING, __func__, (const uint8_t *)log_msg, strlen(log_msg));
        }
        return;
    }

    // Convert 1-based button to 0-based index for internal storage
    uint16_t button_index = button - 1;  // 1-based to 0-based index
    mouse_data->button_states[button_index] = state ? 1 : 0;

    if (logger && logger->current_level >= DEBUG) {
        char log_msg[128];
        snprintf(log_msg, sizeof(log_msg), 
                 "Mouse %d: Button %u (Index %u) state set to %s. button_states[%u] = %d", 
                 mouse_index, button, button_index, state ? "pressed" : "released", 
                 button_index, mouse_data->button_states[button_index]);
        log_message(DEBUG, __func__, (const uint8_t *)log_msg, strlen(log_msg));
    }
}





void set_button_lock(EndpointDescriptor *endpoint, uint16_t button_enum, uint8_t lock_state) {
    MouseReportData *mouse_data = NULL;
    int mouse_index = find_mouse_index(endpoint, &mouse_data);

    if (mouse_index == -1 || mouse_data == NULL) {
        // Error already logged in helper
        return;
    }

    // Validate button_enum is within the valid range
    if (button_enum < BUTTON_LEFT || button_enum > MAX_BUTTONS) {
        if (logger && logger->current_level >= ERROR) {
            const char *error_message = "Invalid button_enum value";
            log_message(ERROR, __func__, (const uint8_t *)error_message, strlen(error_message));
        }
        return;
    }

    // Convert to 0-based index
    uint16_t button_index = button_enum - 1; // BUTTON_LEFT (1) -> index 0

    mouse_data->button_locks[button_index] = lock_state;

    if (logger && logger->current_level >= DEBUG) {
        char log_msg[80];
        snprintf(log_msg, sizeof(log_msg), 
                 "Mouse %d: Button %u lock set to %s", 
                 mouse_index, button_enum, lock_state ? "locked" : "unlocked");
        log_message(DEBUG, __func__, (const uint8_t *)log_msg, strlen(log_msg));
    }
}




// Helper Function: Retrieves the axis lock name based on the AxisLocks enum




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

// Function to Set the Lock State for the X Axis
void set_axis_lock_x(EndpointDescriptor *endpoint, bool lock) {
    if (endpoint == NULL || endpoint->mouse_report_data == NULL) {
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__, (const uint8_t *)"Invalid endpoint or mouse_report_data is NULL", 46);
        }
        return;
    }

    endpoint->mouse_report_data->axis_lock_x = lock ? 1 : 0; // Assuming 1 = locked, 0 = unlocked
}

// Function to Set the Lock State for the Y Axis
void set_axis_lock_y(EndpointDescriptor *endpoint, bool lock) {
    if (endpoint == NULL || endpoint->mouse_report_data == NULL) {
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__, (const uint8_t *)"Invalid endpoint or mouse_report_data is NULL", 46);
        }
        return;
    }

    endpoint->mouse_report_data->axis_lock_y = lock ? 1 : 0; // Assuming 1 = locked, 0 = unlocked
}




// The "COM command" handler (for reference)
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
            log_message(ERROR, __func__, (const uint8_t *)"Failed to find EndpointDescriptor for last_ep.", strlen("Failed to find EndpointDescriptor for last_ep."));
        }
        return;
    }

    if (logger && logger->current_level >= INFO) {
        char log_msg[256];
        int log_len = snprintf(log_msg, sizeof(log_msg), "Sending raw bytes to endpoint 0x%02X, length: %u", ep_id, length);
        log_message(INFO, __func__, (const uint8_t *)log_msg, log_len);

        for (int i = 0; i < length; i++) {
            log_len = snprintf(log_msg, sizeof(log_msg), "0x%02X ", buffer[i]);
            log_message(INFO, __func__, (const uint8_t *)log_msg, log_len);
        }
        log_message(INFO, __func__, (const uint8_t *)"\n", 1);
    }

    if (!add_to_queue(0, ep_id, buffer, length, true, false)) {
        if (logger && logger->current_level >= ERROR) {
            const char *error_msg = "Failed to add COM command to queue.";
            log_message(ERROR, __func__, (const uint8_t *)error_msg, strlen(error_msg));
        }
    }
}

void clear_button_in_last_cached_frame(EndpointDescriptor *endpoint, MouseButtons button_enum) {
    if (!endpoint || !endpoint->mouse_report_data) {
        log_message(ERROR, __func__, (const uint8_t *)"[ERROR] Invalid endpoint or mouse_report_data is NULL", 60);
        return;
    }

    // Validate button_enum is within the valid range
    if (button_enum < BUTTON_LEFT || button_enum > MAX_BUTTONS) {
        log_message(WARNING, __func__, (const uint8_t *)"[WARNING] button_enum out of range in clear_button_in_last_cached_frame", 70);
        return;
    }

    MouseReportData *mouse_data = endpoint->mouse_report_data;
    uint16_t offset_shift_bits = endpoint->has_report_id ? 8 : 0;

    // Convert to 0-based index
    uint16_t button_index = button_enum - 1;

    uint16_t effective_offset_bits = mouse_data->button_offsets[button_index] + offset_shift_bits;

    // Clear the specific bit in the last_cached_frame
    clear_bit_in_buffer(last_cached_frame.data, last_cached_frame.length, effective_offset_bits);

    // **Optional Logging for Debugging**
    if (logger && logger->current_level >= DEBUG) {
        char log_msg[64];
        snprintf(log_msg, sizeof(log_msg),
                 "Button %d (Index %d) state cleared in last_cached_frame.", button_enum, button_index);
        log_message(DEBUG, __func__, (const uint8_t *)log_msg, strlen(log_msg));
    }
}


void commit_frame_changes_with_cached_frame(uint8_t ep_num, EndpointDescriptor *ep_desc) {
    const uint8_t busid = 0;
    safe_commit_frame_changes(busid, ep_num, ep_desc, NULL, 0);
}




void handle_endpoint_transfer(const uint8_t *data, uint16_t length)
{
    // Basic logging to see the raw input
    if (logger && logger->current_level >= DEBUG) {
        char dbg[128];
        snprintf(dbg, sizeof(dbg),
                 "handle_endpoint_transfer called. Raw length=%u, data[0]=%02X, data[1]=%02X",
                 length, data[0], data[1]);
        log_message(DEBUG, __func__, (const uint8_t *)dbg, strlen(dbg));
    }

    // Parse bus ID and endpoint address
    uint8_t busid      = data[0];
    uint8_t ep_address = data[1];
    uint8_t ep_num     = ep_address & 0x0F;

    if (logger && logger->current_level >= DEBUG) {
        char dbg2[96];
        snprintf(dbg2, sizeof(dbg2),
                 "Parsed busid=%u, ep_address=0x%02X, ep_num=%u",
                 busid, ep_address, ep_num);
        log_message(DEBUG, __func__, (const uint8_t *)dbg2, strlen(dbg2));
    }

    // Validate endpoint number
    if (ep_num >= MAX_ENDPOINTS) {
        if (logger && logger->current_level >= INFO) {
            char msg_buffer[64];
            snprintf(msg_buffer, sizeof(msg_buffer),
                     "Invalid endpoint number: %u", ep_num);
            log_message(INFO, __func__, (const uint8_t *)msg_buffer, strlen(msg_buffer));
        }
        return;
    }

    // Look up all descriptors for this ep_num
    int desc_indices[MAX_DESCRIPTOR_ENTRIES];
    int num_descriptors = get_endpoint_descriptors(ep_num, desc_indices, MAX_DESCRIPTOR_ENTRIES);

    if (logger && logger->current_level >= DEBUG) {
        char dbg3[80];
        snprintf(dbg3, sizeof(dbg3),
                 "Found %d descriptor(s) for ep_num=%u", num_descriptors, ep_num);
        log_message(DEBUG, __func__, (const uint8_t *)dbg3, strlen(dbg3));
    }

    // Calculate how much data is for the actual input report
    uint16_t data_offset = 2;  // first two bytes are busid/ep_address
    uint16_t copy_length = (length > data_offset) ? (length - data_offset) : 0;
    const uint8_t *input_data = (copy_length > 0) ? &data[data_offset] : NULL;

    if (logger && logger->current_level >= DEBUG) {
        char dbg4[96];
        snprintf(dbg4, sizeof(dbg4),
                 "data_offset=%u, copy_length=%u", data_offset, copy_length);
        log_message(DEBUG, __func__, (const uint8_t *)dbg4, strlen(dbg4));
    }

    // Iterate through all descriptors for this endpoint
    for (int i = 0; i < num_descriptors; i++) {
        int desc_index = desc_indices[i];
        EndpointDescriptor *ep_desc = &endpoint_descriptors[desc_index];
        if (!ep_desc) {
            continue;
        }

        if (logger && logger->current_level >= DEBUG) {
            char dbg5[80];
            snprintf(dbg5, sizeof(dbg5),
                     "Processing descriptor index=%d for ep_num=%u",
                     desc_index, ep_num);
            log_message(DEBUG, __func__, (const uint8_t *)dbg5, strlen(dbg5));
        }

        // Optional info log about whether we found a report ID
        if (logger && logger->current_level >= INFO) {
            const char *report_status = ep_desc->has_report_id
                ? "Report ID found: YES"
                : "Report ID found: NO";
            log_message(INFO, __func__, (const uint8_t *)report_status, strlen(report_status));
        }

        // If it's a mouse descriptor, update mouse data
        MouseReportData *mouse_data = ep_desc->mouse_report_data;
        if (mouse_data) {
            // Parse button states
            Get_Actual_button_states(mouse_data, input_data, copy_length,
                                     ep_desc->has_report_id ? 8 : 0);
            memcpy(mouse_data->actual_button_states,
                   mouse_data->cached_button_states,
                   sizeof(mouse_data->actual_button_states));

            if (logger && logger->current_level >= DEBUG) {
                char actual_states_log[256] = "Actual Button States: ";
                for (int btn = 0; btn < MAX_BUTTONS; btn++) {
                    snprintf(actual_states_log + strlen(actual_states_log),
                             sizeof(actual_states_log) - strlen(actual_states_log),
                             "B%d:%s ", btn + 1,
                             mouse_data->actual_button_states[btn] ? "Pressed" : "Released");
                }
                log_message(DEBUG, __func__, (const uint8_t *)actual_states_log, strlen(actual_states_log));
            }
        }

int mouse_idx = find_mouse_index_by_descriptor(ep_desc);
if (mouse_idx >= 0) {
    // Deactivate all other mice (single active policy)
    for (int j = 0; j < MAX_MICE; j++) {
        if (j != mouse_idx && g_mice[j].ep_active) {
            deactivate_mouse(j);
        }
    }

    // Now activate this mouse
    if (logger && logger->current_level >= DEBUG) {
        char dbg6[128];
        snprintf(dbg6, sizeof(dbg6),
                 "Descriptor index=%d -> mouse_idx=%d. Activating...",
                 desc_index, mouse_idx);
        log_message(DEBUG, __func__, (const uint8_t *)dbg6, strlen(dbg6));
    }
    activate_mouse(mouse_idx);
} else {
    if (logger && logger->current_level >= DEBUG) {
        char dbg7[80];
        snprintf(dbg7, sizeof(dbg7),
                 "No matching mouse found for descriptor index=%d.", desc_index);
        log_message(DEBUG, __func__, (const uint8_t *)dbg7, strlen(dbg7));
    }
}


       safe_commit_frame_changes(busid, ep_num, ep_desc, input_data, copy_length);

        if (mouse_data) {
            km_get_all_catches(ep_desc);
        }
    }
}





void safe_commit_frame_changes(uint8_t busid, uint8_t ep_num,
                               EndpointDescriptor *ep_desc,
                               const uint8_t *input_data, uint16_t input_length)
{
    if (logger && logger->current_level >= DEBUG) {
        char log_msg[128];
        snprintf(log_msg, sizeof(log_msg),
                 "Attempting to acquire semaphore in safe_commit_frame_changes for busid: %d, ep_num: %d",
                 busid, ep_num);
        log_message(DEBUG, __func__, (const uint8_t *)log_msg, strlen(log_msg));
    }

    if (xSemaphoreTake(frame_semaphore, 0) != pdTRUE) {
        if (logger && logger->current_level >= ERROR) {
            char log_msg[128];
            snprintf(log_msg, sizeof(log_msg),
                     "Error: Semaphore already taken. Queue semaphore not acquired for busid: %d, ep_num: %d",
                     busid, ep_num);
            log_message(ERROR, __func__, (const uint8_t *)log_msg, strlen(log_msg));
        }
        return; 
    }

    if (logger && logger->current_level >= DEBUG) {
        char log_msg[128];
        snprintf(log_msg, sizeof(log_msg),
                 "Semaphore acquired in safe_commit_frame_changes for busid: %d, ep_num: %d",
                 busid, ep_num);
        log_message(DEBUG, __func__, (const uint8_t *)log_msg, strlen(log_msg));
    }

    // Begin critical section
    do {
        // (Optional Debug Logging for ep_desc, input_data, etc.)

        // **NO** loop toggling in_use flags. We rely on handle_endpoint_transfer
        // to pick the active mouse if needed.

        commit_frame_changes(busid, ep_num, ep_desc, input_data, input_length);

    } while (0); // Single iteration for structured cleanup

    // Release the semaphore
    if (xSemaphoreGive(frame_semaphore) != pdTRUE) {
        if (logger && logger->current_level >= ERROR) {
            char log_msg[128];
            snprintf(log_msg, sizeof(log_msg),
                     "Error: Failed to release semaphore in safe_commit_frame_changes for busid: %d, ep_num: %d",
                     busid, ep_num);
            log_message(ERROR, __func__, (const uint8_t *)log_msg, strlen(log_msg));
        }
    }
    else {
        if (logger && logger->current_level >= DEBUG) {
            char log_msg[128];
            snprintf(log_msg, sizeof(log_msg),
                     "Semaphore released in safe_commit_frame_changes for busid: %d, ep_num: %d",
                     busid, ep_num);
            log_message(DEBUG, __func__, (const uint8_t *)log_msg, strlen(log_msg));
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

void commit_frame_changes(uint8_t busid, uint8_t ep_num,
                          EndpointDescriptor *ep_desc,
                          const uint8_t *input_data, uint16_t input_length) {
    if (logger && logger->current_level >= DEBUG) {
        char log_msg[120];
        snprintf(log_msg, sizeof(log_msg),
                 "Executing commit_frame_changes for BusID: %u, EP: %u with input_length: %u",
                 busid, ep_num, input_length);
        log_message(DEBUG, __func__, (const uint8_t *)log_msg, strlen(log_msg));
    }

    uint8_t final_buffer[MAX_DESCRIPTOR_SIZE];
    memset(final_buffer, 0, sizeof(final_buffer));

    // Log input data before final frame creation
    if (logger && logger->current_level >= DEBUG) {
        printf("Input Data: ");
        for (uint16_t i = 0; i < input_length; i++) {
            printf("%02X ", input_data[i]);
        }
        printf("\n");
    }

    // Call build_final_frame and get frame_is_empty
    bool frame_is_empty = false;
    uint16_t final_length = build_final_frame(ep_desc, input_data, input_length,
                                              final_buffer, sizeof(final_buffer),
                                              &frame_is_empty); // Pass address to capture emptiness

    // Log final_buffer after build_final_frame
    if (logger && logger->current_level >= DEBUG) {
        printf("Final Frame After Build - Length: %u, Data: ", final_length);
        for (uint16_t i = 0; i < final_length; i++) {
            printf("%02X ", final_buffer[i]);
        }
        printf("\n");
    }

    // Find the corresponding MouseInstance
    int mouse_index = -1;
    for (int i = 0; i < MAX_MICE; i++) {
        if (g_mice[i].ep_desc == ep_desc) {
            mouse_index = i;
            break;
        }
    }

    if (mouse_index == -1) {
        if (logger && logger->current_level >= ERROR) {
            log_message(ERROR, __func__, (const uint8_t *)"Mouse instance not found.", strlen("Mouse instance not found."));
        }
        return;
    }

    // Determine if the frame should be sent based on frame_is_empty
    if (frame_is_empty) {
        if (g_mice[mouse_index].last_frame_was_empty) {
            // Last frame was also empty; skip sending
            if (logger && logger->current_level >= DEBUG) {
                log_message(DEBUG, __func__, (const uint8_t *)"Empty frame skipped (already sent).", strlen("Empty frame skipped (already sent)."));
            }
            return;
        }
    } else {
        // Optional: Implement frame comparison to check for actual changes
        // This can be enhanced based on specific requirements
    }

    // Commit the final buffer to last_cached_frame
    memcpy(last_cached_frame.data, final_buffer, final_length);
    last_cached_frame.length = final_length;

    // Update the last_frame_was_empty flag
    g_mice[mouse_index].last_frame_was_empty = frame_is_empty;

    if (logger && logger->current_level >= DEBUG) {
        // Debug: Print last_cached_frame after commit
        printf("Last Cached Frame After Commit - Length: %u, Data: ", last_cached_frame.length);
        for (uint16_t i = 0; i < last_cached_frame.length; i++) {
            printf("%02X ", last_cached_frame.data[i]);
        }
        printf("\n");
    }

    if (ep_desc && ep_desc->mouse_report_data) {
        MouseReportData *mouse_data = ep_desc->mouse_report_data;
        uint16_t offset_shift_bits = ep_desc->has_report_id ? 8 : 0;

        if (logger && logger->current_level >= DEBUG) {
            // Debug: Print mouse_data details
            printf("Mouse Report Data - x_size: %u, y_size: %u, wheel_size: %u\n",
                   mouse_data->x_size, mouse_data->y_size, mouse_data->wheel_size);
        }

        // Zero out the x movement in the cached frame (last_cached_frame)
        if (mouse_data->x_size > 0) {
            size_t x_size_bytes = (mouse_data->x_size + 7) / 8;
            size_t x_byte_offset = (mouse_data->x_offset + offset_shift_bits) / 8;
            if (x_byte_offset + x_size_bytes <= last_cached_frame.length) {
                memset(last_cached_frame.data + x_byte_offset, 0, x_size_bytes);
            }
            if (logger && logger->current_level >= DEBUG) {
                // Debug: Print updated last_cached_frame after x movement zeroing
                printf("Last Cached Frame After X Zeroing - Length: %u, Data: ", last_cached_frame.length);
                for (uint16_t i = 0; i < last_cached_frame.length; i++) {
                    printf("%02X ", last_cached_frame.data[i]);
                }
                printf("\n");
            }
        }

        // Zero out the y movement in the cached frame (last_cached_frame)
        if (mouse_data->y_size > 0) {
            size_t y_size_bytes = (mouse_data->y_size + 7) / 8;
            size_t y_byte_offset = (mouse_data->y_offset + offset_shift_bits) / 8;
            if (y_byte_offset + y_size_bytes <= last_cached_frame.length) {
                memset(last_cached_frame.data + y_byte_offset, 0, y_size_bytes);
            }
            if (logger && logger->current_level >= DEBUG) {
                // Debug: Print updated last_cached_frame after y movement zeroing
                printf("Last Cached Frame After Y Zeroing - Length: %u, Data: ", last_cached_frame.length);
                for (uint16_t i = 0; i < last_cached_frame.length; i++) {
                    printf("%02X ", last_cached_frame.data[i]);
                }
                printf("\n");
            }
        }

        // Zero out the wheel movement in the cached frame (last_cached_frame)
        if (mouse_data->wheel_size > 0) {
            size_t wheel_size_bytes = (mouse_data->wheel_size + 7) / 8;
            size_t wheel_byte_offset = (mouse_data->wheel_offset + offset_shift_bits) / 8;
            if (wheel_byte_offset + wheel_size_bytes <= last_cached_frame.length) {
                memset(last_cached_frame.data + wheel_byte_offset, 0, wheel_size_bytes);
            }
            if (logger && logger->current_level >= DEBUG) {
                // Debug: Print updated last_cached_frame after wheel movement zeroing
                printf("Last Cached Frame After Wheel Zeroing - Length: %u, Data: ", last_cached_frame.length);
                for (uint16_t i = 0; i < last_cached_frame.length; i++) {
                    printf("%02X ", last_cached_frame.data[i]);
                }
                printf("\n");
            }
        }
    }

    if (logger && logger->current_level >= DEBUG) {
        // Debugging final frame commit
        char cache_log[512] = "Final Frame Committed - Length: "; // Increased buffer size
        char hex_chunk[16];
        snprintf(hex_chunk, sizeof(hex_chunk), "%u, Data: ", last_cached_frame.length);
        strncat(cache_log, hex_chunk, sizeof(cache_log) - strlen(cache_log) - 1);

        for (uint16_t j = 0; j < last_cached_frame.length && j < MAX_DESCRIPTOR_SIZE; j++) {
            snprintf(hex_chunk, sizeof(hex_chunk), "%02X ", last_cached_frame.data[j]);
            strncat(cache_log, hex_chunk, sizeof(cache_log) - strlen(cache_log) - 1);
        }
        log_message(DEBUG, __func__, (const uint8_t *)cache_log, strlen(cache_log));
    }

    if (logger && logger->current_level >= DEBUG) {
        // Add an additional debug for the frame added to the queue
        char queue_log[512] = "Adding to Queue - BusID: "; // Increased buffer size
        char hex_chunk[35];
        size_t offset = strlen(queue_log);  // Keep track of the current position in the buffer

        // Ensure snprintf doesn't overwrite the remaining space in the buffer
        snprintf(hex_chunk, sizeof(hex_chunk), "%u, EP: %u, Length: %u, Data: ",
                 busid, ep_num, final_length);

        // Ensure we append within the remaining space of the queue_log
        if (offset + strlen(hex_chunk) < sizeof(queue_log)) {
            strncat(queue_log, hex_chunk, sizeof(queue_log) - offset - 1);
            offset += strlen(hex_chunk); // Update offset after appending
        }

        // Loop through the data and append to the log buffer
        for (uint16_t k = 0; k < final_length && k < MAX_DESCRIPTOR_SIZE; k++) {
            snprintf(hex_chunk, sizeof(hex_chunk), "%02X ", final_buffer[k]);

            // Ensure there's enough space to append hex_chunk to queue_log
            if (offset + strlen(hex_chunk) < sizeof(queue_log)) {
                strncat(queue_log, hex_chunk, sizeof(queue_log) - offset - 1);
                offset += strlen(hex_chunk); // Update offset after appending
            }
        }

        // Log the final message
        log_message(DEBUG, __func__, (const uint8_t *)queue_log, strlen(queue_log));
    }

    // Add to queue only if the frame was not skipped
    add_to_queue(busid, ep_num, final_buffer, final_length, false, true);
}


uint16_t build_final_frame(EndpointDescriptor *ep_desc,
                           const uint8_t *input_data, uint16_t input_length,
                           uint8_t *output_buffer, size_t output_buffer_size,
                           bool *frame_is_empty)
{
    const uint8_t *base_frame;
    uint16_t base_length;

    if (input_data && input_length > 0) {
        base_frame = input_data;
        base_length = input_length;
    } else {
        base_frame = last_cached_frame.data;
        base_length = last_cached_frame.length;
    }

    uint16_t length_to_copy = (base_length < output_buffer_size) ? base_length : (uint16_t)output_buffer_size;
    memcpy(output_buffer, base_frame, length_to_copy);

    // Apply locks and changes, which now returns frame_is_empty
 *frame_is_empty = apply_locks_and_changes(ep_desc, output_buffer, length_to_copy);
    return length_to_copy;
}





// Function to Apply Locks and Changes
bool apply_locks_and_changes(EndpointDescriptor *ep_desc,
                             uint8_t *buffer, uint16_t buffer_length)
{
    if (!ep_desc || !ep_desc->mouse_report_data) {
        if (logger && logger->current_level >= ERROR) {
            char log_msg[128];
            snprintf(log_msg, sizeof(log_msg),
                     "Error: Invalid endpoint or mouse_report_data is NULL for endpoint %p", (void *)ep_desc);
            log_message(ERROR, __func__, (const uint8_t *)log_msg, strlen(log_msg));
        }
        return false; // Assume frame is not empty in error case
    }

    MouseReportData *mouse_data = ep_desc->mouse_report_data;
    uint16_t offset_shift_bits = ep_desc->has_report_id ? 8 : 0;

    // Log before processing
    if (logger && logger->current_level >= DEBUG) {
        char pre_lock_log[128];
        snprintf(pre_lock_log, sizeof(pre_lock_log),
                 "Applying axis locks with offset_shift_bits: %u", offset_shift_bits);
        log_message(DEBUG, __func__, (const uint8_t *)pre_lock_log, strlen(pre_lock_log));
    }

    // **1. Apply Axis Locks First**
    if (mouse_data->axis_lock_x) {
        size_t x_size_bytes = (mouse_data->x_size + 7) / 8;
        uint16_t eff_x_byte_offset = (mouse_data->x_offset + offset_shift_bits) / 8;
        clear_data_in_buffer(buffer, buffer_length, eff_x_byte_offset, x_size_bytes);
        if (logger && logger->current_level >= DEBUG)
        {
            log_message(DEBUG, __func__,
                        (const uint8_t *)"Axis X is locked. Clearing its movement data.",
                        strlen("Axis X is locked. Clearing its movement data."));
        }
    }

    if (mouse_data->axis_lock_y)
    {
        size_t y_size_bytes = (mouse_data->y_size + 7) / 8;
        uint16_t eff_y_byte_offset = (mouse_data->y_offset + offset_shift_bits) / 8;
        clear_data_in_buffer(buffer, buffer_length, eff_y_byte_offset, y_size_bytes);
        if (logger && logger->current_level >= DEBUG)
        {
            log_message(DEBUG, __func__,
                        (const uint8_t *)"Axis Y is locked. Clearing its movement data.",
                        strlen("Axis Y is locked. Clearing its movement data."));
        }
    }

 // **2. Handle Pending Moves After Locks**
// Remove the lock condition to allow moves even if axes are locked
if (mouse_data->pending_x_move != 0) {
    int16_t x_val = mouse_data->pending_x_move;
    mouse_data->pending_x_move = 0;
    uint16_t effective_x_offset = mouse_data->x_offset + offset_shift_bits;
    uint16_t x_byte_pos = effective_x_offset / 8;
    uint8_t x_size_bytes = (mouse_data->x_size + 7) / 8; 

    // Debug log: Print calculated X-axis parameters
    if (logger && logger->current_level >= DEBUG) {
        char debug_msg[128];
        snprintf(debug_msg, sizeof(debug_msg),
                 "X-axis: offset=%u, size=%u, effective_x_offset=%u, x_byte_pos=%u, x_size_bytes=%u",
                 mouse_data->x_offset, mouse_data->x_size,
                 effective_x_offset, x_byte_pos, x_size_bytes);
        log_message(DEBUG, __func__, (const uint8_t *)debug_msg, strlen(debug_msg));
    }

    // Optional: Log buffer state before modifying X-axis bytes
    if (logger && logger->current_level >= DEBUG) {
        char buf_before[256] = {0};
        strcat(buf_before, "Buffer before X write: ");
        for (size_t j = 0; j < buffer_length; j++) {
            char byte_str[4];
            snprintf(byte_str, sizeof(byte_str), "%02X ", buffer[j]);
            strcat(buf_before, byte_str);
        }
        log_message(DEBUG, __func__, (const uint8_t *)buf_before, strlen(buf_before));
    }

    if (x_byte_pos + x_size_bytes <= buffer_length) {
        for (size_t i = 0; i < x_size_bytes; i++) {
            buffer[x_byte_pos + i] = (uint8_t)((x_val >> (8 * i)) & 0xFF);
            if (logger && logger->current_level >= DEBUG) {
                char log_msg[128];
                snprintf(log_msg, sizeof(log_msg),
                         "[DEBUG] Setting X byte %zu: 0x%02X", i, buffer[x_byte_pos + i]);
                log_message(DEBUG, __func__, (const uint8_t *)log_msg, strlen(log_msg));
            }
        }
    } else {
        if (logger && logger->current_level >= ERROR) {
            char log_msg[100];
            snprintf(log_msg, sizeof(log_msg), "[ERROR] X movement exceeds buffer size");
            log_message(ERROR, __func__, (const uint8_t *)log_msg, strlen(log_msg));
        }
    }

    // Optional: Log buffer state after writing X-axis bytes
    if (logger && logger->current_level >= DEBUG) {
        char buf_after[256] = {0};
        strcat(buf_after, "Buffer after X write: ");
        for (size_t j = 0; j < buffer_length; j++) {
            char byte_str[4];
            snprintf(byte_str, sizeof(byte_str), "%02X ", buffer[j]);
            strcat(buf_after, byte_str);
        }
        log_message(DEBUG, __func__, (const uint8_t *)buf_after, strlen(buf_after));
    }
}

if (mouse_data->pending_y_move != 0) {
    int16_t y_val = mouse_data->pending_y_move;
    mouse_data->pending_y_move = 0;
    uint16_t effective_y_offset = mouse_data->y_offset + offset_shift_bits;
    uint16_t y_byte_pos = effective_y_offset / 8;
    uint8_t y_size_bytes = (mouse_data->y_size + 7) / 8; // Number of bytes for Y-axis

    // Debug log: Print calculated Y-axis parameters
    if (logger && logger->current_level >= DEBUG) {
        char debug_msg[128];
        snprintf(debug_msg, sizeof(debug_msg),
                 "Y-axis: offset=%u, size=%u, effective_y_offset=%u, y_byte_pos=%u, y_size_bytes=%u",
                 mouse_data->y_offset, mouse_data->y_size,
                 effective_y_offset, y_byte_pos, y_size_bytes);
        log_message(DEBUG, __func__, (const uint8_t *)debug_msg, strlen(debug_msg));
    }

    // Optional: Log buffer state before modifying Y-axis bytes
    if (logger && logger->current_level >= DEBUG) {
        char buf_before[256] = {0};
        strcat(buf_before, "Buffer before Y write: ");
        for (size_t j = 0; j < buffer_length; j++) {
            char byte_str[4];
            snprintf(byte_str, sizeof(byte_str), "%02X ", buffer[j]);
            strcat(buf_before, byte_str);
        }
        log_message(DEBUG, __func__, (const uint8_t *)buf_before, strlen(buf_before));
    }

    if (y_byte_pos + y_size_bytes <= buffer_length) {
        for (size_t i = 0; i < y_size_bytes; i++) {
            buffer[y_byte_pos + i] = (uint8_t)((y_val >> (8 * i)) & 0xFF);
            if (logger && logger->current_level >= DEBUG) {
                char log_msg[128];
                snprintf(log_msg, sizeof(log_msg),
                         "[DEBUG] Setting Y byte %zu: 0x%02X", i, buffer[y_byte_pos + i]);
                log_message(DEBUG, __func__, (const uint8_t *)log_msg, strlen(log_msg));
            }
        }
    } else {
        if (logger && logger->current_level >= ERROR) {
            char log_msg[100];
            snprintf(log_msg, sizeof(log_msg), "[ERROR] Y movement exceeds buffer size");
            log_message(ERROR, __func__, (const uint8_t *)log_msg, strlen(log_msg));
        }
    }

    // Optional: Log buffer state after writing Y-axis bytes
    if (logger && logger->current_level >= DEBUG) {
        char buf_after[256] = {0};
        strcat(buf_after, "Buffer after Y write: ");
        for (size_t j = 0; j < buffer_length; j++) {
            char byte_str[4];
            snprintf(byte_str, sizeof(byte_str), "%02X ", buffer[j]);
            strcat(buf_after, byte_str);
        }
        log_message(DEBUG, __func__, (const uint8_t *)buf_after, strlen(buf_after));
    }
}


    // **Handle Pending Wheel Move**
    if (mouse_data->pending_wheel_move != 0) {
        int8_t wheel_val = mouse_data->pending_wheel_move;
        mouse_data->pending_wheel_move = 0;
        uint16_t effective_wheel_offset = mouse_data->wheel_offset + offset_shift_bits;
        uint16_t wheel_byte_pos = effective_wheel_offset / 8;
        uint8_t wheel_size_bytes = (mouse_data->wheel_size + 7) / 8; // Calculate the number of bytes needed for Wheel

        if (wheel_byte_pos + wheel_size_bytes <= buffer_length) {
            for (size_t i = 0; i < wheel_size_bytes; i++) {
                buffer[wheel_byte_pos + i] = (uint8_t)((wheel_val >> (8 * i)) & 0xFF);
                if (logger && logger->current_level >= DEBUG) {
                    char log_msg[128];
                    snprintf(log_msg, sizeof(log_msg),
                             "[DEBUG] Setting Wheel byte %zu: 0x%02X", i, buffer[wheel_byte_pos + i]);
                    log_message(DEBUG, __func__, (const uint8_t *)log_msg, strlen(log_msg));
                }
            }
        }
        else {
            if (logger && logger->current_level >= ERROR) {
                char log_msg[100];
                snprintf(log_msg, sizeof(log_msg), "[ERROR] Wheel movement exceeds buffer size");
                log_message(ERROR, __func__, (const uint8_t *)log_msg, strlen(log_msg));
            }
        }
    }

    // Initialize buffers for button states and locks
    uint8_t button_state_buffer[(MAX_BUTTONS / 8) + ((MAX_BUTTONS % 8) ? 1 : 0)] = {0};
    uint8_t button_lock_buffer[(MAX_BUTTONS / 8) + ((MAX_BUTTONS % 8) ? 1 : 0)] = {0};
    uint8_t axis_lock_buffer[2] = {0, 0};

    get_button_states(ep_desc, button_state_buffer, sizeof(button_state_buffer));
    get_button_locks(ep_desc, button_lock_buffer, sizeof(button_lock_buffer));
    bool axis_locks_success = get_axis_locks(ep_desc, axis_lock_buffer, sizeof(axis_lock_buffer));

    for (int btn = 0; btn < MAX_BUTTONS; btn++)
    {
        uint16_t effective_offset_bits = mouse_data->button_offsets[btn] + offset_shift_bits;

        // Handle Lock: Clear the bit if the button is locked
        if (button_lock_buffer[btn / 8] & (1 << (btn % 8)))
        {
            clear_bit_in_buffer(buffer, buffer_length, effective_offset_bits);
            if (logger && logger->current_level >= DEBUG)
            {
                char log_msg[64];
                snprintf(log_msg, sizeof(log_msg),
                         "Button %d is locked. Clearing its state.", btn + 1);
                log_message(DEBUG, __func__, (const uint8_t *)log_msg, strlen(log_msg));
            }
        }

        // Handle State: Set the bit if the button is pressed
        if (button_state_buffer[btn / 8] & (1 << (btn % 8)))
        {
            set_bit_in_buffer(buffer, buffer_length, effective_offset_bits);
            if (logger && logger->current_level >= DEBUG)
            {
                char log_msg[64];
                snprintf(log_msg, sizeof(log_msg),
                         "Button %d is pressed. Setting its state.", btn + 1);
                log_message(DEBUG, __func__, (const uint8_t *)log_msg, strlen(log_msg));
            }
        }
    }

    // **Note:** Axis locks have already been applied at the beginning of this function.

    if (!axis_locks_success) {
        if (logger && logger->current_level >= ERROR) {
            char log_msg[40];
            snprintf(log_msg, sizeof(log_msg),
                     "Error: Failed to retrieve axis locks.");
            log_message(ERROR, __func__, (const uint8_t *)log_msg, strlen(log_msg));
        }
    }

    // After all modifications, check if the frame is empty
    bool frame_is_empty = is_frame_empty(buffer, buffer_length);

    if (logger && logger->current_level >= DEBUG) {
        if (frame_is_empty) {
            log_message(DEBUG, __func__, (const uint8_t *)"Frame is empty after applying locks and changes.", strlen("Frame is empty after applying locks and changes."));
        } else {
            log_message(DEBUG, __func__, (const uint8_t *)"Frame is not empty after applying locks and changes.", strlen("Frame is not empty after applying locks and changes."));
        }
    }

    return frame_is_empty;
}
