#include "api.h"
#include "Commands_Mouse.h"


void api_command(const uint8_t *frame_data, size_t frameSize)
{
 // Use the global pointer to the active mouse endpoint
    uintptr_t endpoint_ptr = atomic_load(&mouse_endpoint_atomic);
EndpointDescriptor *cached_endpoint = (EndpointDescriptor *)endpoint_ptr;


    // No active endpoint found, return early
    if (!cached_endpoint) {
        return;
    }

    bool commit_changes = false; 

    // No active endpoint found, return early
    if (!cached_endpoint) {
        return;
    }

    // Parse the command from frame_data
    if (frameSize < 1) {
        return; // Ensure there's at least one byte for the command
    }

    ApiCommand cmd = (ApiCommand)frame_data[0];
    frame_data += 1; // Move past the command byte
    frameSize -= 1;  // Adjust remaining frame size

    // Dispatch based on the command
    switch (cmd) {
        case API_SET_BUTTON_LOCK:
            if (frameSize >= 2) { // Ensure sufficient data for button and lock state
                sendMessage0(frame_data - 1, frameSize + 1, false); // Include the command byte
                uint8_t button = frame_data[0];
                uint8_t lock_state = frame_data[1];
                api_lock(cached_endpoint, frame_data, frameSize, button);
            }
            break;

        case API_GET_BUTTON_LOCK:
            if (frameSize >= 1) { // Ensure at least the button byte
                uint8_t button_to_check = frame_data[0];
                api_get_lock_status(cached_endpoint, button_to_check);
            }
            break;

        case API_DOWN:
            if (frameSize >= 1) { // Ensure at least the button byte
                uint8_t button_down = frame_data[0];
                api_safe_button(cached_endpoint, frame_data, frameSize, button_down);
            }
            break;

        case API_GET_BUTTON_STATUS:
            if (frameSize >= 1) { // Ensure at least the button byte
                uint8_t button_status = frame_data[0];
                api_get_button_status(cached_endpoint, button_status);
            }
            break;

        case API_SET_CATCH:
            if (frameSize >= 2) { // Ensure sufficient data for button and state
                sendMessage0(frame_data - 1, frameSize + 1, false); // Include the command byte
                uint8_t button = frame_data[0];
                uint8_t catch_state = frame_data[1];
                api_set_catch(cached_endpoint, frame_data, frameSize, button);
            }
            break;

        case API_GET_CATCH:
            if (frameSize >= 1) { // Ensure at least the button byte
                uint8_t button_to_check = frame_data[0];
                api_get_catch(cached_endpoint, button_to_check);
            }
            break;

        case API_SET_AXIS_LOCKS:
            if (frameSize >= 2) { // Ensure there are enough bytes for axis and state
                AxisLocks axis_lock_enum = (AxisLocks)frame_data[0];
                uint8_t lock_state = frame_data[1];
                uint8_t buffer[] = {lock_state};
                api_set_axis_lock(cached_endpoint, buffer, sizeof(buffer), axis_lock_enum);
            }
            break;

        case API_GET_AXIS_LOCKS:
            if (frameSize >= 1) { // Ensure there is at least the axis byte
                AxisLocks axis_lock_enum = (AxisLocks)frame_data[0];
                api_get_axis_lock(cached_endpoint, axis_lock_enum);
            }
            break;

        case API_SEND_AXIS_MOVE:
            if (frameSize >= 1) { // Ensure there is data to process
                sendMessage0(frame_data - 1, frameSize + 1, false); // Include the command byte
                api_move_command(cached_endpoint, frame_data, frameSize);
            }
            break;

        case API_SEND_WHEEL_MOVE:
            if (frameSize >= 1) { // Ensure there is data to process
                sendMessage0(frame_data - 1, frameSize + 1, false); // Include the command byte
                api_wheel_command(cached_endpoint, frame_data, frameSize);
            }
            break;

        case API_SEND_MCU_VERSION:
            if (frameSize >= 1) { // Ensure there is data to process
                api_version(frame_data - 1, frameSize + 1); // Include the command byte
            }
            break;

        case API_SEND_BINTERVAL:
            // Handle other global or unsupported commands as needed
            break;

        default:
            // Handle unknown or unsupported commands
            break;
    }
}

