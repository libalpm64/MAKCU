#ifndef PARSE_H
#define PARSE_H

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <inttypes.h>
#include <sys/random.h>
#include "esp_log.h"
#include <stdatomic.h>

#define MAX_PARAMS_LENGTH 12
#define USAGE_PAGE_BUTTON 0x09
#define USAGE_PAGE_CONSUMER 0x0C
#define USAGE_MOUSE 0x02
#define USAGE_KEYBOARD 0x06
#define DEFAULT_REPORT_ID 0x00
#define BUTTON_NO_CHANGE 0xFFFFFFFFU
#define X_AXIS_NO_CHANGE 0x7FFF
#define Y_AXIS_NO_CHANGE 0x7FFF
#define WHEEL_NO_CHANGE 0x00
#define PAN_NO_CHANGE 0x00
#define TILT_NO_CHANGE 0x00
#define MAX_FIELDS 32
#define USAGE_PAGE_GENERIC_DESKTOP 0x01
#define USAGE_PAGE_VENDOR_DEFINED 0xFF00
#define USAGE_X_AXIS 0x30
#define USAGE_Y_AXIS 0x31
#define USAGE_WHEEL 0x38
#define USAGE_MOUSE_COLLECTION 0x02
#define USAGE_AC_PAN 0x0238
#define USAGE_AC_TILT 0x0239
#define MAX_MOD_SIZE 64
#define MAX_ENDPOINTS 6
#define INVALID_ENDPOINT 0xFF
#define INTERFACE_DESCRIPTOR_TYPE 0x04
#define ENDPOINT_DESCRIPTOR_TYPE 0x05
#define HID_STATE_IDLE 0
#define HID_STATE_BUSY 1
#define MAX_INTERFACES 6
#define COMMAND_QUEUE_SIZE 10
#define MAX_DESCRIPTOR_SIZE 256
#define MAX_STRING_DESCRIPTORS 15
#define MAX_COLLECTION_DEPTH 20
#define MAX_LOCAL_STATES MAX_STRING_DESCRIPTORS
#define USAGE_PAGE_KEYBOARD 0x07
#define USAGE_PAGE_LED 0x08

#define DESCRIPTOR_SIZE_8   1
#define DESCRIPTOR_SIZE_16  2
#define DESCRIPTOR_SIZE_32  3

#define MAX_BUTTONS BUTTON_SIDE2

typedef enum {
    ITEM_TYPE_MAIN = 0x0,
    ITEM_TYPE_GLOBAL = 0x1,
    ITEM_TYPE_LOCAL = 0x2,
    ITEM_TYPE_RESERVED = 0x3
} ItemType;

typedef enum {
    MAIN_ITEM_INPUT = 0x8,
    MAIN_ITEM_OUTPUT = 0x9,
    MAIN_ITEM_COLLECTION = 0xA,
    MAIN_ITEM_FEATURE = 0xB,
    MAIN_ITEM_END_COLLECTION = 0xC
} MainItemTag;

typedef enum {
    GLOBAL_ITEM_USAGE_PAGE = 0x0,
    GLOBAL_ITEM_LOGICAL_MINIMUM = 0x1,
    GLOBAL_ITEM_LOGICAL_MAXIMUM = 0x2,
    GLOBAL_ITEM_PHYSICAL_MINIMUM = 0x3,
    GLOBAL_ITEM_PHYSICAL_MAXIMUM = 0x4,
    GLOBAL_ITEM_UNIT_EXPONENT = 0x5,
    GLOBAL_ITEM_UNIT = 0x6,
    GLOBAL_ITEM_REPORT_SIZE = 0x7,
    GLOBAL_ITEM_REPORT_ID = 0x08,
    GLOBAL_ITEM_REPORT_COUNT = 0x9,
    GLOBAL_ITEM_PUSH = 0xA,
    GLOBAL_ITEM_POP = 0xB
} GlobalItemTag;

