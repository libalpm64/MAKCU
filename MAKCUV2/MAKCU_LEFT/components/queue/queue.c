#include "queue.h"
#include "usbd_core.h"
#include <string.h>
#include <stdatomic.h>
#include <inttypes.h>
#include "esp_log.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "USB_Queue";

static QueueHandle_t usb_queue = NULL, usb_transfer_complete_events = NULL;
static TaskHandle_t usb_task_handle = NULL;
#define USB_QUEUE_SIZE 8

void init_usb_queue(void) {
    if (usb_queue == NULL) {
        usb_queue = xQueueCreate(USB_QUEUE_SIZE, sizeof(QueueItem));
        if (usb_queue) {
            ESP_LOGI(TAG, "USB queue created successfully with size %d", USB_QUEUE_SIZE);
        } else {
            ESP_LOGE(TAG, "Unable to create USB queue");
        }
    } else {
        ESP_LOGW(TAG, "USB queue already initialized");
    }
}

void initialize_Queue(void) {

    ESP_LOGI(TAG, "Initializing USB queue...");
    init_usb_queue();
    if (usb_queue) {
        if (xTaskCreate(usb_queue_task, "USBQueueTask", TASK_STACK_SIZE, NULL, TASK_PRIORITY, &usb_task_handle) == pdPASS) {
            ESP_LOGI(TAG, "USBQueueTask created successfully");
        } else {
            ESP_LOGE(TAG, "Failed to create USBQueueTask");
        }
    }
    usb_transfer_complete_events = xQueueCreate(TRANSFER_QUEUE_SIZE, sizeof(TransferCompleteItem));
    if (usb_transfer_complete_events) {
        ESP_LOGI(TAG, "usb_transfer_complete_events created successfully");
    } else {
        ESP_LOGE(TAG, "Failed to create usb_transfer_complete_events");
    }
}


bool add_to_queue(uint8_t busid, uint8_t ep, const uint8_t *payload, uint16_t data_length,
                  bool high_priority, bool from_isr)
{
    if (!usb_queue) {
        return false;
    }

    // Prepare the queue item
    QueueItem item = {
        .busid = busid,
        .ep = ep,
        .data_length = (data_length > MAX_DATA_SIZE) ? MAX_DATA_SIZE : data_length,
        .data = {0}  // Ensure the data array is zero-initialized if needed
    };
    memcpy(item.data, payload, item.data_length);

    if (from_isr) {
        BaseType_t higher_priority_task_woken = pdFALSE;
        // Attempt to enqueue the item normally
        if (xQueueSendFromISR(usb_queue, &item, &higher_priority_task_woken) != pdPASS) {
            // Queue is full, so drop the new item.
            portYIELD_FROM_ISR(higher_priority_task_woken);
            return false;
        }
        portYIELD_FROM_ISR(higher_priority_task_woken);
        return true;
    } else {
        // Attempt to enqueue the item normally with a timeout
        if (xQueueSend(usb_queue, &item, (TickType_t)10) != pdPASS) {
            // Queue is full, so drop the new item.
            return false;
        }
        return true;
    }
}




void usb_queue_task(void *pvParameters) {
    QueueItem item;
    TransferCompleteItem transfer;

    while (1) {
        if (xQueueReceive(usb_queue, &item, portMAX_DELAY)) {

            if (item.data_length > MAX_DATA_SIZE) {
                item.data_length = MAX_DATA_SIZE;
            }

            usbd_ep_start_write(item.busid, item.ep, item.data, item.data_length);

            if (xQueueReceive(usb_transfer_complete_events, &transfer, portMAX_DELAY)) {
                // Process transfer completion status
            } else {
                // Handle failed transfer completion notification
            }
        }
    }
}




void usb_transfer_complete_callback(uint8_t busid, uint8_t ep, uint32_t status) {
    TransferCompleteItem item = {busid, ep, status};
    BaseType_t higher = pdFALSE;

    // Flash LED indicators
    rgb_led_flash();
    triggerLedFlash();

    xQueueSendFromISR(usb_transfer_complete_events, &item, &higher);
    portYIELD_FROM_ISR(higher);

}

