#ifndef API_H
#define API_H

#include <stdint.h>
#include <stdbool.h>
#include "Commands_Mouse.h" 
#include "Commands_KM.h"

bool api_commit_frame = true;

typedef enum {
    API_SET_BUTTON_LOCK = 0x01,
    API_GET_BUTTON_LOCK,
    API_DOWN,
    API_GET_BUTTON_STATUS,
    API_SET_CATCH,
    API_GET_CATCH,
    API_SET_AXIS_LOCKS,
    API_GET_AXIS_LOCKS,
    API_SEND_AXIS_MOVE,
    API_SEND_WHEEL_MOVE,
    API_SEND_MCU_VERSION,
    API_SEND_BINTERVAL
} ApiCommand;



typedef struct {
    int16_t x_move;
    int16_t y_move;
} AxisMoveData;

typedef struct {
    int8_t  wheel_move;
} AxisWheelData;

typedef struct {
    uint16_t button_mask;
} ButtonStatesData;

typedef struct {
    uint16_t button_enum;
    uint8_t  lock_state;
} ButtonLockData;


const char* get_button_name(MouseButtons button_enum);
void api_send_button_states(const char *button_name, uint8_t status);

void api_click_parse(EndpointDescriptor *endpoint, const uint8_t *frame_data, size_t frameSize);
extern void click_command(EndpointDescriptor *endpoint, int button, int num_clicks);
void api_version(const uint8_t *data, uint16_t length);
void api_get_button_status(EndpointDescriptor *endpoint, MouseButtons button_enum);
void api_move_command(EndpointDescriptor *endpoint, const uint8_t *params, size_t len);
void api_wheel_command(EndpointDescriptor *endpoint, const uint8_t *params, size_t len);
void api_lock(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, MouseButtons button_enum);
void api_set_axis_lock(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, AxisLocks axis_lock_enum);
void api_get_lock_status(EndpointDescriptor *endpoint, MouseButtons button_enum);
void api_get_axis_lock(EndpointDescriptor *endpoint, AxisLocks axis_lock_enum);
void api_set_catch(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, MouseButtons button_enum);
void api_get_catch(EndpointDescriptor *endpoint, MouseButtons button_enum);
void get_all_catches(EndpointDescriptor *endpoint);
bool get_button_lock_state(EndpointDescriptor *endpoint, MouseButtons button_enum);
bool get_axis_lock_x(EndpointDescriptor *endpoint);
bool api_button(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, MouseButtons button_enum);
void api_safe_button(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, MouseButtons button_enum);

extern bool safe_km_button(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, MouseButtons button_enum);
extern void set_button_state(EndpointDescriptor *endpoint, uint16_t button, bool state);

#endif
