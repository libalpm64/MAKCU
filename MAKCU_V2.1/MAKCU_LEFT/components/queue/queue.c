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

void init_usb_queue(void) {
    
    if (usb_queue == NULL) {
        usb_queue = xQueueCreate(1, sizeof(QueueItem));
        if (usb_queue) {
            ESP_LOGI(TAG, "USB queue created successfully with size %d", MAX_QUEUE_SIZE);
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

bool add_to_queue(uint8_t busid, uint8_t ep, const uint8_t *payload, uint16_t data_length, bool high_priority, bool from_isr) {
    if (!usb_queue) {
        ESP_LOGE(TAG, "USB queue not initialized");
        return false;
    }

    // Prepare the queue item
    QueueItem item = {
        .busid = busid,
        .ep = ep,
        .data_length = (data_length > MAX_DATA_SIZE) ? MAX_DATA_SIZE : data_length,
        .data = {0}
    };
    memcpy(item.data, payload, item.data_length);

    if (from_isr) {
        BaseType_t higher_priority_task_woken = pdFALSE;

        if (high_priority) {
            // High-priority items always overwrite the queue
            bool success = (xQueueOverwriteFromISR(usb_queue, &item, &higher_priority_task_woken) == pdPASS);
            portYIELD_FROM_ISR(higher_priority_task_woken);
            return success;
        } else {
            // Low-priority items overwrite if the queue is full
            if (xQueueSendFromISR(usb_queue, &item, &higher_priority_task_woken) != pdPASS) {
                ESP_LOGW(TAG, "Queue full, overwriting with low-priority item from ISR: BusID=%d, EP=%d", item.busid, item.ep);
                bool success = (xQueueOverwriteFromISR(usb_queue, &item, &higher_priority_task_woken) == pdPASS);
                portYIELD_FROM_ISR(higher_priority_task_woken);
                return success;
            }
            return true;
        }
    } else {
        if (high_priority) {
            // High-priority items always overwrite the queue
            return (xQueueOverwrite(usb_queue, &item) == pdPASS);
        } else {
            // Low-priority items overwrite if the queue is full
            if (xQueueSend(usb_queue, &item, 0) != pdPASS) {
                ESP_LOGW(TAG, "Queue full, overwriting with low-priority item: BusID=%d, EP=%d", item.busid, item.ep);
                return (xQueueOverwrite(usb_queue, &item) == pdPASS);
            }
            return true;
        }
    }
}


void usb_queue_task(void *pvParameters) {
    QueueItem item;
    TransferCompleteItem transfer;

    while (1) {
        if (xQueueReceive(usb_queue, &item, portMAX_DELAY)) {
            ESP_LOGD(TAG, "Processing item: BusID=%d, EP=%d, Length=%d", item.busid, item.ep, item.data_length);

            if (item.data_length > MAX_DATA_SIZE) {
                ESP_LOGE(TAG, "Data length %d exceeds MAX_DATA_SIZE. Truncating.", item.data_length);
                item.data_length = MAX_DATA_SIZE;
            }

            ESP_LOGD(TAG, "Sending data to USB endpoint: BusID=%d, EP=%d, Length=%d", item.busid, item.ep, item.data_length);
            usbd_ep_start_write(item.busid, item.ep, item.data, item.data_length);

            if (xQueueReceive(usb_transfer_complete_events, &transfer, portMAX_DELAY)) {
                ESP_LOGD(TAG, "Transfer complete: BusID=%d, EP=%d, Status=%" PRIu32, transfer.busid, transfer.ep, transfer.status);
            } else {
                ESP_LOGE(TAG, "Failed to receive transfer completion notification");
            }
        } else {
            ESP_LOGW(TAG, "No item received from USB queue");
        }
    }
}


void usb_transfer_complete_callback(uint8_t busid, uint8_t ep, uint32_t status) {
    TransferCompleteItem item = {busid, ep, status};
    BaseType_t higher = pdFALSE;

    // Flash LED indicators
    rgb_led_flash();
    triggerLedFlash();

    // Attempt to queue the transfer complete event
    xQueueSendFromISR(usb_transfer_complete_events, &item, &higher);

    

    // Trigger a context switch if needed
    portYIELD_FROM_ISR(higher);

}

