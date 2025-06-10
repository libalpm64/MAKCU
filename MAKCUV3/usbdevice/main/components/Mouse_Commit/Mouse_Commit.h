#ifndef COMMANDS_H
#define COMMANDS_H

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <inttypes.h>
#include <stdatomic.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "parse.h"
#include "freertos/semphr.h"
#include "usb_dev.h"
#include "uart_.h"

#define RANDOM_CLICK_MIN            35  
#define RANDOM_CLICK_MAX            65 
#define RANDOM_CLICK_DELAY_MIN      50
#define RANDOM_CLICK_DELAY_MAX      85
#define MAX_ALLOWED_CLICKS          10
#define MAX_URB_SIZE                20
#define MAX_DESCRIPTOR_ENTRIES 8
#define MAX_ENDPOINT_DESCRIPTORS 10

extern _Atomic(EndpointDescriptor *) mouse_endpoint_atomic;
extern atomic_bool suppress_send_state;
extern _Atomic TickType_t last_mouse_frame_tick;
extern _Atomic bool committed_this_tick;
extern atomic_bool commit_pending;
extern uint8_t merged_frame[MAX_DESCRIPTOR_SIZE];
extern size_t merged_frame_length;
extern _Atomic int16_t pending_x_move;
extern _Atomic int16_t pending_y_move;
extern _Atomic int16_t pending_wheel_move;
extern SemaphoreHandle_t frame_mutex;
extern volatile bool catch_pending;

typedef struct {
    uint8_t data[MAX_DESCRIPTOR_SIZE];
    size_t length;
} CachedFrame;

#define CM_TAG "Commands_Mouse"

#define MAX_MICE 3

typedef struct {
    atomic_bool in_use;          
    EndpointDescriptor *ep_desc; 
    atomic_int ep_num;           
    atomic_bool ep_active;      
    atomic_bool last_frame_was_empty;  
} MouseInstance;


typedef struct {
    EndpointDescriptor *endpoint;
    uint8_t button_index;
    size_t click_length_ms;
    size_t delay_before_click_ms;
} ButtonTimerArg;

typedef struct {
    int16_t x;
    int16_t y;
} MoveData;


typedef struct {
    size_t offset;
    uint8_t size;
} AxisInfo;

typedef struct {
    uint32_t button_down_mask;  // Bitmask for buttons to set (1 = pressed)
    uint32_t button_lock_mask;  // Bitmask for buttons to lock (1 = locked)
    int16_t dx;                 // X-axis movement delta
    int16_t dy;                 // Y-axis movement delta
    int16_t wheel;              // Wheel movement delta
    bool axis_lock_x;           // Lock X-axis
    bool axis_lock_y;           // Lock Y-axis
    bool dirty;                 // Indicates if there are pending changes
} PendingFrame;

extern PendingFrame pending_frame;
extern portMUX_TYPE pending_mux;


extern atomic_bool ep_has_changed;
extern EndpointDescriptor *mouse_endpoint;
extern int active_mouse_index;
extern SemaphoreHandle_t frame_semaphore;
extern const char* catch_alias_for_button(MouseButtons button);
extern SemaphoreHandle_t frame_mutex;
extern _Atomic(EndpointDescriptor *) mouse_endpoint_atomic;

extern atomic_bool suppress_send_state;

// Function Prototypes
void handle_com_command(DeviceInfo *dev_info, uint8_t *buffer, size_t length);
void set_button_lock(EndpointDescriptor *endpoint, size_t button_enum, uint8_t lock_state);
const char* get_axis_lock_name(AxisLocks axis_lock_enum);
void set_axis_lock_x(EndpointDescriptor *endpoint, bool lock);
void set_axis_lock_y(EndpointDescriptor *endpoint, bool lock);
void clear_bitmap_bits(size_t *bitmap, size_t offset, size_t size);
void handle_endpoint_transfer_mouse(const struct usb_hiddev_request *req, EndpointDescriptor *ep);
EndpointDescriptor* find_endpoint_by_id(uint8_t endpoint_id);
int get_endpoint_descriptors(uint8_t ep_num, int *desc_indices, int max_entries);

void write_pending_move(EndpointDescriptor *endpoint, int16_t x_move, int16_t y_move);
void write_pending_wheel_move(EndpointDescriptor *endpoint, int8_t wheel_move);

void commit_frame_changes(uint8_t busid, uint8_t ep_address, EndpointDescriptor *ep_desc,
                          const uint8_t *input_data, size_t input_length);
bool apply_locks_and_changes(EndpointDescriptor *ep_desc, uint8_t *buffer, size_t buffer_length);
void clear_button_in_last_cached_frame(EndpointDescriptor *endpoint, MouseButtons button_enum);
void attempt_commit(bool isISR, uint8_t busid, uint8_t ep_address, EndpointDescriptor *ep_desc,
    const uint8_t *data, size_t data_len);

void initialize_mouse_commit_task();
void initialize_endpoint_descriptors(void);
bool should_commit_frame(EndpointDescriptor *ep_desc, const uint8_t *current_frame, size_t current_len, MouseReportData *mouse_data);

int16_t read_axis_value(const uint8_t *buffer, size_t length, size_t offset, size_t size);

void write_pending_smooth_move_ctrl(EndpointDescriptor *ep,
    int32_t dx, int32_t dy,
    uint16_t segments,
    int32_t cx, int32_t cy);


#endif // COMMANDS_H
