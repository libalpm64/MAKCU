#include "Commands_KM.h"

/// -----------------------
/// Globals used by Commands_KM.c
/// -----------------------
SemaphoreHandle_t km_button_semaphore = NULL;  // must define here
volatile bool suppress_send_state = false;     // must define here
TaskHandle_t kmQueueTaskHandle = NULL;

// The queue array + indices + tracker
KM_CommandItem command_queue[MAX_QUEUE_SIZE];
int queue_head = 0;
int queue_tail = 0;
GlobalCommandTracker g_command_tracker = { -1, -1 };


bool is_queue_full(void);

static void commit_all_active_endpoints(void);

// -------------------------------------------------------------------------
// Public functions (declared extern in the header)
// -------------------------------------------------------------------------
void init_km_command_queue(void) {
    // Example log message
    if (logger && logger->current_level >= INFO) {
        log_message(INFO, __func__,
                    (const uint8_t *)"[INFO] KM command queue initialized successfully",
                    strlen("[INFO] KM command queue initialized successfully"));
    }
}

void KM_CommandQueueTask(void *pvParameters)
{
    const TickType_t tickDelay = pdMS_TO_TICKS(1); 

    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        while (queue_head != queue_tail)
        {
            KM_CommandItem currentCmd = command_queue[queue_head];
            queue_head = (queue_head + 1) % MAX_QUEUE_SIZE;

            if (uxSemaphoreGetCount(frame_semaphore) > 0)
            {
                process_km_command(currentCmd.frame_data, currentCmd.frameSize);
                commit_all_active_endpoints();
            }
            else
            {
                vTaskDelay(tickDelay);
                continue;
            }

            vTaskDelay(tickDelay);
            if (currentCmd.overwritable) {
                switch (currentCmd.command_id) {
                    case KM_MOVE:
                        g_command_tracker.move_index = -1;
                        break;
                    case KM_WHEEL:
                        g_command_tracker.wheel_index = -1;
                        break;
                    default:
                        break;
                }
            }
        }
    }
}


static void commit_all_active_endpoints(void)
{
    for (int i = 0; i < MAX_MICE; i++) {
        if (atomic_load(&g_mice[i].in_use) &&
            g_mice[i].ep_desc != NULL &&
            g_mice[i].ep_desc->in_endpoint != 0)
        {
            uint8_t ep_num = g_mice[i].ep_desc->in_endpoint;
            commit_frame_changes_with_cached_frame(ep_num, g_mice[i].ep_desc);
        }
    }
}

void create_km_processing_task(void) {
    BaseType_t result = xTaskCreate(
        KM_CommandQueueTask,  
        "KMProcTask",
        8096,                  
        NULL,
        tskIDLE_PRIORITY + 2,
        &kmQueueTaskHandle  
    );
    configASSERT(result == pdPASS);
}

// -------------- Static (internal) queue helpers --------------

bool is_queue_full(void) {
    return ((queue_tail + 1) % MAX_QUEUE_SIZE) == queue_head;
}

bool enqueue_command(KM_CommandItem *item, int *store_index) {
    if (is_queue_full()) {
        return false;
    }

    command_queue[queue_tail] = *item;
    if (store_index) {
        *store_index = queue_tail;
    }

    queue_tail = (queue_tail + 1) % MAX_QUEUE_SIZE;

    // Notify the KM command queue task that a new command is available
    if (kmQueueTaskHandle != NULL) {
        xTaskNotifyGive(kmQueueTaskHandle);
    }

    return true;
}


