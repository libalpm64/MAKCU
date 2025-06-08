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
#include "d_usb.h"
#include "freertos/semphr.h"

#define RANDOM_CLICK_MIN            35  
#define RANDOM_CLICK_MAX            65 
#define RANDOM_CLICK_DELAY_MIN      50
#define RANDOM_CLICK_DELAY_MAX      85
#define MAX_ALLOWED_CLICKS          10
#define MAX_URB_SIZE                20



#define SET_BIT_IN_BUFFER(buffer, length, bit_pos)           \
    do {                                                     \
        if ((bit_pos) < ((length) * 8U)) {                   \
            (buffer)[(bit_pos) / 8U] |=  (1U << ((bit_pos) % 8U)); \
        }                                                    \
    } while (0)

#define CLEAR_BIT_IN_BUFFER(buffer, length, bit_pos)         \
    do {                                                     \
        if ((bit_pos) < ((length) * 8U)) {                   \
            (buffer)[(bit_pos) / 8U] &= ~(1U << ((bit_pos) % 8U)); \
        }                                                    \
    } while (0)

/*
#define WRITE_AXIS_VALUE(buffer, buffer_length, offset, size, value, axisName) \
  do { \
      int16_t tmpVal = (int16_t)(value); \
      uint16_t mask = (1 << (size)) - 1; \
      uint16_t shifted = tmpVal & mask; \
      for (uint8_t __b = 0; __b < (size); __b++) { \
          uint16_t __bitPos = (offset) + __b; \
          if (__bitPos >= (buffer_length) * 8) break; \
          size_t __byteIndex = __bitPos / 8; \
          uint8_t __bitIndex = __bitPos % 8; \
          uint8_t __bitVal = (shifted & (1 << __b)) ? 1 : 0; \
          if (__bitVal) \
              buffer[__byteIndex] |= (1 << __bitIndex); \
          else \
              buffer[__byteIndex] &= ~(1 << __bitIndex); \
      } \
  } while(0)

*/


typedef struct {
    uint8_t data[MAX_DESCRIPTOR_SIZE];
    uint16_t length;
} CachedFrame;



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
    uint16_t click_length_ms;
    uint16_t delay_before_click_ms;
} ButtonTimerArg;

typedef struct {
    int16_t x;
    int16_t y;
} MoveData;

extern atomic_bool ep_has_changed;
extern EndpointDescriptor *mouse_endpoint;
extern int active_mouse_index;
extern SemaphoreHandle_t frame_semaphore;
extern const char* catch_alias_for_button(MouseButtons button);
extern SemaphoreHandle_t frame_mutex;
extern atomic_uintptr_t mouse_endpoint_atomic;

extern atomic_bool suppress_send_state;

void safe_commit_frame_changes(uint8_t busid, uint8_t ep_num,
                                EndpointDescriptor *ep_desc,
                                const uint8_t *input_data, uint16_t input_length);

extern bool FrameBuilder_SubmitCommit(uint8_t busid, uint8_t ep_num, EndpointDescriptor *ep_desc,
                                const uint8_t *input_data, uint16_t input_length);
// Function Prototypes
void handle_com_command(DeviceInfo *dev_info, uint8_t *buffer, uint16_t length);
void clear_bits_in_endpoint_buffer(uint8_t *buffer, uint16_t offset, uint8_t size);
void set_bits_in_endpoint_buffer(uint8_t *buffer, uint16_t offset, uint8_t size);
void set_button_lock(EndpointDescriptor *endpoint, uint16_t button_enum, uint8_t lock_state);
const char* get_axis_lock_name(AxisLocks axis_lock_enum);
void set_axis_lock_x(EndpointDescriptor *endpoint, bool lock);
void set_axis_lock_y(EndpointDescriptor *endpoint, bool lock);
void clear_bitmap_bits(uint16_t *bitmap, uint16_t offset, uint16_t size);
uint8_t extract_bits_from_buffer(const uint8_t *buffer, uint16_t offset, uint8_t size);
void handle_endpoint_transfer(const uint8_t *data, uint16_t length);
EndpointDescriptor* find_endpoint_by_id(uint8_t endpoint_id);
extern bool add_to_queue(uint8_t busid, uint8_t ep, const uint8_t *payload, uint16_t data_length, bool high_priority, bool from_isr);
int get_endpoint_descriptors(uint8_t ep_num, int *desc_indices, int max_entries);
int find_mouse_index_by_descriptor(EndpointDescriptor *desc);

void deactivate_mouse(int index);
void activate_mouse(int index);
void lock_mice_array(void);
void unlock_mice_array(void);

void write_pending_move(EndpointDescriptor *endpoint, int16_t x_move, int16_t y_move);
void write_pending_wheel_move(EndpointDescriptor *endpoint, int8_t wheel_move);

// new functions:// Assuming ep_num is uint8_t and matched_endpoint is a pointer to EndpointDescriptor
void commit_frame_changes_with_cached_frame(uint8_t ep_num, EndpointDescriptor *ep_desc);
void commit_frame_changes(uint8_t busid, uint8_t ep_address, EndpointDescriptor *ep_desc,
                          const uint8_t *input_data, uint16_t input_length);
                        
void zero_axis_in_buffer(uint8_t *buffer, size_t buffer_length,
                         uint16_t bit_offset, uint8_t axis_size_bits);


uint16_t build_final_frame(EndpointDescriptor *ep_desc,
                           const uint8_t *input_data, uint16_t input_length,
                           uint8_t *output_buffer, size_t output_buffer_size,
                           bool *frame_is_empty);
bool apply_locks_and_changes(EndpointDescriptor *ep_desc, uint8_t *buffer, uint16_t buffer_length);
void Get_Actual_button_states(MouseReportData *mouse_data, const uint8_t *buffer, size_t buffer_length, uint16_t offset_shift_bits);

void clear_button_in_last_cached_frame(EndpointDescriptor *endpoint, MouseButtons button_enum);

extern void get_all_catches(EndpointDescriptor *endpoint);

#endif // COMMANDS_H
