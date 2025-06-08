#ifndef PARSE_H
#define PARSE_H

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include <inttypes.h>
#include "log1.h"
#include <sys/random.h>
#include "esp_timer.h"

#define MAX_PARAMS_LENGTH 12
#define USAGE_PAGE_BUTTON 0x09
#define USAGE_PAGE_CONSUMER 0x0C
#define USAGE_MOUSE 0x02
#define DEFAULT_REPORT_ID 0x00
#define BUTTON_NO_CHANGE 0xFFFFFFFFU
#define X_AXIS_NO_CHANGE 0x7FFF
#define Y_AXIS_NO_CHANGE 0x7FFF
#define WHEEL_NO_CHANGE 0x00
#define PAN_NO_CHANGE 0x00
#define TILT_NO_CHANGE 0x00
#define MAX_FIELDS 32
#define MAX_USAGES 128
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
#define MAX_COLLECTION_DEPTH 10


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
    uint16_t usage_page;
    uint16_t* usages;
    uint8_t usage_count;
    uint16_t usage_min;
    uint8_t max_usages;
} PendingUsages;

typedef struct {
    uint16_t usage_page;
    uint16_t usage;
    uint8_t report_id;
    uint8_t report_size;
    uint8_t report_count;
    bool in_mouse_collection;
    int collection_depth;
    bool terminate_parsing;
} ParsingContext;


#define COMMAND_ALIAS_COUNT (sizeof(command_aliases) / sizeof(command_aliases[0]) - 1)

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
    COMMAND_TYPE_RESPONSE
} CommandType;

typedef struct {
    const char *alias;
    size_t alias_length;
    CommandType command_type;
    union {
        MouseButtons button_enum;
        AxisLocks axis_lock_enum;
    };
    uint8_t command_id;
} CommandAlias;

#define MAX_BUTTONS BUTTON_SIDE2

typedef enum {
    SET_KM_LOCK,
    GET_KM_LOCK,
    SET_AXIS_LOCK,
    GET_AXIS_LOCK,
    KM_DOWN,
    KM_GET_BUTTON_STATUS,
    KM_MOVE,
    KM_WHEEL,
    KM_CLICK,
    KM_VERSION,
    SET_CATCH,    
    GET_CATCH 
} CommandID;


typedef struct {
    uint16_t button_offsets[BUTTON_MAX + 1];
    uint8_t  button_sizes[BUTTON_MAX + 1];
    uint16_t button_locks[BUTTON_MAX + 1]; // 0=unlocked, 1=locked
    SemaphoreHandle_t frame_semaphore;
    uint8_t  axis_lock_x; 
    uint8_t  axis_lock_y;
    uint16_t button_states[BUTTON_MAX + 1];
    uint16_t cached_button_states[BUTTON_MAX + 1];
    uint16_t actual_button_states[BUTTON_MAX + 1]; 
    uint16_t catch_button_states[BUTTON_MAX + 1]; 
    esp_timer_handle_t button_timers[BUTTON_MAX + 1];
    uint16_t x_offset;
    uint8_t  x_size;
    uint16_t y_offset;
    uint8_t  y_size;
    uint16_t wheel_offset;
    uint8_t  wheel_size;
    uint16_t pan_offset;
    uint8_t  pan_size;
    uint16_t tilt_offset;
    uint8_t  tilt_size;
    uint8_t  mouse_report_id;
    uint8_t  mouse_urb_report_size;
    uint8_t  bus_id;
    int16_t  pending_x_move;
    int16_t  pending_y_move;
    int8_t   pending_wheel_move;
    uint8_t previous_button_states[MAX_BUTTONS];
} MouseReportData;



typedef struct {
    bool is_mouse;                  // Indicates if this endpoint is for a mouse
    uint8_t in_endpoint;            // IN endpoint address
    uint8_t out_endpoint;           // OUT endpoint address
    uint8_t in_buffer_size;         // Size of the IN buffer
    uint8_t out_buffer_size;        // Size of the OUT buffer
    uint8_t report_desc[513];       // HID report descriptor (max size 512 bytes + 1 null terminator)
    uint16_t report_desc_length;    // Length of the HID report descriptor
    bool has_report_id;             // Whether this endpoint uses a report ID
    uint8_t report_id;              // Report ID for HID communication
    MouseReportData *mouse_report_data; // Pointer to mouse-specific data
    bool in_use;                    // Atomic flag to indicate if this endpoint is active
    bool last_frame_was_empty;      // Tracks if the last frame sent was empty
    uint8_t cached_frame[MAX_DESCRIPTOR_SIZE]; // Cached frame data for endpoint
    uint16_t cached_frame_length;   // Length of the cached frame
} EndpointDescriptor;