// Define api_send_button_states
void api_send_button_states(const char *button_name, uint8_t status) {
    char formatted_message[32];
    int len = snprintf(formatted_message, sizeof(formatted_message),
                       "%s(%u)", button_name, status);

    if (len > 0 && (size_t)len < sizeof(formatted_message)) {
        sendMessage0((const uint8_t *)formatted_message, (uint16_t)len, false);
    }
}


void api_click_parse(EndpointDescriptor *endpoint, const uint8_t *frame_data, size_t frameSize) {
    // Ensure there are at least two bytes (button and clicks)
    if (!endpoint || frameSize < 2) {
        return;
    }

    // Parse button and num_clicks from frame_data
    int button = frame_data[0];
    int num_clicks = frame_data[1];

    // Call the click_command function
    click_command(endpoint, button, num_clicks);
}

void api_version(const uint8_t *data, uint16_t length) {
    // Still sending text for version; could be numeric if desired.
    const uint8_t welcome_text[] = { 'M', 'A', 'K', 'C', 'U' }; 
    uint16_t welcome_size = (uint16_t)sizeof(welcome_text);
    sendMessage0(welcome_text, welcome_size, false);
}


void api_get_button_status(EndpointDescriptor *endpoint, MouseButtons button_enum) {
    if (!endpoint || !endpoint->mouse_report_data) return;
    if (button_enum < BUTTON_LEFT || button_enum > BUTTON_MAX) return;

    uint16_t button_index = button_enum - 1;
    bool state = endpoint->mouse_report_data->button_states[button_index];
    bool cached_state = endpoint->mouse_report_data->cached_button_states[button_index];

    uint8_t combined_status = (cached_state ? 1 : 0) | (state ? 2 : 0);
    sendMessage0(&combined_status, sizeof(combined_status), false);
}

void api_move_command(EndpointDescriptor *endpoint, const uint8_t *params, size_t len) {
    // Ensure we have enough bytes for two int16_t values
    if (len < sizeof(int16_t) * 2) return;

    int16_t x, y;
    // Directly copy raw bytes into x and y, assuming correct alignment and endianness.
    memcpy(&x, params, sizeof(int16_t));
    memcpy(&y, params + sizeof(int16_t), sizeof(int16_t));

    write_pending_move(endpoint, x, y);
}

void api_wheel_command(EndpointDescriptor *endpoint, const uint8_t *params, size_t len) {
    // Ensure we have at least one byte for the wheel value
    if (len < sizeof(int8_t)) return;

    int8_t wheel_value;
    memcpy(&wheel_value, params, sizeof(int8_t));  // or simply: int8_t wheel_value = *params;
    
    write_pending_wheel_move(endpoint, wheel_value);
}


void api_lock(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, MouseButtons button_enum) {
    if (!buffer || !endpoint || !endpoint->mouse_report_data || len < 1) return;
    if (button_enum < BUTTON_LEFT || button_enum > MAX_BUTTONS) return;

    uint8_t lock_state = buffer[0];
    if (lock_state != 0 && lock_state != 1) return;  // Check numeric values

    set_button_lock(endpoint, button_enum, lock_state);
}


void api_set_axis_lock(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, AxisLocks axis_lock_enum) {
    if (!endpoint || !buffer || len < 1) return; // Ensure valid input

    uint8_t lock_state = buffer[0]; // First byte contains the lock state

    // Validate lock state (must be 0 or 1)
    if (lock_state != 0 && lock_state != 1) return;

    // Access the mouse report data from the endpoint descriptor
    MouseReportData *report_data = endpoint->mouse_report_data; 
    if (!report_data) return;

    // Set the lock for the specified axis
    switch (axis_lock_enum) {
        case AXIS_LOCK_MX:
            report_data->axis_lock_x = lock_state;
            break;
        case AXIS_LOCK_MY:
            report_data->axis_lock_y = lock_state;
            break;
        default:
            // Invalid axis, do nothing
            return;
    }
}