typedef enum {
    LOCAL_ITEM_USAGE = 0x0,
    LOCAL_ITEM_USAGE_MINIMUM = 0x1,
    LOCAL_ITEM_USAGE_MAXIMUM = 0x2,
    LOCAL_ITEM_DESIGNATOR_INDEX = 0x3,
    LOCAL_ITEM_DESIGNATOR_MINIMUM = 0x4,
    LOCAL_ITEM_DESIGNATOR_MAXIMUM = 0x5,
    LOCAL_ITEM_STRING_INDEX = 0x7,
    LOCAL_ITEM_STRING_MINIMUM = 0x8,
    LOCAL_ITEM_STRING_MAXIMUM = 0x9,
    LOCAL_ITEM_DELIMITER = 0xA
} LocalItemTag;

typedef struct {
    size_t usage_page;
    size_t usage;
    size_t usage_min;
    size_t usage_max;
    uint8_t size;
    uint8_t count;
    uint8_t flags;
} LocalState;

typedef struct {
    LocalState states[MAX_STRING_DESCRIPTORS];
    uint8_t count;
} LocalStateContainer;

typedef struct {
    size_t usage_page;
    size_t usage;
    uint8_t report_id;
    uint8_t report_size;
    uint8_t report_count;
    bool in_mouse_collection;
    int collection_depth;
    bool terminate_parsing;
    int32_t logical_minimum;
    int32_t logical_maximum;
    int32_t physical_minimum;
    int32_t physical_maximum;
    int32_t unit_exponent;
    int32_t unit;
    LocalStateContainer local;
    bool skip_pointer_header;
} ParsingContext;

#define MAX_GLOBAL_PUSH_DEPTH 10
typedef struct {
    size_t usage_page;
    uint8_t report_size;
    uint8_t report_count;
    int32_t logical_minimum;
    int32_t logical_maximum;
    int32_t physical_minimum;
    int32_t physical_maximum;
    int32_t unit_exponent;
    int32_t unit;
} GlobalState;

typedef enum {
    BUTTON_LEFT = 1,
    BUTTON_RIGHT,
    BUTTON_MIDDLE,
    BUTTON_SIDE1,
    BUTTON_SIDE2,
    BUTTON_6,
    BUTTON_7,
    BUTTON_8,
    BUTTON_9,
    BUTTON_10,
    BUTTON_11,
    BUTTON_12,
    BUTTON_13,
    BUTTON_14,
    BUTTON_15,
    BUTTON_16,
    BUTTON_MAX = 16
} MouseButtons;

typedef enum {
    AXIS_LOCK_MX = 1,
    AXIS_LOCK_MY,
    AXIS_LOCK_MAX = 2
} AxisLocks;

typedef enum {
    COMMAND_TYPE_BUTTON,
    COMMAND_TYPE_AXIS,
    COMMAND_TYPE_GLOBAL,
    COMMAND_TYPE_RESPONSE,
    COMMAND_TYPE_KEYBOARD, // Added for keyboard commands
    COMMAND_TYPE_CLICK
} CommandType;

typedef enum {
    SET_KM_LOCK,           // 0
    GET_KM_LOCK,           // 1
    SET_AXIS_LOCK,         // 2
    GET_AXIS_LOCK,         // 3
    KM_DOWN,               // 4
    KM_GET_BUTTON_STATUS,  // 5
    KM_MOVE,               // 6
    KM_WHEEL,              // 7
    KM_CLICK,              // 8
    KM_VERSION,            // 9
    SET_CATCH,             // 10
    GET_CATCH,             // 11
    KM_BUTTONS,            // 12
    KM_KEY_DOWN,           // 13
    KM_KEY_UP,             // 14
    KM_KEY_PRESS,          // 15
    KM_KEY_STRING,         // 16
    KM_KEY_ISDOWN,         // 17
    KM_KEY_MULTIDOWN,      // 18
    KM_KEY_MULTIUP,        // 19
    KM_KEY_MULTIPRESS,     // 20
    KM_KEY_MASK,           // 21
    KM_KEY_REMAP,          // 22
    KM_CATCH_KB,           // 23    
    KM_SET_CATCH_KB,       // 24
    KM_SERIAL              // 25

} CommandID;

