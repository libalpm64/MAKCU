#ifndef KEYBOARD_HANDLERS_H
#define KEYBOARD_HANDLERS_H

#include "parse.h"
#include <stdint.h>
#include <stdbool.h>

// Keyboard handler functions
void handle_key_down(EndpointDescriptor *ep, uint16_t key_value);
void handle_key_up(EndpointDescriptor *ep, uint16_t key_value);
void handle_key_press(EndpointDescriptor *ep, uint16_t key_value, int32_t press_time, int32_t random_range);
void handle_key_string(EndpointDescriptor *ep, const char *str, size_t len);
uint8_t handle_key_isdown(EndpointDescriptor *ep, uint16_t key_value);
void handle_key_multidown(EndpointDescriptor *ep, uint16_t *key_values, size_t count);
void handle_key_multiup(EndpointDescriptor *ep, uint16_t *key_values, size_t count);
void handle_key_multipress(EndpointDescriptor *ep, uint16_t *key_values, size_t count, int32_t press_time, int32_t random_range);
void handle_key_mask(EndpointDescriptor *ep, uint16_t key_value, uint8_t mode);
void handle_key_remap(EndpointDescriptor *ep, uint16_t source_key, uint16_t target_key);

// Utility function for key code mapping
uint16_t get_key_code(char key);

#endif // KEYBOARD_HANDLERS_H