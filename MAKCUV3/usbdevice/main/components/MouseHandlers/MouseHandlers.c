#include "MouseHandlers.h"
#include <string.h>
#include "uart_.h" 

//#define DEBUG
#define MOUSE_TAG "MouseHandler"

extern volatile bool hid_ready;  

void handle_button_command(EndpointDescriptor *ep, MouseButtons button, bool state)
{
#ifdef DEBUG
    ESP_LOGD(MOUSE_TAG, "handle_button_command: Entering, ep=%p, button=%s, state=%d",
             ep, get_button_name(button), state);
#endif
    if (!ep || !ep->mouse_report_data) {
#ifdef DEBUG
        ESP_LOGD(MOUSE_TAG, "handle_button_command: Invalid input: ep=%p, mouse_report_data=%p, returning",
                 ep, ep ? ep->mouse_report_data : NULL);
#endif
        return;
    }
#ifdef DEBUG
    ESP_LOGD(MOUSE_TAG, "handle_button_command: Calling set_button_state for button=%s, state=%d",
             get_button_name(button), state);
#endif
    set_button_state(ep, button, state);
#ifdef DEBUG
    ESP_LOGD(MOUSE_TAG, "handle_button_command: Completed");
#endif
}

void handle_button_lock(EndpointDescriptor *ep, MouseButtons button, bool lock)
{
    if (!ep || !ep->mouse_report_data)
        return;
#ifdef DEBUG
    ESP_LOGD(MOUSE_TAG, "handle_button_lock: button=%s, lock=%d",
             get_button_name(button), lock);
#endif
    set_button_lock(ep, button, lock);
}

/* --------------------------------------------------------------------
 *  Extended cursor-move API
 * --------------------------------------------------------------------*/
void handle_movement_ex(EndpointDescriptor *ep,
    int16_t x, int16_t y,
    uint16_t segments);          /* NEW */



/* old  header  */  /* void handle_movement(..., uint16_t segments)      */
/* new name */  void handle_movement_ex(EndpointDescriptor *ep,
    int16_t x, int16_t y,
    uint16_t segments)
{
if (!ep || !ep->mouse_report_data) return;

if (segments <= 1)
write_pending_move(ep, x, y);
else
write_pending_smooth_move(ep, x, y, segments);
}

void handle_movement(EndpointDescriptor *ep, int16_t x, int16_t y)
{
    handle_movement_segments(ep, x, y, 1);
}



void handle_movement_segments(EndpointDescriptor *ep,
    int16_t x, int16_t y,
    uint16_t segments)
{
if (!ep || !ep->mouse_report_data) return;

if (segments <= 1)
write_pending_move(ep,  x,  y);
else
write_pending_smooth_move(ep, x, y, segments);
}

void handle_movement_segments_ctrl(EndpointDescriptor *ep,
    int16_t  x,  int16_t  y,
    uint16_t segments,
    int32_t  cx, int32_t  cy)
{
if (!ep || !ep->mouse_report_data) return;

if (segments <= 1) {
write_pending_move(ep, x, y);
} else {
/* write_pending_smooth_move_ctrl lives in Mouse_Commit.c */
write_pending_smooth_move_ctrl(ep, x, y, segments, cx, cy);
}
}




void handle_wheel(EndpointDescriptor *ep, int8_t wheel)
{
    if (!ep || !ep->mouse_report_data)
        return;
#ifdef DEBUG
    ESP_LOGD(MOUSE_TAG, "handle_wheel: wheel=%d", wheel);
#endif
    write_pending_wheel_move(ep, wheel);
}

void handle_axis_lock(EndpointDescriptor *ep, AxisLocks axis, bool lock)
{
    if (!ep || !ep->mouse_report_data)
        return;
#ifdef DEBUG
    ESP_LOGD(MOUSE_TAG, "handle_axis_lock: axis=%d, lock=%d", axis, lock);
#endif
    if (axis == AXIS_LOCK_MX) {
        set_axis_lock_x(ep, lock);
    } else if (axis == AXIS_LOCK_MY) {
        set_axis_lock_y(ep, lock);
    }
}

void handle_catch_set(EndpointDescriptor *ep, MouseButtons button, bool enable)
{
    if (!ep || !ep->mouse_report_data)
        return;
    int idx = button - 1;
    if (idx >= 0 && idx < MAX_BUTTONS) {
#ifdef DEBUG
        ESP_LOGD(MOUSE_TAG, "handle_catch_set: button=%s, enable=%d",
                 get_button_name(button), enable);
#endif
        ep->mouse_report_data->catch_button_states[idx] = enable ? 1 : 0;
    }
}