void api_get_axis_lock(EndpointDescriptor *endpoint, AxisLocks axis_lock_enum) {
    if (!endpoint || !endpoint->mouse_report_data) return;

    bool lock_state = false;

    switch (axis_lock_enum) {
        case AXIS_LOCK_MX:
            lock_state = endpoint->mouse_report_data->axis_lock_x;
            break;
        case AXIS_LOCK_MY:
            lock_state = endpoint->mouse_report_data->axis_lock_y;
            break;
        default:

            return;
    }

    uint8_t response = lock_state ? 1 : 0;
    sendMessage0(&response, sizeof(response), false);
}



void api_get_lock_status(EndpointDescriptor *endpoint, MouseButtons button_enum) {
    if (!endpoint || !endpoint->mouse_report_data) return;
    if (button_enum < BUTTON_LEFT || button_enum > BUTTON_SIDE2) return;

    bool lock_state = get_button_lock_state(endpoint, button_enum);
    uint8_t response = lock_state ? 1 : 0;
    sendMessage0(&response, sizeof(response), false);
}

void api_set_catch(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, MouseButtons button_enum) {
    if (!endpoint || !endpoint->mouse_report_data || !buffer || len < 1) return;

    uint8_t state = buffer[0];
    if (state != 0 && state != 1) return;  // Check numeric values
    bool enable = (state == 1);

    MouseReportData *mouse_data = endpoint->mouse_report_data;
    int adjusted_index = button_enum - 1;
    if (adjusted_index < 0 || adjusted_index >= MAX_BUTTONS) return;

    mouse_data->catch_button_states[adjusted_index] = enable ? 1 : 0;
}

void api_get_catch(EndpointDescriptor *endpoint, MouseButtons button_enum) {
    if (!endpoint || !endpoint->mouse_report_data) return;

    MouseReportData *mouse_data = endpoint->mouse_report_data;
    int adjusted_index = button_enum - 1;
    if (adjusted_index < 0 || adjusted_index >= MAX_BUTTONS) return;

    bool is_catching = (mouse_data->catch_button_states[adjusted_index] != 0);
    uint8_t response = is_catching ? 1 : 0;
    sendMessage0(&response, sizeof(response), false);
}

void get_all_catches(EndpointDescriptor *endpoint) {
    if (!endpoint || !endpoint->mouse_report_data) {
        return;
    }

    MouseReportData *mouse_data = endpoint->mouse_report_data;

    for (MouseButtons btn = BUTTON_LEFT; btn <= BUTTON_MAX; ++btn) {
        int adjusted_index = btn - 1;
        if (adjusted_index < 0 || adjusted_index >= MAX_BUTTONS) {
            continue;
        }

        if (mouse_data->catch_button_states[adjusted_index] == 0) {
            continue;
        }

        uint8_t current_state = mouse_data->actual_button_states[adjusted_index];
        if (current_state == mouse_data->previous_button_states[adjusted_index]) {
            continue;
        }

        mouse_data->previous_button_states[adjusted_index] = current_state;
        const char *alias = catch_alias_for_button(btn);

        char formatted_message[64];
        int alias_len = snprintf(formatted_message, sizeof(formatted_message),
                                 "%s\n%c", alias, current_state ? '1' : '0');
        if (alias_len <= 0 || (size_t)alias_len >= sizeof(formatted_message)) {
            continue;
        }

        sendMessage0((uint8_t *)formatted_message, (uint16_t)(alias_len), false);
    }
}

bool api_get_button_lock_state(EndpointDescriptor *endpoint, MouseButtons button_enum) {
    if (button_enum < BUTTON_LEFT || button_enum > BUTTON_SIDE2) return false;
    uint16_t button_index = button_enum - 1;
    return endpoint->mouse_report_data->button_locks[button_index];
}


void api_safe_button(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, MouseButtons button_enum) {
    if (xSemaphoreTake(km_button_semaphore, portMAX_DELAY) == pdTRUE) {
        api_button(endpoint, buffer, len, button_enum);
        xSemaphoreGive(km_button_semaphore);
    }
}

