// FrameBuilder.c
#include "FrameBuilder.h"


#define FRAME_BUILDER_QUEUE_SIZE 10

typedef struct {
    uint8_t busid;
    uint8_t ep_address;
    EndpointDescriptor *ep_desc;
    const uint8_t *input_data;
    uint16_t input_length;
} FrameCommitRequest;

static QueueHandle_t frame_commit_queue = NULL;


static void FrameBuilder_Task(void *pvParameters);

// Initialize the Frame Builder
void FrameBuilder_Init(void) {
    frame_commit_queue = xQueueCreate(FRAME_BUILDER_QUEUE_SIZE, sizeof(FrameCommitRequest));
    configASSERT(frame_commit_queue != NULL);

    // Initialize frame_mutex here only
    frame_mutex = xSemaphoreCreateMutex();
    configASSERT(frame_mutex != NULL);

    BaseType_t result = xTaskCreate(
        FrameBuilder_Task,
        "FrameBuilderTask",
        4096, // Stack size
        NULL,
        tskIDLE_PRIORITY + 2, // Priority
        NULL
    );
    configASSERT(result == pdPASS);
}

// Submit a commit request to the Frame Builder
bool FrameBuilder_SubmitCommit(uint8_t busid, uint8_t ep_address, EndpointDescriptor *ep_desc,
                                const uint8_t *input_data, uint16_t input_length) {
    if (frame_commit_queue == NULL) {
        return false; // Not initialized
    }

    FrameCommitRequest request = {
        .busid = busid,
        .ep_address = ep_address, // Changed field name
        .ep_desc = ep_desc,
        .input_data = input_data,
        .input_length = input_length
    };

    if (xQueueSend(frame_commit_queue, &request, (TickType_t)0) != pdPASS) {
        // Queue full
        if (logger && logger->current_level >= WARNING) {
            log_message(WARNING, "FrameBuilder", (const uint8_t *)"Frame commit queue full.", 23);
        }
        return false;
    }

    return true;
}


// Frame Builder Task Implementation
static void FrameBuilder_Task(void *pvParameters) {
    FrameCommitRequest request;
    while (1) {
        // Wait for a frame commit request
        if (xQueueReceive(frame_commit_queue, &request, portMAX_DELAY) == pdPASS) {
            if (request.ep_desc == NULL) {
                if (logger && logger->current_level >= WARNING) {
                    log_message(WARNING, "FrameBuilder_Task",
                                (const uint8_t *)"Received frame commit request with NULL ep_desc.", 54);
                }
                continue; // Skip invalid requests
            }

            // Directly commit the frame without taking the mutex here
            commit_frame_changes(request.busid, request.ep_address, request.ep_desc, 
                                 request.input_data, request.input_length);
        }
    }
}

