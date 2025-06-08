#ifndef COMMANDS_MOUSE_H
#define COMMANDS_MOUSE_H

#include "Commands_Mouse.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdatomic.h>

// Structure for ClickContext
typedef struct {
    bool in_use;
    EndpointDescriptor *endpoint;
    MouseButtons button_enum;
    int remaining_clicks;
    uint16_t click_length_ms;
    uint16_t delay_ms;
    TaskHandle_t task_handle;
} ClickContext;

#define MAX_CLICK_TASKS 5

extern ClickContext click_contexts[MAX_CLICK_TASKS];  // Declare the array as external

// Structure for KM_CommandItem
#define MAX_QUEUE_SIZE 20
typedef struct {
    const uint8_t *frame_data;
    size_t frameSize;
    bool overwritable;
    uint16_t command_id;
    uint8_t command_type;
} KM_CommandItem;

// Structure for GlobalCommandTracker
typedef struct {
    int move_index;   // Index of the MOVE command in the queue (-1 if not present)
    int wheel_index;  // Index of the WHEEL command in the queue (-1 if not present)
} GlobalCommandTracker;

extern KM_CommandItem command_queue[MAX_QUEUE_SIZE];  // Declare the queue as external
extern int queue_head;  // Declare as external
extern int queue_tail;  // Declare as external
extern GlobalCommandTracker g_command_tracker;  // Declare as external

extern SemaphoreHandle_t km_button_semaphore;
extern volatile bool suppress_send_state;
extern TaskHandle_t kmQueueTaskHandle;



typedef enum {
    BUTTON_STATUS_UNSET = 0, // State and lock not set
    BUTTON_STATUS_STATE = 1, // Only state set
    BUTTON_STATUS_LOCK = 2,  // Only lock set
    BUTTON_STATUS_BOTH = 3   // Both state and lock set
} ButtonStatus;




bool enqueue_command(KM_CommandItem *item, int *store_index);

// Externally Defined Command Aliases Array
extern const CommandAlias command_aliases[];
void init_km_command_queue(void);
void create_km_processing_task(void);
const CommandAlias *find_command_alias(const uint8_t *data, size_t data_len, size_t *matched_length);
void KM_Command(const uint8_t *frame_data, size_t frameSize);
void initialize_km_click_();
void km_click_task(void *param);
const char* catch_alias_for_button(MouseButtons button);
void process_km_command(const uint8_t *frame_data, size_t frameSize);
extern void lock_mice_array(void);
extern void unlock_mice_array(void);

extern void commit_frame_changes_with_cached_frame(uint8_t ep_num, EndpointDescriptor *ep_desc);
void km_lock(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, MouseButtons button_enum);
void km_set_axis_lock(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, AxisLocks axis_lock_enum);
void km_move_command(EndpointDescriptor *endpoint, const uint8_t *params, size_t len);
void km_wheel_command(EndpointDescriptor *endpoint, const uint8_t *params, size_t len);
void km_click_command(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len);
void km_button(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, MouseButtons button_enum);
int16_t parse_signed_int(const uint8_t *buffer, size_t start, size_t end);
extern bool add_to_queue(uint8_t busid, uint8_t ep, const uint8_t *data, uint16_t length, bool is_mouse, bool flag);
extern void set_button_state(EndpointDescriptor *endpoint, uint16_t button, bool state);
extern void write_pending_move(EndpointDescriptor *endpoint, int16_t x_move, int16_t y_move);
extern void write_pending_wheel_move(EndpointDescriptor *endpoint, int8_t wheel_move);
extern bool apply_locks_and_changes(EndpointDescriptor *ep_desc, uint8_t *buffer, uint16_t buffer_length);
void km_version(const uint8_t *data, uint16_t length);
void km_get_button_status(EndpointDescriptor *endpoint, MouseButtons button_enum,
                          const char *cmd_alias, size_t alias_length);
void km_send_button_states(const char *button_name, uint8_t status);
void km_button(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, MouseButtons button_enum);

void safe_km_button(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, MouseButtons button_enum);
extern void clear_button_in_last_cached_frame(EndpointDescriptor *endpoint, MouseButtons button_enum);

// New Function Prototypes for Getting Lock Status
void km_get_lock_status(EndpointDescriptor *endpoint, MouseButtons button_enum, const char *cmd_alias, size_t alias_length);
void km_get_axis_lock_status(EndpointDescriptor *endpoint, AxisLocks axis_lock_enum, const char *cmd_alias, size_t alias_length);
void km_send_lock_status(const char *name, uint8_t status, const char *cmd_alias);

void km_set_catch(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, MouseButtons button_enum);
void km_get_catch(EndpointDescriptor *endpoint, MouseButtons button_enum,
                 const char *cmd_alias, size_t alias_length);

void km_get_all_catches(EndpointDescriptor *endpoint);

// New Helper Functions
bool get_button_lock_state(EndpointDescriptor *endpoint, MouseButtons button_enum);
bool get_axis_lock_x(EndpointDescriptor *endpoint);
bool get_axis_lock_y(EndpointDescriptor *endpoint);

#endif