typedef struct {
    const char *alias;
    size_t alias_length;
    CommandType command_type;
    union {
        MouseButtons button_enum;
        AxisLocks axis_lock_enum;
        uint16_t key_value; 
    };
    CommandID command_id; 
} CommandAlias;

#define MAX_BUTTONS BUTTON_SIDE2

typedef struct {
    size_t button_offsets[BUTTON_MAX + 1];
    uint8_t button_sizes[BUTTON_MAX + 1];
    size_t button_locks[BUTTON_MAX + 1];
    uint8_t axis_lock_x;
    uint8_t axis_lock_y;
    size_t button_states[BUTTON_MAX + 1];
    size_t cached_button_states[BUTTON_MAX + 1];
    size_t actual_button_states[BUTTON_MAX + 1];
    size_t catch_button_states[BUTTON_MAX + 1];
    size_t x_offset;
    uint8_t x_size;
    size_t y_offset;
    uint8_t y_size;
    size_t wheel_offset;
    uint8_t wheel_size;
    size_t pan_offset;
    uint8_t pan_size;
    size_t tilt_offset;
    uint8_t tilt_size;
    uint8_t mouse_report_id;
    uint8_t mouse_urb_report_size;
    uint8_t bus_id;
    int16_t pending_x_move;
    int16_t pending_y_move;
    int8_t pending_wheel_move;
    uint8_t previous_button_states[MAX_BUTTONS];
    size_t cached_button_mask;
} MouseReportData;

typedef struct {
    size_t modifier_offset;
    uint8_t modifier_size;
    size_t keycode_offsets[16];
    uint8_t keycode_sizes[16];
    uint8_t keycode_count;
    size_t led_offset;
    uint8_t led_size;
    uint8_t report_id;
    uint8_t keyboard_urb_report_size;
    uint8_t remap_table[256];
    bool masked_keys[256];
    uint8_t previous_keys[6];
    bool catch_key_states[256];  // Added for key catch states
    bool capture_keys[256];      // Added for key capture flags
} KeyboardReportData;

// Static boot keyboard configuration
static const KeyboardReportData boot_keyboard_data = {
    .modifier_offset = 0,          // Byte 0: Modifiers (8 bits)
    .modifier_size = 8,
    .keycode_offsets = {16, 24, 32, 40, 48, 56}, // Bytes 2-7: Keycodes (6 x 8 bits)
    .keycode_sizes = {8, 8, 8, 8, 8, 8},
    .keycode_count = 6,
    .led_offset = 0,               // Output report: LEDs (5 bits)
    .led_size = 5,
    .report_id = 0,                // No report ID
    .keyboard_urb_report_size = 8, // 8-byte input report
    .remap_table = {0},            // Identity mapping (no remapping)
    .masked_keys = {0},            // No masked keys
    .previous_keys = {0},          // No previous keys
    .catch_key_states = {0},       // No catch states
    .capture_keys = {0}            // No capture flags
};

typedef struct {
    bool is_mouse;
    bool is_keyboard;
    bool is_boot_keyboard;
    uint8_t in_endpoint;
    uint8_t out_endpoint;
    uint8_t in_buffer_size;
    uint8_t out_buffer_size;
    uint8_t report_desc[513];
    size_t report_desc_length;
    bool has_report_id;
    uint8_t report_id;
    MouseReportData *mouse_report_data;
    KeyboardReportData *keyboard_report_data;
    bool in_use;
    uint8_t last_committed_frame[MAX_DESCRIPTOR_SIZE];
    size_t last_committed_frame_length;
    bool last_frame_was_empty;
    uint8_t cached_frames[2][MAX_DESCRIPTOR_SIZE];
    size_t cached_frame_lengths[2];
    uint8_t active_frame_index;
    _Atomic bool hid_staging_pending;
    uint8_t hid_staging_frame[MAX_DESCRIPTOR_SIZE];
    size_t hid_staging_frame_length;
    uint8_t interface_number;
    bool has_parsed;
    uint8_t physical_keys[256];
} EndpointDescriptor;

