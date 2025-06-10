// Keyboard_Commit.h
#ifndef KEYBOARD_COMMIT_H
#define KEYBOARD_COMMIT_H

#include "uart_.h"
#include "parse.h"
#include <stdatomic.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#define KEYBOARD_COMMIT_TAG "KeyboardCommit"

// Task handle for the keyboard commit task
extern TaskHandle_t keyboard_commit_task_handle;

extern _Atomic bool keyboard_catch_enabled;

// Atomic flag to indicate pending keyboard commits
extern _Atomic bool keyboard_commit_pending;

// Mutex for keyboard frame updates
extern portMUX_TYPE keyboard_mux;



extern _Atomic(EndpointDescriptor *) keyboard_endpoint_atomic;

// Initialize the keyboard commit task
void initialize_keyboard_commit_task(void);

// Commit keyboard frame changes
void commit_keyboard_frame_changes(uint8_t busid, uint8_t ep_address, EndpointDescriptor *ep_desc,
                                  const uint8_t *input_data, size_t input_length);

// Keyboard commit task
void keyboard_commit_task(void *param);

// Handle keyboard endpoint HID requests
void handle_endpoint_keyboard(const struct usb_hiddev_request *req, EndpointDescriptor *ep);

#endif // KEYBOARD_COMMIT_H