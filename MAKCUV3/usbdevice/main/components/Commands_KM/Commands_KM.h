#ifndef COMMANDS_MOUSE_H
#define COMMANDS_MOUSE_H
#include "Mouse_Commit.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdatomic.h>
#include "uart_.h"
#include "MouseHandlers.h"
#include "KeyboardHandlers.h"
#include "Keyboard_Commit.h"

extern atomic_bool suppress_send_state;
extern _Atomic TickType_t last_mouse_frame_tick;
extern _Atomic bool committed_this_tick;
extern portMUX_TYPE mouse_mux;
extern bool catch_enabled;


extern _Atomic(EndpointDescriptor *) keyboard_endpoint_atomic;
extern _Atomic(EndpointDescriptor *) mouse_endpoint_atomic;



// Externally Defined Command Aliases Array
extern const CommandAlias command_aliases[];
const CommandAlias *find_command_alias(const uint8_t *data, size_t data_len, size_t *matched_length);
void KM_Command(const uint8_t *frame_data, size_t frameSize);
const char* catch_alias_for_button(MouseButtons button);


int16_t parse_signed_int(const uint8_t *buffer, size_t start, size_t end);
extern void set_button_state(EndpointDescriptor *endpoint, size_t button, bool state);
extern void write_pending_move(EndpointDescriptor *endpoint, int16_t x_move, int16_t y_move);
extern void write_pending_wheel_move(EndpointDescriptor *endpoint, int8_t wheel_move);
extern bool apply_locks_and_changes(EndpointDescriptor *ep_desc, uint8_t *buffer, size_t buffer_length);
void km_version(const uint8_t *data, size_t length);
void km_get_button_status(EndpointDescriptor *endpoint, MouseButtons button_enum,
                          const char *cmd_alias, size_t alias_length);
void api_send_button_states(const char *button_name, uint8_t status);

extern void clear_button_in_last_cached_frame(EndpointDescriptor *endpoint, MouseButtons button_enum);
// New Function Prototypes for Getting Lock Status
void km_get_lock_status(EndpointDescriptor *endpoint, MouseButtons button_enum, const char *cmd_alias, size_t alias_length);
void km_get_axis_lock_status(EndpointDescriptor *endpoint, AxisLocks axis_lock_enum, const char *cmd_alias, size_t alias_length);
void km_send_lock_status(const char *name, uint8_t status, const char *cmd_alias);
void km_get_catch(EndpointDescriptor *endpoint, MouseButtons button_enum,
                 const char *cmd_alias, size_t alias_length);

// New Helper Functions
bool get_button_lock_state(EndpointDescriptor *endpoint, MouseButtons button_enum);
bool get_axis_lock_x(EndpointDescriptor *endpoint);
bool get_axis_lock_y(EndpointDescriptor *endpoint);

// Add these declarations
const char* get_button_name(MouseButtons button_enum);
const char* catch_alias_for_button(MouseButtons button);
void km_get_buttons_state(EndpointDescriptor *endpoint, const char *cmd_alias, size_t alias_length);

void h_serial(const uint8_t *, size_t, EndpointDescriptor *,
    const CommandAlias *, const uint8_t *, size_t);

void write_pending_smooth_move(EndpointDescriptor *ep,
                                       int32_t  dx,  int32_t  dy,
                                       uint16_t segments);
        
// forward‐declare our new hybrid path handler
void handle_movement_hybrid(EndpointDescriptor *ep,
    int16_t x,
    int16_t y,
    uint16_t segments);


// keyboard functions

extern void handle_key_down(EndpointDescriptor *ep, uint16_t key_value);
extern void handle_key_up(EndpointDescriptor *ep, uint16_t key_value);
extern void handle_key_press(EndpointDescriptor *ep, uint16_t key_value, int32_t press_time, int32_t random_range);
extern void handle_key_string(EndpointDescriptor *ep, const char *str, size_t len);
extern uint8_t handle_key_isdown(EndpointDescriptor *ep, uint16_t key_value);
extern void handle_key_multidown(EndpointDescriptor *ep, uint16_t *key_values, size_t count);
extern void handle_key_multiup(EndpointDescriptor *ep, uint16_t *key_values, size_t count);
extern void handle_key_multipress(EndpointDescriptor *ep, uint16_t *key_values, size_t count, int32_t press_time, int32_t random_range);
extern void handle_key_mask(EndpointDescriptor *ep, uint16_t key_value, uint8_t mode);
extern void handle_key_remap(EndpointDescriptor *ep, uint16_t source_key, uint16_t target_key);

extern void handle_movement(EndpointDescriptor *ep, int16_t x, int16_t y);

#endif