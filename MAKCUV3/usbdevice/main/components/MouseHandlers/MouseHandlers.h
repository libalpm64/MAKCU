// MouseHandlers.h
#ifndef MOUSE_HANDLERS_H
#define MOUSE_HANDLERS_H

#include "Commands_KM.h" // For EndpointDescriptor, MouseButtons, CommandID, etc.
#define MAX_STRING_LENGTH 20

// Define MouseStatus struct
typedef struct {
    bool lock_state;      // Button lock status
    bool catch_state;     // Catch status
    bool button_state;    // Current button state
} MouseStatus;

/* ───── USB-serial service ───────────────────────────────────────── */
typedef enum {
    SERIAL_OP_QUERY,   /* serial()          */
    SERIAL_OP_RESET,   /* serial(0)         */
    SERIAL_OP_SET      /* serial(<string>)  */
} SerialOp;

/*  Returns true on success.  
 *  For SERIAL_OP_QUERY the current serial is copied to serial_out (NUL-term). */
bool handle_serial_command(SerialOp op, const char *serial_in, uint8_t *serial_out, size_t out_size, size_t *serial_len, uint8_t *indicator_out);



// Function declarations
void handle_button_command(EndpointDescriptor *ep, MouseButtons button, bool state);
void handle_button_lock(EndpointDescriptor *ep, MouseButtons button, bool lock);
void handle_movement(EndpointDescriptor*, int16_t, int16_t);
void handle_movement_segments(
    EndpointDescriptor*, int16_t, int16_t, uint16_t segments);

void handle_movement_segments_ctrl(
        EndpointDescriptor*, int16_t, int16_t,
        uint16_t segments, int32_t cx, int32_t cy);

void handle_wheel(EndpointDescriptor *ep, int8_t wheel);
void handle_axis_lock(EndpointDescriptor *ep, AxisLocks axis, bool lock);
void handle_catch_set(EndpointDescriptor *ep, MouseButtons button, bool enable);
MouseStatus handle_get_status(EndpointDescriptor *ep, CommandID command_id, MouseButtons button);
bool handle_axis_status(EndpointDescriptor *ep, AxisLocks axis);
uint8_t handle_button_status(EndpointDescriptor *ep, MouseButtons button);
void handle_version_response(uint8_t *buffer, size_t *length);
bool get_button_lock_state(EndpointDescriptor *ep, MouseButtons button);
void handle_buttons_command(EndpointDescriptor *ep, bool enable);
bool handle_buttons_state(EndpointDescriptor *ep);
bool get_axis_lock_x(EndpointDescriptor *ep);
bool get_axis_lock_y(EndpointDescriptor *ep);
#endif