MouseStatus handle_get_status(EndpointDescriptor *ep, CommandID command_id, MouseButtons button)
{
    MouseStatus status = { 0, 0, 0 };
    if (!ep || !ep->mouse_report_data)
        return status;

    int idx = button - 1;
    if (idx < 0 || idx >= MAX_BUTTONS)
        return status;

    if (command_id == GET_KM_LOCK || command_id == KM_GET_BUTTON_STATUS) {
#ifdef DEBUG
        ESP_LOGD(MOUSE_TAG, "handle_get_status: Getting lock state for button=%s",
                 get_button_name(button));
#endif
        status.lock_state = get_button_lock_state(ep, button);
    }
    if (command_id == GET_CATCH || command_id == KM_GET_BUTTON_STATUS) {
#ifdef DEBUG
        ESP_LOGD(MOUSE_TAG, "handle_get_status: Getting catch state for button=%s",
                 get_button_name(button));
#endif
        status.catch_state = ep->mouse_report_data->catch_button_states[idx] != 0;
    }
    if (command_id == KM_GET_BUTTON_STATUS) {
#ifdef DEBUG
        ESP_LOGD(MOUSE_TAG, "handle_get_status: Getting button state for button=%s",
                 get_button_name(button));
#endif
        status.button_state = ep->mouse_report_data->button_states[idx];
    }
    return status;
}

bool handle_axis_status(EndpointDescriptor *ep, AxisLocks axis)
{
    if (!ep || !ep->mouse_report_data)
        return false;
#ifdef DEBUG
    ESP_LOGD(MOUSE_TAG, "handle_axis_status: axis=%d", axis);
#endif
    if (axis == AXIS_LOCK_MX) {
        return get_axis_lock_x(ep);
    } else if (axis == AXIS_LOCK_MY) {
        return get_axis_lock_y(ep);
    }
    return false;
}

uint8_t handle_button_status(EndpointDescriptor *ep, MouseButtons button)
{
    if (!ep || !ep->mouse_report_data)
        return 0;
    if (button < BUTTON_LEFT || button > BUTTON_MAX)
        return 0;

    size_t idx = button - 1;
    bool requested = ep->mouse_report_data->button_states[idx];
    bool actual_host = ep->mouse_report_data->actual_button_states[idx];

#ifdef DEBUG
    ESP_LOGD(MOUSE_TAG,
             "DBG handle_button_status: ep=%p, md=%p, btn=%s (idx=%u), requested=%u, actual=%u",
             ep,
             ep->mouse_report_data,
             get_button_name(button),
             (unsigned)idx + 1,
             (unsigned)requested,
             (unsigned)actual_host);
    ESP_LOGD(MOUSE_TAG, "All button states:");
    for (size_t i = 0; i < BUTTON_MAX; i++) {
        ESP_LOGD(MOUSE_TAG, "Button %u: requested=%u, actual=%u",
                 (unsigned)i + 1,
                 (unsigned)ep->mouse_report_data->button_states[i],
                 (unsigned)ep->mouse_report_data->actual_button_states[i]);
    }
#endif

    return (actual_host ? 1 : 0) | (requested ? 2 : 0);
}

void handle_version_response(uint8_t *buffer, size_t *length)
{
#ifdef DEBUG
    ESP_LOGD(MOUSE_TAG, "handle_version_response called");
#endif
    static const uint8_t welcome_text[] = { 'M', 'A', 'K', 'C', 'U' };
    *length = sizeof welcome_text;
    memcpy(buffer, welcome_text, *length);
}

bool get_button_lock_state(EndpointDescriptor *ep, MouseButtons button)
{
    if (!ep || !ep->mouse_report_data ||
        button < BUTTON_LEFT || button > BUTTON_SIDE2)
        return false;
    size_t idx = button - 1;
#ifdef DEBUG
    ESP_LOGD(MOUSE_TAG, "get_button_lock_state: button=%s, state=%d",
             get_button_name(button), ep->mouse_report_data->button_locks[idx]);
#endif
    return ep->mouse_report_data->button_locks[idx];
}

bool get_axis_lock_x(EndpointDescriptor *ep)
{
    if (!ep || !ep->mouse_report_data)
        return false;
#ifdef DEBUG
    ESP_LOGD(MOUSE_TAG, "get_axis_lock_x called: state=%d",
             ep->mouse_report_data->axis_lock_x);
#endif
    return ep->mouse_report_data->axis_lock_x;
}

bool get_axis_lock_y(EndpointDescriptor *ep)
{
    if (!ep || !ep->mouse_report_data)
        return false;
#ifdef DEBUG
    ESP_LOGD(MOUSE_TAG, "get_axis_lock_y called: state=%d",
             ep->mouse_report_data->axis_lock_y);
#endif
    return ep->mouse_report_data->axis_lock_y;
}