typedef struct {
    uint8_t descriptors[MAX_STRING_DESCRIPTORS][MAX_DESCRIPTOR_SIZE];
    size_t descriptor_lengths[MAX_STRING_DESCRIPTORS];
    uint8_t device_desc[MAX_DESCRIPTOR_SIZE];
    uint8_t config_desc[MAX_DESCRIPTOR_SIZE];
    uint8_t usb_descriptor[1024];
    uint8_t interface_descriptor[MAX_DESCRIPTOR_SIZE];
    size_t device_desc_length;
    size_t config_desc_length;
    size_t usb_descriptor_length;
    size_t interface_descriptor_length;
    uint8_t endpoint_count;
    uint8_t max_interfaces;
    uint8_t max_endpoints;
    uint8_t last_ep;
    uint8_t busid;
    uint8_t device_make[256];
    size_t device_make_length;
    uint8_t device_model[256];
    size_t device_model_length;
    size_t vid;
    size_t pid;
} DeviceInfo;

extern EndpointDescriptor endpoint_descriptors[MAX_ENDPOINTS];
extern DeviceInfo device_info;
extern uint8_t *last_mouse_ep_ptr;
extern _Atomic(EndpointDescriptor *) mouse_endpoint_atomic;
extern _Atomic(EndpointDescriptor *) keyboard_endpoint_atomic;

bool process_main_item(EndpointDescriptor *endpoint, MouseReportData *mouse_report_data, KeyboardReportData *keyboard_report_data,
                       LocalStateContainer *local, MainItemTag tag, int32_t data, ParsingContext *context_stack,
                       int *context_stack_index, size_t *bit_index, ParsingContext *current_context,
                       bool *supported_report_found, bool *should_exit);
bool process_global_item(ParsingContext *current_context, EndpointDescriptor *endpoint, GlobalItemTag tag, int32_t data, uint8_t data_size);
bool process_local_item(LocalStateContainer *local, ParsingContext *current_context, LocalItemTag tag, int32_t data);
void process_input_item(EndpointDescriptor* endpoint, MouseReportData* mouse_report_data, LocalStateContainer *local,
                        uint8_t input_flags, ParsingContext* context, size_t* bit_index,
                        uint8_t current_report_size, uint8_t current_report_count);
void process_output_item(size_t* bit_index, uint8_t current_report_size, uint8_t current_report_count);
void process_feature_item(size_t* bit_index, uint8_t current_report_size, uint8_t current_report_count);
uint32_t extract_bits(const uint8_t* data, int bit_offset, int bit_size, size_t report_length);
int32_t extract_bits_signed(const uint8_t* data, int bit_offset, int bit_size, size_t report_size, int32_t logical_min, const EndpointDescriptor* endpoint);
void set_bits_in_buffer(uint8_t* buffer, size_t bit_offset, uint8_t bit_size, uint32_t value, size_t max_bits);
bool parse_hid_report(EndpointDescriptor* endpoint, const uint8_t* report_desc, size_t length);
bool finalize_parse(EndpointDescriptor* endpoint);
void print_mouse_report_summary(const EndpointDescriptor *endpoint);
void print_keyboard_report_summary(const EndpointDescriptor *endpoint);
void log_mouse_report_data(EndpointDescriptor *endpoint_descriptors, int num_endpoints);
void assign_button_usage(MouseReportData *mouse_report_data, size_t *bit_index, uint8_t bit_size, size_t usage);
void assign_axis_usage(MouseReportData *mouse_report_data, size_t *bit_index, uint8_t bit_size, size_t usage);
void assign_consumer_usage(MouseReportData *mouse_report_data, size_t *bit_index, uint8_t bit_size, size_t usage);
void skip_unknown_usage(size_t *bit_index, uint8_t size);
void update_report_id(ParsingContext *current_context, EndpointDescriptor *endpoint, uint8_t report_id);
bool push_context(ParsingContext *stack, int *index, int max_depth, const ParsingContext *current_context);
bool pop_context(ParsingContext *stack, int *index);
void process_keyboard_input_item(EndpointDescriptor *endpoint,
                                KeyboardReportData *keyboard_report_data,
                                ParsingContext *context,
                                size_t *bit_index,
                                uint8_t input_flags);

#endif // PARSE_H