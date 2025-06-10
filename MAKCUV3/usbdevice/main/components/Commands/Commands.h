#ifndef COMMAND1_H
#define COMMAND1_H

#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "parse.h"
#include "RGB.h"
#include "storage.h"
#include "uart_.h"

typedef enum {
    HELLO_MAKCU     = 0xA1,
    MAKCU_API       = 0xA2,
    KM_COMMAND      = 0x2E,
    GET_BAUD_RATE   = 0xA4,
    SET_BAUD_RATE   = 0xA5,
} Command;

extern TaskHandle_t readyTaskHandle;

// Function prototypes
void uart0_commands(const uint8_t *data, size_t size);
void usbd_event_handler(uint8_t busid, uint8_t event);
void init_usb_queue(void);
extern void KM_Command(const uint8_t *frame_data, size_t frameSize);

// Command handler prototypes
void handle_get_baud_rate(const uint8_t *payload, size_t payload_size);
void handle_set_baud_rate(const uint8_t *payload, size_t payload_size);
void handle_unknown_command(Command response, const uint8_t *payload, size_t payload_size);

// Main command dispatch function
void uart0_commands(const uint8_t *data, size_t size);

// External symbols from log1
extern EndpointDescriptor endpoint_descriptors[MAX_ENDPOINTS];
extern void write_pending_move(EndpointDescriptor *endpoint, int16_t x_move, int16_t y_move);
extern bool FrameBuilder_SubmitCommit(uint8_t busid, uint8_t ep_address, EndpointDescriptor *ep_desc,
                                        const uint8_t *input_data, size_t input_length);

                                        
void return_hello(void);
#endif // COMMAND1_H
