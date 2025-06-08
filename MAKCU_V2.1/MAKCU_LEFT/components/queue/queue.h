#ifndef USB_QUEUE_COMPONENT_H
#define USB_QUEUE_COMPONENT_H

#include <stdint.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <inttypes.h>
#include <log1.h>

#define MAX_DATA_SIZE 64
#define TRANSFER_QUEUE_SIZE 10
#define TASK_STACK_SIZE 5096
#define TASK_PRIORITY 5
#define MAX_QUEUE_SIZE 3

typedef struct {
    uint8_t busid;
    uint8_t ep;
    uint16_t data_length;
    uint8_t data[MAX_DATA_SIZE];
} QueueItem;

typedef struct {
    uint8_t busid;
    uint8_t ep;
    uint32_t status;
} TransferCompleteItem;

extern TaskHandle_t kmQueueTaskHandle;

void init_usb_queue(void);
void initialize_Queue(void);

void handle_com_command(uint8_t ep, uint8_t *sendMouseCommand_buffer, uint16_t length);
bool add_to_queue(uint8_t busid, uint8_t ep, const uint8_t *payload, uint16_t data_length, bool high_priority, bool from_isr);
void usb_queue_task(void *pvParameters);
extern void usb_transfer_complete_callback(uint8_t busid, uint8_t ep, uint32_t status);
extern void rgb_led_flash(void);
extern void triggerLedFlash(void);
extern void log_message(LogLevel level, const char *function, const uint8_t *data, uint16_t size);

#endif // USB_QUEUE_COMPONENT_H