typedef struct {
    uint8_t descriptors[MAX_STRING_DESCRIPTORS][MAX_DESCRIPTOR_SIZE];
    uint16_t descriptor_lengths[MAX_STRING_DESCRIPTORS];
    uint8_t device_desc[MAX_DESCRIPTOR_SIZE];
    uint8_t config_desc[MAX_DESCRIPTOR_SIZE];
    uint8_t usb_descriptor[1024];
    uint8_t interface_descriptor[MAX_DESCRIPTOR_SIZE];
    uint16_t device_desc_length;
    uint16_t config_desc_length;
    uint16_t usb_descriptor_length;
    uint16_t interface_descriptor_length;
    uint8_t endpoint_count;
    uint8_t max_interfaces;
    uint8_t max_endpoints;
    uint8_t last_ep;
    uint8_t busid;
    //aio
    uint8_t device_make[256];
    uint16_t device_make_length;
    uint8_t device_model[256];
    uint16_t device_model_length;
} DeviceInfo;

extern EndpointDescriptor endpoint_descriptors[MAX_ENDPOINTS];
extern DeviceInfo device_info;
extern uint8_t *last_mouse_ep_ptr;

// Function declarations
bool process_main_item(EndpointDescriptor* endpoint, MouseReportData* mouse_report_data, PendingUsages* pending_usages,
                       MainItemTag tag, int32_t data, ParsingContext* context_stack, int* context_stack_index,
                       uint16_t* bit_index, ParsingContext* current_context,
                       bool *mouse_report_found, bool *should_exit);
bool process_global_item(ParsingContext *current_context, EndpointDescriptor *endpoint, GlobalItemTag tag, int32_t data);
bool process_local_item(PendingUsages* pending_usages, ParsingContext* current_context, LocalItemTag tag, int32_t data);
void process_input_item(EndpointDescriptor* endpoint, MouseReportData* mouse_report_data, PendingUsages* pending_usages,
                        uint8_t input_flags, ParsingContext* context, uint16_t* bit_index,
                        uint8_t current_report_size, uint8_t current_report_count);
void process_output_item(uint16_t* bit_index, uint8_t current_report_size, uint8_t current_report_count);
void process_feature_item(uint16_t* bit_index, uint8_t current_report_size, uint8_t current_report_count);
bool add_usage(PendingUsages* pending, uint16_t usage);
bool add_usage_range(PendingUsages* pending, uint16_t usage_min, uint16_t usage_max);
bool finalize_pending_usages(PendingUsages *pending_usages, ParsingContext *current_context, MouseReportData *mouse_report_data, uint16_t *bit_index);
uint32_t extract_bits(const uint8_t* data, int bit_offset, int bit_size, uint16_t report_size);
int32_t extract_bits_signed(const uint8_t* data, int bit_offset, int bit_size, uint16_t report_size, const EndpointDescriptor* endpoint);
void set_bits_in_buffer(uint8_t* buffer, uint16_t bit_offset, uint8_t bit_size, uint32_t value, uint16_t max_bits);
bool parse_hid_report(EndpointDescriptor* endpoint, const uint8_t* report_desc, uint16_t length);
bool finalize_parse(EndpointDescriptor* endpoint);
void print_mouse_report_summary(const EndpointDescriptor *endpoint);
void log_mouse_report_data(EndpointDescriptor *endpoint_descriptors, int num_endpoints);

// Assign and Skip functions
void assign_button_usage(MouseReportData *mouse_report_data, uint16_t *bit_index, uint8_t bit_size, uint16_t usage);
void assign_axis_usage(MouseReportData *mouse_report_data, uint16_t *bit_index, uint8_t bit_size, uint16_t usage);
void assign_consumer_usage(MouseReportData *mouse_report_data, uint16_t *bit_index, uint8_t bit_size, uint16_t usage);
void skip_unknown_usage(uint16_t *bit_index, uint8_t size);

#endif // PARSE_H