void handle_buttons_command(EndpointDescriptor *ep, bool enable)
{
    if (!ep || !ep->mouse_report_data) {
#ifdef DEBUG
        ESP_LOGD(MOUSE_TAG, "handle_buttons_command: Invalid input: ep=%p, mouse_report_data=%p",
                 ep, ep ? ep->mouse_report_data : NULL);
#endif
        return;
    }
#ifdef DEBUG
    ESP_LOGD(MOUSE_TAG, "handle_buttons_command: enable=%d", enable);
#endif
    // Set global buttons_enabled (defined in Commands_Mouse.c)
    extern _Atomic bool buttons_enabled;
    atomic_store(&buttons_enabled, enable);
}

bool handle_buttons_state(EndpointDescriptor *ep)
{
    if (!ep || !ep->mouse_report_data) {
#ifdef DEBUG
        ESP_LOGD(MOUSE_TAG, "handle_buttons_state: Invalid input: ep=%p, mouse_report_data=%p",
                 ep, ep ? ep->mouse_report_data : NULL);
#endif
        return false;
    }
    // Get global buttons_enabled
    extern _Atomic bool buttons_enabled;
    bool state = atomic_load(&buttons_enabled);
#ifdef DEBUG
    ESP_LOGD(MOUSE_TAG, "handle_buttons_state: state=%d", state);
#endif
    return state;
}

bool handle_serial_command(SerialOp op,
    const char *serial_in,
    uint8_t *serial_out,
    size_t out_size,
    size_t *serial_len,
    uint8_t *indicator_out)
{
    if (!hid_ready) {
        uint8_t err = 0xFF;
        sendMessage0(&err, 1, false);   // USB protocol error
#ifdef DEBUG
        ESP_LOGD(MOUSE_TAG, "handle_serial_command: HID not ready, sending error 0xFF");
#endif
        return false;
    }

#ifdef DEBUG
    ESP_LOGD(MOUSE_TAG, "handle_serial_command: op=%d, serial_in=%s, serial_out=%p, out_size=%zu",
             op, serial_in ? serial_in : "NULL", serial_out, out_size);
#endif

    switch (op) {
    case SERIAL_OP_QUERY: {
        // Validate all required parameters
        if (!serial_out || !out_size || !serial_len || !indicator_out) {
#ifdef DEBUG
            ESP_LOGD(MOUSE_TAG, "SERIAL_OP_QUERY: Invalid parameters");
#endif
            return false;
        }

        // Temporary buffer to hold raw response (indicator + data)
        uint8_t temp_buf[22]; // Max 20 bytes data + 1 byte indicator + 1 for safety
        size_t got = 0;
        int ret = uart_get_usb_serial(temp_buf, sizeof(temp_buf), &got);

#ifdef DEBUG
        ESP_LOGD(MOUSE_TAG, "SERIAL_OP_QUERY: uart_get_usb_serial returned %d, got=%zu", ret, got);
        if (ret == 0 && got > 0) {
            ESP_LOG_BUFFER_HEX(MOUSE_TAG, temp_buf, got); // Log raw response
        }
#endif

        if (ret == 0 && got > 0) {
            *indicator_out = temp_buf[0]; // First byte is the indicator
            if (got > 1) {
                // Data exists after indicator
                size_t data_len = got - 1; // Exclude indicator byte
                if (data_len > out_size) {
                    data_len = out_size; // Truncate if buffer too small
                }
                memcpy(serial_out, temp_buf + 1, data_len); // Copy raw data
                *serial_len = data_len;
            } else {
                // Only indicator, no data
                *serial_len = 0;
            }
            return true;
        }
        return false;
    }

    case SERIAL_OP_RESET:
#ifdef DEBUG
        ESP_LOGD(MOUSE_TAG, "SERIAL_OP_RESET: Calling uart_set_usb_serial(NULL)");
#endif
        return uart_set_usb_serial(NULL) == 0;

    case SERIAL_OP_SET:
#ifdef DEBUG
        ESP_LOGD(MOUSE_TAG, "SERIAL_OP_SET: Calling uart_set_usb_serial with '%s'",
                 serial_in ? serial_in : "NULL");
        if (serial_in) {
            ESP_LOG_BUFFER_HEX(MOUSE_TAG, serial_in, strlen(serial_in));
        }
#endif
        return uart_set_usb_serial(serial_in ? serial_in : "") == 0;

    default:
#ifdef DEBUG
        ESP_LOGD(MOUSE_TAG, "handle_serial_command: Unknown operation %d, returning false", op);
#endif
        return false;
    }
}