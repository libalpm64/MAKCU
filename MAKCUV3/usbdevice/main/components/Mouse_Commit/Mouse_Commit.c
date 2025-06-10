#include "Mouse_Commit.h"
#include "Commands_KM.h"
#include <string.h>
#include <stdatomic.h>
#include <math.h>  
#include "esp_system.h"  

//#define DEBUG
#define TAG "COMMIT_FRAME"
#define COMMIT_TAG "CommitFrame"
#define BUTTON_LOCK "Button_Lock"

_Atomic bool buttons_enabled = ATOMIC_VAR_INIT(false);
_Atomic uint8_t actual_button_mask = ATOMIC_VAR_INIT(0);
_Atomic bool is_injection_move = ATOMIC_VAR_INIT(false);
_Atomic(EndpointDescriptor *) mouse_endpoint_atomic = ATOMIC_VAR_INIT(NULL);
atomic_bool suppress_send_state = ATOMIC_VAR_INIT(false);
int endpoint_lookup[MAX_ENDPOINTS][MAX_DESCRIPTOR_ENTRIES];
static const uint8_t BIT_MASKS[8] = { 1, 2, 4, 8, 16, 32, 64, 128 };
static portMUX_TYPE frame_mux = portMUX_INITIALIZER_UNLOCKED;
portMUX_TYPE mouse_mux = portMUX_INITIALIZER_UNLOCKED;
_Atomic TickType_t last_mouse_frame_tick = ATOMIC_VAR_INIT(0);
_Atomic bool committed_this_tick = false;
_Atomic int16_t pending_x_move_inj = 0;
_Atomic int16_t pending_y_move_inj = 0;
_Atomic int16_t pending_x_move_phys = 0;
_Atomic int16_t pending_y_move_phys = 0;
_Atomic int16_t pending_wheel_move_phys = 0;
_Atomic int16_t pending_wheel_move_inj = 0;
_Atomic bool commit_pending = ATOMIC_VAR_INIT(false);

_Atomic int32_t smooth_total_x   = 0;      /* pixels still to travel */
_Atomic int32_t smooth_total_y   = 0;
_Atomic uint16_t smooth_steps    = 0;      /* segments left          */
_Atomic int16_t  smooth_step_x   = 0;      /* Δ emitted each frame   */
_Atomic int16_t  smooth_step_y   = 0;
/* ----------------   curved-move scratch-pad   ------------------- */

// maximum number of segments should be 170 to remain under 1ms
#define SMOOTH_MAX_SEGMENTS   1024         /* sane upper-bound      */

static int32_t smooth_dx[SMOOTH_MAX_SEGMENTS];
static int32_t smooth_dy[SMOOTH_MAX_SEGMENTS];
static _Atomic uint16_t smooth_len = 0;    /* total steps in table  */
static _Atomic uint16_t smooth_pos = 0;    /* next slot to consume  */


#define COMMIT_TICK_RATE pdMS_TO_TICKS(1)
TaskHandle_t commit_task_handle = NULL;

SemaphoreHandle_t frame_mutex;

// timers
static TimerHandle_t bezier_timer = NULL;
static void bezier_timer_cb(TimerHandle_t xTimer);



// Store previous actual_button_states for change detection
static uint8_t prev_actual_button_states[MAX_BUTTONS] = {0};

static void enqueue_bezier_move(EndpointDescriptor *ep,
    int32_t  dx,  int32_t  dy,
    uint16_t segments,
    bool     use_ctrl,
    int32_t  cx,  int32_t  cy);


    void write_pending_smooth_move_ctrl(EndpointDescriptor *ep,
        int32_t  dx,  int32_t  dy,
        uint16_t segments,
        int32_t  cx,  int32_t  cy)
{
enqueue_bezier_move(ep, dx, dy, segments, /*use_ctrl=*/true, cx, cy);
}


static inline void notify_commit_task(void)
{
    if (commit_task_handle) {
        xTaskNotifyGive(commit_task_handle);
        __asm__ volatile("" ::: "memory");
    }
}


void sync_report_id(EndpointDescriptor *ep_desc)
{
    if (!ep_desc || !ep_desc->mouse_report_data) {
#ifdef DEBUG
        ESP_LOGW(COMMIT_TAG, "sync_report_id: Invalid ep_desc or mouse_report_data");
#endif
        return;
    }
    MouseReportData *md = ep_desc->mouse_report_data;
    md->mouse_report_id = ep_desc->report_id;
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "sync_report_id: Set mouse_report_id=%d, has_report_id=%d",
             md->mouse_report_id, ep_desc->has_report_id);
#endif
}

void initialize_endpoint_descriptors(void)
{
    for (int i = 0; i < MAX_ENDPOINTS; i++) {
        endpoint_descriptors[i].hid_staging_frame_length = 0;
        endpoint_descriptors[i].has_report_id = false;
        endpoint_descriptors[i].report_id = 0;
        endpoint_descriptors[i].last_committed_frame_length = 0;
        endpoint_descriptors[i].last_frame_was_empty = false;
        endpoint_descriptors[i].cached_frame_lengths[0] = 0;
        endpoint_descriptors[i].cached_frame_lengths[1] = 0;
        endpoint_descriptors[i].active_frame_index = 0;
        endpoint_descriptors[i].in_use = false;
        endpoint_descriptors[i].has_parsed = false;
        atomic_init(&endpoint_descriptors[i].hid_staging_pending, false);
        if (endpoint_descriptors[i].mouse_report_data) {
            sync_report_id(&endpoint_descriptors[i]);
        }
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "Initialized endpoint %d: hid_staging_frame_length=0, has_report_id=%d, report_id=%d",
                 i, endpoint_descriptors[i].has_report_id, endpoint_descriptors[i].report_id);
#endif
    }
}

static inline void update_bit_in_buffer(uint8_t *buffer,
                                        size_t buffer_size,
                                        size_t bit_pos,
                                        bool set)
{
    if (bit_pos >= buffer_size * 8) {
        return;
    }
    size_t byte_pos = bit_pos / 8;
    uint8_t bit_in_byte = bit_pos % 8;
    if (set) {
        buffer[byte_pos] |= (1U << bit_in_byte);
    } else {
        buffer[byte_pos] &= ~(1U << bit_in_byte);
    }
}

/* --------------------------------------------------------------------
 *  Task: mouse_commit – dequeues staged frames, applies changes, sends HID
 * --------------------------------------------------------------------*/
void mouse_commit(void *param)
{
    (void)param;
    EndpointDescriptor *ep_desc;

#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "mouse_commit task started");
#endif

    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY); // Wait for notification

        /* Load the endpoint descriptor */
        ep_desc = atomic_load_explicit(&mouse_endpoint_atomic, memory_order_relaxed);
        if (!ep_desc || !ep_desc->mouse_report_data) {
            continue;
        }

        /* Is there anything to do? */
        bool has_work = atomic_load(&commit_pending) ||
                        atomic_load(&ep_desc->hid_staging_pending) ||
                        (atomic_load(&smooth_pos) < atomic_load(&smooth_len));
        if (!has_work) {
            continue;
        }

        /* Pick the source frame (cached or staging) */
        const uint8_t *base;
        size_t len;

        portENTER_CRITICAL(&mouse_mux);
        if (atomic_load(&ep_desc->hid_staging_pending)) {
            base = ep_desc->hid_staging_frame;
            len  = ep_desc->hid_staging_frame_length;
            atomic_store(&ep_desc->hid_staging_pending, false);
        } else {
            base = ep_desc->last_committed_frame;
            len  = ep_desc->last_committed_frame_length;
        }
        portEXIT_CRITICAL(&mouse_mux);

#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "mouse_commit: Processing frame (len=%u, smooth_pos=%u, smooth_len=%u)",
                 len, atomic_load(&smooth_pos), atomic_load(&smooth_len));
#endif

        /* Build & send the next HID frame */
        commit_frame_changes(/*bus=*/0,
                             ep_desc->in_endpoint,
                             ep_desc,
                             base,
                             len);

        /* Automatic catch_(…) notifications (manual mode) */
        if (catch_enabled) {
            MouseReportData *md = ep_desc->mouse_report_data;
            for (size_t btn = 0; btn < MAX_BUTTONS; ++btn) {
                if (md->button_locks[btn] && !md->catch_button_states[btn]) {
                    uint8_t curr = md->actual_button_states[btn];
                    if (curr != prev_actual_button_states[btn]) {
                        MouseButtons b  = (MouseButtons)(btn + 1);
                        const char  *al = catch_alias_for_button(b);
                        char msg[32];
                        int  n = snprintf(msg, sizeof msg, "%s(%d)", al, curr ? 1 : 2);
                        if (n > 0 && n < (int)sizeof msg)
                            sendMessage0((uint8_t *)msg, n, false);
                        prev_actual_button_states[btn] = curr;
                    }
                }
            }
        }

        /* Bookkeeping */
        atomic_store(&last_mouse_frame_tick, xTaskGetTickCount());
        atomic_store(&committed_this_tick, true);

#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "mouse_commit: Frame committed (tick=%u)", (unsigned)xTaskGetTickCount());
#endif
    }
}

void initialize_mouse_commit_task(void)
{
    xTaskCreate(mouse_commit, "MouseCommitTask", 4096, NULL, 8, &commit_task_handle);

   // periodic 1-tick timer
   bezier_timer = xTimerCreate("BezierTimer",
    COMMIT_TICK_RATE,  // 1 ms
    pdFALSE,           // one‐shot
    NULL,
    bezier_timer_cb);

    configASSERT(bezier_timer);
}

void set_bitmap_bits(size_t *bitmap, size_t offset, size_t size)
{
#ifdef DEBUG
    size_t old_bitmap = *bitmap; // Only declare for debug logging
#endif
    for (size_t bit = 0; bit < size; bit++) {
        if ((offset + bit) < 16) {
            *bitmap |= (1 << (offset + bit));
        }
    }
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "set_bitmap_bits: offset=%u, size=%u, old_bitmap=0x%04X, new_bitmap=0x%04X",
             offset, size, old_bitmap, *bitmap);
#endif
}

void clear_bitmap_bits(size_t *bitmap, size_t offset, size_t size)
{
#ifdef DEBUG
    size_t old_bitmap = *bitmap; // Only declare for debug logging
#endif
    for (size_t bit = 0; bit < size; bit++) {
        if ((offset + bit) < 16) {
            *bitmap &= ~(1 << (offset + bit));
        }
    }
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "clear_bitmap_bits: offset=%u, size=%u, old_bitmap=0x%04X, new_bitmap=0x%04X",
             offset, size, old_bitmap, *bitmap);
#endif
}

EndpointDescriptor *find_endpoint_by_id(uint8_t endpoint_id)
{
    if ((endpoint_id & 0x7F) == 0) {
//#ifdef DEBUG
//        ESP_LOGD(COMMIT_TAG, "find_endpoint_by_id: endpoint_id=0x%02X is control endpoint, returning NULL", endpoint_id);
//#endif
        return NULL;
    }
    uint8_t ep_index = (endpoint_id & 0x7F) - 1;
    if (ep_index >= MAX_ENDPOINTS) {
//#ifdef DEBUG
//        ESP_LOGD(COMMIT_TAG, "find_endpoint_by_id: ep_index=%u exceeds MAX_ENDPOINTS=%d, returning NULL", ep_index, MAX_ENDPOINTS);
//#endif
        return NULL;
    }
    EndpointDescriptor *ep_desc = &endpoint_descriptors[ep_index];
    if (ep_desc->in_endpoint == endpoint_id || ep_desc->out_endpoint == endpoint_id) {
//#ifdef DEBUG
//        ESP_LOGD(COMMIT_TAG, "find_endpoint_by_id: Found endpoint for id=0x%02X at index=%u", endpoint_id, ep_index);
//#endif
        return ep_desc;
    }
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "find_endpoint_by_id: No match for endpoint_id=0x%02X, returning NULL", endpoint_id);
#endif
    return NULL;
}

void pack_bits_into_bytes(const size_t *states, size_t num_buttons,
                          uint8_t *buffer, size_t buffer_size)
{
    size_t required_size = (num_buttons + 7) / 8;
    if (buffer_size < required_size) {
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "pack_bits_into_bytes: buffer_size=%u < required_size=%u, returning", buffer_size, required_size);
#endif
        return;
    }
    memset(buffer, 0, required_size);
    for (size_t i = 0; i < num_buttons; i++) {
        if (states[i] & 1U) {
            buffer[i >> 3] |= BIT_MASKS[i & 7];
#ifdef DEBUG
            ESP_LOGD(COMMIT_TAG, "pack_bits_into_bytes: Set bit for button %u, buffer[%u]=0x%02X", i, i >> 3, buffer[i >> 3]);
#endif
        }
    }
}

void get_button_states(EndpointDescriptor *endpoint, uint8_t *state_buffer, size_t buffer_size)
{
    if (endpoint == NULL || endpoint->mouse_report_data == NULL) {
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "get_button_states: endpoint=%p or mouse_report_data NULL, returning", endpoint);
#endif
        return;
    }
    pack_bits_into_bytes(endpoint->mouse_report_data->button_states,
                         MAX_BUTTONS, state_buffer, buffer_size);
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "get_button_states: Packed button states into buffer, first byte=0x%02X", state_buffer[0]);
#endif
}

int get_endpoint_descriptors(uint8_t ep_num, int *desc_indices, int max_entries)
{
    if (ep_num >= MAX_ENDPOINTS) {
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "get_endpoint_descriptors: ep_num=%u >= MAX_ENDPOINTS=%d, returning 0", ep_num, MAX_ENDPOINTS);
#endif
        return 0;
    }
    int count = 0;
    for (int j = 0; j < MAX_DESCRIPTOR_ENTRIES && count < max_entries; j++) {
        int desc_index = endpoint_lookup[ep_num][j];
        if (desc_index != -1) {
            if (desc_index < 0 || desc_index >= MAX_ENDPOINT_DESCRIPTORS) {
#ifdef DEBUG
                ESP_LOGD(COMMIT_TAG, "get_endpoint_descriptors: Invalid desc_index=%d for ep_num=%u, skipping", desc_index, ep_num);
#endif
                continue;
            }
            desc_indices[count++] = desc_index;
#ifdef DEBUG
            ESP_LOGD(COMMIT_TAG, "get_endpoint_descriptors: Added desc_index=%d for ep_num=%u, count=%d", desc_index, ep_num, count);
#endif
        }
    }
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "get_endpoint_descriptors: Returning count=%d for ep_num=%u", count, ep_num);
#endif
    return count;
}

static inline void zero_axis_in_buffer(uint8_t *buffer,
                                       size_t buffer_length,
                                       size_t bit_offset,
                                       uint8_t axis_size_bits)
{
    if (!buffer || axis_size_bits == 0) {
        return;
    }
    size_t start_bit = bit_offset;
    size_t end_bit = bit_offset + axis_size_bits;
    if (start_bit >= buffer_length * 8) {
        return;
    }
    if (end_bit > buffer_length * 8) {
        end_bit = buffer_length * 8;
    }
    size_t start_byte = start_bit / 8;
    size_t end_byte = (end_bit + 7) / 8;
    if (start_byte < end_byte) {
        memset(buffer + start_byte, 0, end_byte - start_byte);
    }
    size_t trailing_bits = (end_byte * 8) - end_bit;
    if (trailing_bits && end_byte <= buffer_length) {
        uint8_t mask = (uint8_t)((1U << trailing_bits) - 1);
        buffer[end_byte - 1] &= mask;
    }
}

static inline void write_axis_value(uint8_t *buffer, size_t buffer_length,
                                    size_t offset, uint8_t size, int16_t value)
{
    if (size == 0 || size > (int)(sizeof(size_t) * 8)) {
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "write_axis_value: size=%u invalid (0 or >%u), returning", size, sizeof(size_t) * 8);
#endif
        return;
    }
    size_t mask = (1U << size) - 1;
    size_t shifted = ((size_t)value) & mask;
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "write_axis_value: offset=%u, size=%u, value=%d, mask=0x%04X, shifted=0x%04X",
             offset, size, value, mask, shifted);
#endif
    for (uint8_t bit = 0; bit < size; bit++) {
        size_t bitPos = offset + bit;
        if (bitPos >= buffer_length * 8)
            break;
        bool bitVal = (shifted & (1U << bit)) ? true : false;
        update_bit_in_buffer(buffer, buffer_length, bitPos, bitVal);
    }
}

static inline void swap_buffers(EndpointDescriptor *ep_desc)
{
    uint8_t old_index = ep_desc->active_frame_index;
    ep_desc->active_frame_index = 1 - old_index;
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG,
             "swap_buffers: Swapped active_frame_index from %u to %u",
             old_index, ep_desc->active_frame_index);
#endif
}

void write_pending_move(EndpointDescriptor *endpoint, int16_t x_move, int16_t y_move) {
    if (!endpoint || !endpoint->mouse_report_data) return;

    atomic_store(&smooth_len, 0);
    atomic_store(&smooth_pos, 0);
    atomic_store(&pending_x_move_inj, x_move);
    atomic_store(&pending_y_move_inj, y_move);
    atomic_store(&is_injection_move, true);
    atomic_store(&commit_pending, true);
    notify_commit_task();
}

void write_pending_wheel_move(EndpointDescriptor *endpoint, int8_t wheel)
{
    if (!endpoint || !endpoint->mouse_report_data) {
#ifdef DEBUG
        ESP_LOGW(COMMIT_TAG, "write_pending_wheel_move: Invalid endpoint or mouse_report_data");
#endif
        return;
    }
    atomic_store(&pending_wheel_move_inj, wheel);
    atomic_store(&is_injection_move, true);
    atomic_store(&commit_pending, true);
    notify_commit_task();
}

void set_button_state(EndpointDescriptor *endpoint, size_t button, bool state)
{
    if (!endpoint || !endpoint->mouse_report_data || button < BUTTON_LEFT || button > BUTTON_MAX) {
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "set_button_state: Invalid input: endpoint=%p, mouse_report_data=%p, button=%u",
                 endpoint, endpoint ? endpoint->mouse_report_data : NULL, button);
#endif
        return;
    }
    size_t idx = button - 1;
    portENTER_CRITICAL(&mouse_mux);
    endpoint->mouse_report_data->button_states[idx] = state ? 1 : 0;
    portEXIT_CRITICAL(&mouse_mux);
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "set_button_state: Set button %u to state=%u", button, state);
#endif
    clear_button_in_last_cached_frame(endpoint, button);
    atomic_store(&commit_pending, true);
    notify_commit_task();
}

void set_button_lock(EndpointDescriptor *endpoint, size_t button, uint8_t lock_state)
{
    if (!endpoint || !endpoint->mouse_report_data ||
        button < BUTTON_LEFT || button > MAX_BUTTONS)
        return;
    size_t idx = button - 1;
#ifdef DEBUG
    uint8_t applied_lock_state; // Declare only for debug
#endif
    portENTER_CRITICAL(&mouse_mux);
    endpoint->mouse_report_data->button_locks[idx] = lock_state;
#ifdef DEBUG
    applied_lock_state = endpoint->mouse_report_data->button_locks[idx];
#endif
    portEXIT_CRITICAL(&mouse_mux);
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "set_button_lock: button=%u, lock_state=%d", button, applied_lock_state);
#endif
}


const char *get_axis_lock_name(AxisLocks axis_lock_enum)
{
    switch (axis_lock_enum) {
        case AXIS_LOCK_MX: return "axis_lock_x(";
        case AXIS_LOCK_MY: return "axis_lock_y(";
        default: return "UNKNOWN_AXIS_LOCK";
    }
}

void set_axis_lock_x(EndpointDescriptor *endpoint, bool lock)
{
    if (!endpoint || !endpoint->mouse_report_data)
        return;
#ifdef DEBUG
    uint8_t lock_state; // Declare only for debug
#endif
    portENTER_CRITICAL(&mouse_mux);
    endpoint->mouse_report_data->axis_lock_x = lock ? 1 : 0;
#ifdef DEBUG
    lock_state = endpoint->mouse_report_data->axis_lock_x;
#endif
    portEXIT_CRITICAL(&mouse_mux);
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "set_axis_lock_x: axis_lock_x=%d", lock_state);
#endif
}

void set_axis_lock_y(EndpointDescriptor *endpoint, bool lock)
{
    if (!endpoint || !endpoint->mouse_report_data)
        return;
#ifdef DEBUG
    uint8_t lock_state; // Declare only for debug
#endif
    portENTER_CRITICAL(&mouse_mux);
    endpoint->mouse_report_data->axis_lock_y = lock ? 1 : 0;
#ifdef DEBUG
    lock_state = endpoint->mouse_report_data->axis_lock_y;
#endif
    portEXIT_CRITICAL(&mouse_mux);
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "set_axis_lock_y: axis_lock_y=%d", lock_state);
#endif
}

void handle_com_command(DeviceInfo *dev_info, uint8_t *buffer, size_t length)
{
    uint8_t ep_id = dev_info->last_ep;
    if (ep_id == 0x00) {
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "handle_com_command: ep_id=0x00, returning");
#endif
        return;
    }
    EndpointDescriptor *endpoint = find_endpoint_by_id(ep_id);
    if (endpoint == NULL) {
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "handle_com_command: No endpoint found for ep_id=0x%02X, returning", ep_id);
#endif
        return;
    }
    uint8_t ep_num = ep_id & 0x0F;
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "handle_com_command: Attempting commit for ep_num=0x%02X, length=%u", ep_num, length);
#endif
    attempt_commit(false, 0, ep_num, endpoint, buffer, length);
}

void clear_button_in_last_cached_frame(EndpointDescriptor *endpoint, MouseButtons button_enum)
{
    if (!endpoint || !endpoint->mouse_report_data) {
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "clear_button_in_last_cached_frame: endpoint=%p or mouse_report_data NULL, returning", endpoint);
#endif
        return;
    }
    if (button_enum < BUTTON_LEFT || button_enum > MAX_BUTTONS) {
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "clear_button_in_last_cached_frame: button_enum=%u out of range [%u, %u], returning",
                 button_enum, BUTTON_LEFT, MAX_BUTTONS);
#endif
        return;
    }
    MouseReportData *mouse_data = endpoint->mouse_report_data;
    size_t offset_shift_bits = endpoint->has_report_id ? 8 : 0;
    size_t button_index = button_enum - 1;
    size_t effective_offset_bits = mouse_data->button_offsets[button_index] + offset_shift_bits;
    uint8_t active_index = endpoint->active_frame_index;
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "clear_button_in_last_cached_frame: Clearing button %u, effective_offset_bits=%u, active_index=%u",
             button_enum, effective_offset_bits, active_index);
#endif
    update_bit_in_buffer(endpoint->cached_frames[active_index],
                         endpoint->cached_frame_lengths[active_index],
                         effective_offset_bits, false);
}



static void send_button_mask(EndpointDescriptor *ep_desc, uint8_t new_mask) {
    if (!ep_desc || !ep_desc->mouse_report_data) {
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "send_button_mask: Invalid ep_desc or mouse_report_data");
#endif
        return;
    }
    bool enabled = atomic_load(&buttons_enabled);
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "send_button_mask: enabled=%d, new_mask=0x%02X, current_mask=0x%02X",
             enabled, new_mask, atomic_load(&actual_button_mask));
#endif
    if (!enabled) return;
    if (new_mask == atomic_load(&actual_button_mask)) return;
    atomic_store(&actual_button_mask, new_mask);
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "send_button_mask: Sending mask=0x%02X", new_mask);
#endif
    sendMessage0(&new_mask, 1, false);
}

// Updated process_mouse_input
static void process_mouse_input(EndpointDescriptor *ep_desc,
    const uint8_t *data,
    size_t len)
{
if (!ep_desc || !ep_desc->is_mouse || !ep_desc->mouse_report_data || !data || len > MAX_DESCRIPTOR_SIZE) {
#ifdef DEBUG
ESP_LOGW(COMMIT_TAG, "process_mouse_input: Invalid input: ep_desc=%p, is_mouse=%d, mouse_report_data=%p, data=%p, len=%u",
ep_desc, ep_desc ? ep_desc->is_mouse : 0, ep_desc ? ep_desc->mouse_report_data : NULL, data, len);
#endif
return;
}
MouseReportData *md = ep_desc->mouse_report_data;
size_t expected_len = ep_desc->has_report_id ? md->mouse_urb_report_size + 1 : md->mouse_urb_report_size;
if (len != expected_len) {
#ifdef DEBUG
ESP_LOGW(COMMIT_TAG, "process_mouse_input: Invalid report length: got %u, expected %u",
len, expected_len);
#endif
return;
}
size_t shift = ep_desc->has_report_id ? 8 : 0;

#ifdef DEBUG
ESP_LOGD(COMMIT_TAG, "process_mouse_input: has_report_id=%d, report_id=%d, shift=%u, len=%u",
ep_desc->has_report_id, ep_desc->report_id, shift, len);
if (ep_desc->has_report_id && len > 0) {
ESP_LOGD(COMMIT_TAG, "process_mouse_input: Report ID in data=%d", data[0]);
}
#endif

if (ep_desc->has_report_id && len > 0 && data[0] != ep_desc->report_id) {
#ifdef DEBUG
ESP_LOGW(COMMIT_TAG, "process_mouse_input: Mismatched report ID: expected %d, got %d",
ep_desc->report_id, data[0]);
#endif
return;
}

uint8_t new_mask = 0;
for (size_t btn = 0; btn < MAX_BUTTONS; btn++) {
size_t bit_off = md->button_offsets[btn] + shift;
uint8_t state = 0;
if (bit_off < len * 8) {
size_t byte_index = bit_off / 8;
uint8_t bit_index = bit_off % 8;
state = (data[byte_index] >> bit_index) & 1;
}
md->actual_button_states[btn] = state;
md->cached_button_states[btn] = state;
if (state) {
new_mask |= (1 << btn);
}
#ifdef DEBUG
ESP_LOGD(COMMIT_TAG,
"process_mouse_input: btn=%u, offset=%u (byte=%u bit=%u) → state=%u",
(unsigned)btn + 1, (unsigned)bit_off,
(unsigned)(bit_off / 8), (unsigned)(bit_off % 8), (unsigned)state);
#endif
}

send_button_mask(ep_desc, new_mask);

int16_t x_move = 0;
int16_t y_move = 0;
int8_t wheel_move = 0;
size_t x_offset = md->x_offset + shift;
size_t y_offset = md->y_offset + shift;
size_t wheel_offset = md->wheel_offset + shift;

if (x_offset + md->x_size <= len * 8) {
x_move = read_axis_value(data, len, x_offset, md->x_size);
} else {
#ifdef DEBUG
ESP_LOGW(COMMIT_TAG, "process_mouse_input: Invalid X offset=%u, size=%u for len=%u",
x_offset, md->x_size, len * 8);
#endif
}
if (y_offset + md->y_size <= len * 8) {
y_move = read_axis_value(data, len, y_offset, md->y_size);
} else {
#ifdef DEBUG
ESP_LOGW(COMMIT_TAG, "process_mouse_input: Invalid Y offset=%u, size=%u for len=%u",
y_offset, md->y_size, len * 8);
#endif
}
if (md->wheel_size > 0 && wheel_offset + md->wheel_size <= len * 8) {
wheel_move = (int8_t)read_axis_value(data, len, wheel_offset, md->wheel_size);
} else if (md->wheel_size > 0) {
#ifdef DEBUG
ESP_LOGW(COMMIT_TAG, "process_mouse_input: Invalid Wheel offset=%u, size=%u for len=%u",
wheel_offset, md->wheel_size, len * 8);
#endif
}

#ifdef DEBUG
ESP_LOGD(COMMIT_TAG, "process_mouse_input: x_move=%d, y_move=%d, wheel_move=%d",
x_move, y_move, wheel_move);
#endif

atomic_store(&pending_x_move_phys, x_move);
atomic_store(&pending_y_move_phys, y_move);
atomic_store(&pending_wheel_move_phys, wheel_move);
atomic_store(&is_injection_move, false);

#ifdef DEBUG
for (size_t btn = 0; btn < MAX_BUTTONS; btn++) {
ESP_LOGD(COMMIT_TAG, "Button %u: actual_state=%u, cached_state=%u",
(unsigned)btn + 1,
(unsigned)md->actual_button_states[btn],
(unsigned)md->cached_button_states[btn]);
}
#endif
}

void handle_endpoint_transfer_mouse(const struct usb_hiddev_request *req, EndpointDescriptor *ep) {
    size_t expected_len = ep->has_report_id ? ep->mouse_report_data->mouse_urb_report_size + 1 : ep->mouse_report_data->mouse_urb_report_size;
    if (req->len != expected_len) {
#ifdef DEBUG
        ESP_LOGW(COMMIT_TAG, "handle_endpoint_transfer_mouse: Invalid report length for ep 0x%02X: got %u, expected %u",
                 req->ep_addr, req->len, expected_len);
#endif
        return;
    }

    portENTER_CRITICAL(&mouse_mux);
    memcpy(ep->hid_staging_frame, req->data, req->len);
    ep->hid_staging_frame_length = req->len;
    portEXIT_CRITICAL(&mouse_mux);
    atomic_store(&ep->hid_staging_pending, true);
    atomic_store(&commit_pending, true);
    atomic_store_explicit(&mouse_endpoint_atomic, ep, memory_order_relaxed);
    atomic_store(&is_injection_move, false);
    process_mouse_input(ep, req->data, req->len);

    notify_commit_task();
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "handle_endpoint_transfer_mouse: Processed transfer for ep 0x%02X, len=%u, has_report_id=%d, report_id=%d",
             req->ep_addr, req->len, ep->has_report_id, ep->report_id);
#endif
}

static size_t extract_button_mask(const uint8_t *buffer, size_t buffer_length, MouseReportData *mouse_data)
{
    size_t mask = 0;
    size_t shift = mouse_data->mouse_report_id ? 8 : 0;

#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "extract_button_mask: mouse_report_id=%d, shift=%u, buffer_length=%u",
             mouse_data->mouse_report_id, shift, buffer_length);
#endif

    for (size_t btn = 0; btn < MAX_BUTTONS; btn++) {
        size_t bit_off = mouse_data->button_offsets[btn] + shift;
        if (bit_off < buffer_length * 8) {
            uint8_t byte_pos = bit_off / 8;
            uint8_t bit_pos = bit_off % 8;
            if (buffer[byte_pos] & (1 << bit_pos)) {
                mask |= (1 << btn);
#ifdef DEBUG
                ESP_LOGD(COMMIT_TAG, "extract_button_mask: Button %u at bit_off=%u set, mask=0x%04X",
                         btn + 1, bit_off, mask);
#endif
            }
        }
    }
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "extract_button_mask: Final mask=0x%04X", mask);
#endif
    return mask;
}

int16_t read_axis_value(const uint8_t *buffer, size_t length, size_t offset, size_t size)
{
    if (offset + size > length * 8) {
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "read_axis_value: offset=%u + size=%u > length*8=%u, returning 0", offset, size, length * 8);
#endif
        return 0;
    }
    size_t value = 0;
    size_t bits_read = 0;
    size_t byte_index = offset / 8;
    size_t bit_in_byte = offset % 8;

    while (bits_read < size) {
        size_t bits_left_in_byte = 8 - bit_in_byte;
        size_t bits_to_read = size - bits_read;
        if (bits_to_read > bits_left_in_byte) {
            bits_to_read = bits_left_in_byte;
        }
        size_t mask = (1U << bits_to_read) - 1;
        size_t byte_value = buffer[byte_index];
        size_t extracted = (byte_value >> bit_in_byte) & mask;
        value |= (extracted << bits_read);
        bits_read += bits_to_read;
        byte_index++;
        bit_in_byte = 0;
    }
    // Sign-extend if the axis is signed and size < 16
    if (size < 16 && (value & (1U << (size - 1)))) {
        value |= ~((1U << size) - 1);
    }
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "read_axis_value: offset=%u, size=%u, value=%d", offset, size, (int16_t)value);
#endif
    return (int16_t)value;
}


#define PERMISSIVE_COMMIT_DEBUG

bool should_commit_frame(EndpointDescriptor *ep_desc, const uint8_t *current_frame, size_t current_len, MouseReportData *mouse_data)
{
#ifdef PERMISSIVE_COMMIT_DEBUG
    // Permissive mode: Commit if button mask changes or any byte is non-zero
    size_t current_mask = extract_button_mask(current_frame, current_len, mouse_data);
    size_t last_mask = extract_button_mask(ep_desc->last_committed_frame, ep_desc->last_committed_frame_length, mouse_data);
    if (current_mask != last_mask) {
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "Permissive mode: Button mask differs, committing");
#endif
        return true;
    }
    for (size_t i = 0; i < current_len; i++) {
        if (current_frame[i] != 0) {
#ifdef DEBUG
            ESP_LOGD(COMMIT_TAG, "Permissive mode: Non-zero byte at %u, committing", i);
#endif
            return true;
        }
    }
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "Permissive mode: No changes, skipping");
#endif
    return false;
#else
    // Targeted mode: Original logic checking specific axes and buttons
    if (!ep_desc || !mouse_data || current_len > MAX_DESCRIPTOR_SIZE || current_len != ep_desc->last_committed_frame_length) {
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "should_commit_frame: Invalid state - ep_desc=%p, mouse_data=%p, current_len=%u, last_len=%u, returning true",
                 ep_desc, mouse_data, current_len, ep_desc ? ep_desc->last_committed_frame_length : 0);
#endif
        return true;
    }
    bool is_empty = true;
    for (size_t i = 0; i < current_len; i++) {
        if (current_frame[i] != 0) {
            is_empty = false;
            break;
        }
    }
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "should_commit_frame: is_empty=%d, last_frame_was_empty=%d", is_empty, ep_desc->last_frame_was_empty);
#endif
    if (is_empty && !ep_desc->last_frame_was_empty) {
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "should_commit_frame: Empty frame after non-empty, returning true");
#endif
        return true;
    }
    if (is_empty && ep_desc->last_frame_was_empty) {
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "should_commit_frame: Duplicate empty frame, returning false");
#endif
        return false;
    }
    size_t current_mask = extract_button_mask(current_frame, current_len, mouse_data);
    size_t last_mask = extract_button_mask(ep_desc->last_committed_frame, ep_desc->last_committed_frame_length, mouse_data);
    if (current_mask != last_mask) {
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "should_commit_frame: Button mask differs: current=0x%04X, last=0x%04X, returning true", current_mask, last_mask);
#endif
        return true;
    }
    bool axis_all_zeros = true;
    size_t offset_shift = ep_desc->has_report_id ? 8 : 0;
    struct {
        size_t offset;
        size_t size;
        const char *name;
    } axes[] = {
        { mouse_data->x_offset + offset_shift, mouse_data->x_size, "X" },
        { mouse_data->y_offset + offset_shift, mouse_data->y_size, "Y" },
        { mouse_data->wheel_offset + offset_shift, mouse_data->wheel_size, "Wheel" },
        { mouse_data->pan_offset + offset_shift, mouse_data->pan_size, "Pan" },
        { mouse_data->tilt_offset + offset_shift, mouse_data->tilt_size, "Tilt" }
    };
    for (int i = 0; i < sizeof(axes) / sizeof(axes[0]); i++) {
        if (axes[i].size == 0 || axes[i].offset + axes[i].size > current_len * 8) {
#ifdef DEBUG
            ESP_LOGD(COMMIT_TAG, "should_commit_frame: Skipping %s: offset=%u, size=%u (out of bounds)", axes[i].name, axes[i].offset, axes[i].size);
#endif
            continue;
        }
        int16_t value = read_axis_value(current_frame, current_len, axes[i].offset, axes[i].size);
        if (value != 0) {
            axis_all_zeros = false;
#ifdef DEBUG
            ESP_LOGD(COMMIT_TAG, "should_commit_frame: %s non-zero: value=%d at offset=%u, size=%u", axes[i].name, value, axes[i].offset, axes[i].size);
#endif
            break;
        }
    }
    if (!axis_all_zeros) {
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "should_commit_frame: Button mask same (0x%04X), axis data not all zeros, returning true", current_mask);
#endif
        return true;
    }
#ifdef DEBUG
    ESP_LOGD(COMMIT_TAG, "should_commit_frame: Duplicate frame detected: mask=0x%04X, axis data all zeros, returning false", current_mask);
#endif
    return false;
#endif
}

void commit_frame_changes(uint8_t busid,
    uint8_t ep_address,
    EndpointDescriptor *ep_desc,
    const uint8_t *input_data,
    size_t input_length)
{
uint8_t final_buffer[MAX_DESCRIPTOR_SIZE] = {0};
uint8_t active_index = ep_desc->active_frame_index;
uint8_t inactive_index = 1 - active_index;
const uint8_t *base_frame;
size_t base_length;
MouseReportData *mouse_data = ep_desc->mouse_report_data;
size_t report_size = mouse_data ? mouse_data->mouse_urb_report_size : 8;

if (!ep_desc || !mouse_data) {
#ifdef DEBUG
ESP_LOGW(COMMIT_TAG, "commit_frame_changes: Invalid ep_desc=%p or mouse_data=%p",
ep_desc, mouse_data);
#endif
return;
}

size_t expected_len = ep_desc->has_report_id ? report_size + 1 : report_size;
if (input_length > 0 && input_length != expected_len) {
#ifdef DEBUG
ESP_LOGW(COMMIT_TAG, "commit_frame_changes: Invalid input length: got %u, expected %u",
input_length, expected_len);
#endif
return;
}

#ifdef DEBUG
ESP_LOGD(COMMIT_TAG, "commit_frame_changes: ep_address=0x%02X, input_length=%u, has_report_id=%d, report_id=%d",
ep_address, input_length, ep_desc->has_report_id, ep_desc->report_id);
#endif

if (ep_desc->has_report_id && input_length > 0 && input_data && input_data[0] != ep_desc->report_id) {
#ifdef DEBUG
ESP_LOGW(COMMIT_TAG, "commit_frame_changes: Mismatched report ID: expected %d, got %d",
ep_desc->report_id, input_data[0]);
#endif
return;
}

if (atomic_load(&ep_desc->hid_staging_pending) && input_data && input_length > 0) {
base_frame = input_data;
base_length = input_length;
atomic_store(&ep_desc->hid_staging_pending, false);
#ifdef DEBUG
ESP_LOGD(COMMIT_TAG, "commit_frame_changes: Using hid_staging_frame, len=%u", input_length);
#endif
} else {
base_frame = ep_desc->last_committed_frame;
base_length = ep_desc->last_committed_frame_length;
if (base_length == 0) {
base_length = expected_len;
}
#ifdef DEBUG
ESP_LOGD(COMMIT_TAG, "commit_frame_changes: Using last_committed_frame, len=%u", base_length);
#endif
}

size_t length_to_copy = base_length <= MAX_DESCRIPTOR_SIZE ? base_length : MAX_DESCRIPTOR_SIZE;
if (length_to_copy != expected_len) {
#ifdef DEBUG
ESP_LOGW(COMMIT_TAG, "commit_frame_changes: Adjusted length_to_copy=%u to expected=%u",
length_to_copy, expected_len);
#endif
length_to_copy = expected_len;
}

if (ep_desc->has_report_id && length_to_copy > 0) {
final_buffer[0] = ep_desc->report_id;
if (base_frame && length_to_copy > 1) {
memcpy(final_buffer + 1, base_frame + 1, length_to_copy - 1);
}
#ifdef DEBUG
ESP_LOGD(COMMIT_TAG, "commit_frame_changes: Set final_buffer[0]=%d (report_id)", ep_desc->report_id);
#endif
} else {
if (base_frame) {
memcpy(final_buffer, base_frame, length_to_copy);
}
}

if (!atomic_load(&ep_desc->hid_staging_pending)) {
size_t shift = ep_desc->has_report_id ? 8 : 0;
if (mouse_data->x_size > 0) {
zero_axis_in_buffer(final_buffer, length_to_copy, mouse_data->x_offset + shift, mouse_data->x_size);
#ifdef DEBUG
ESP_LOGD(COMMIT_TAG, "commit_frame_changes: Zeroed X axis, offset=%u, size=%u",
mouse_data->x_offset + shift, mouse_data->x_size);
#endif
}
if (mouse_data->y_size > 0) {
zero_axis_in_buffer(final_buffer, length_to_copy, mouse_data->y_offset + shift, mouse_data->y_size);
#ifdef DEBUG
ESP_LOGD(COMMIT_TAG, "commit_frame_changes: Zeroed Y axis, offset=%u, size=%u",
mouse_data->y_offset + shift, mouse_data->y_size);
#endif
}
if (mouse_data->wheel_size > 0) {
zero_axis_in_buffer(final_buffer, length_to_copy, mouse_data->wheel_offset + shift, mouse_data->wheel_size);
#ifdef DEBUG
ESP_LOGD(COMMIT_TAG, "commit_frame_changes: Zeroed Wheel axis, offset=%u, size=%u",
mouse_data->wheel_offset + shift, mouse_data->wheel_size);
#endif
}
}

bool modified = apply_locks_and_changes(ep_desc, final_buffer, length_to_copy);
if (!modified && !should_commit_frame(ep_desc, final_buffer, length_to_copy, mouse_data)) {
    #ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "commit_frame_changes: Skipping frame commit (no changes, no meaningful movement)");
    #endif
        atomic_store(&commit_pending, false);
        return;
    }

size_t current_button_mask = extract_button_mask(final_buffer, length_to_copy, mouse_data);
portENTER_CRITICAL(&frame_mux);
memcpy(ep_desc->cached_frames[inactive_index], final_buffer, length_to_copy);
ep_desc->cached_frame_lengths[inactive_index] = length_to_copy;
ep_desc->last_frame_was_empty = (memcmp(final_buffer, "\0\0\0\0\0\0\0\0", length_to_copy) == 0);
memcpy(ep_desc->last_committed_frame, final_buffer, length_to_copy);
ep_desc->last_committed_frame_length = length_to_copy;
mouse_data->cached_button_mask = current_button_mask;
portEXIT_CRITICAL(&frame_mux);
swap_buffers(ep_desc);

struct usb_hiddev_request updated_req = {
    .ep_addr = ep_address,
    .len = length_to_copy
};

memcpy(updated_req.data, final_buffer, length_to_copy);


//printf("Raw HID bytes: ");
//for (size_t i = 0; i < length_to_copy; i++) {
//    printf("%02X ", updated_req.data[i]);
//}
//printf("\n");


usb_hiddev_write(&updated_req);
#ifdef DEBUG
ESP_LOGD(COMMIT_TAG, "commit_frame_changes: Wrote HID request, ep=0x%02X, len=%u, report_id=%d",
         ep_address, length_to_copy, ep_desc->has_report_id ? final_buffer[0] : 0);
#endif


// Clear commit_pending to prevent re-processing
atomic_store(&commit_pending, false);
}

bool apply_locks_and_changes(EndpointDescriptor *ep_desc,
    uint8_t           *buffer,
    size_t             buffer_length)
{
    /* ────────── Sanity checks ────────── */
    if (!ep_desc || !ep_desc->is_mouse || !ep_desc->mouse_report_data)
        return false;

    MouseReportData *md = ep_desc->mouse_report_data;
    size_t expected_len = ep_desc->has_report_id
        ? md->mouse_urb_report_size + 1
        : md->mouse_urb_report_size;
    if (buffer_length != expected_len)
        return false;

    const size_t shift = ep_desc->has_report_id ? 8 : 0;

    bool    modified     = false;
    int16_t x_move       = 0;
    int16_t y_move       = 0;
    int8_t  w_move       = 0;
    bool    is_injection = false;

    if (ep_desc->has_report_id && buffer_length)
        buffer[0] = ep_desc->report_id;

    /* ────────── BUTTONS (unchanged) ────────── */
    portENTER_CRITICAL(&mouse_mux);
    for (size_t btn = 0; btn < MAX_BUTTONS; ++btn) {
        size_t bit_off = md->button_offsets[btn] + shift;
        if (bit_off >= buffer_length * 8) continue;

        bool locked   = md->button_locks        [btn];
        bool want     = md->button_states       [btn];
        bool actual   = md->actual_button_states[btn];
        bool last_bit = (bit_off < ep_desc->last_committed_frame_length * 8)
            ? ((ep_desc->last_committed_frame[bit_off / 8] >>
                (bit_off % 8)) & 1)
            : 0;

        bool desired = want   ? 1
                     : locked ? 0
                     :          actual;

        if (desired != last_bit) {
            update_bit_in_buffer(buffer, buffer_length, bit_off, desired);
            modified = true;
        }
    }
    portEXIT_CRITICAL(&mouse_mux);

    /* ────────── AXES ────────── */

    /* curved-move queue ? */
    uint16_t pos = atomic_load(&smooth_pos);
    uint16_t len = atomic_load(&smooth_len);

    if (pos < len) {
        /* pull next segment — truncate from int32_t down to int16_t */
        x_move       = (int16_t)smooth_dx[pos];
        y_move       = (int16_t)smooth_dy[pos];
        is_injection = true;

        /* advance pointer */
        uint16_t new_pos = atomic_fetch_add(&smooth_pos, 1) + 1;

       // printf("bezier segment %u/%u\n", pos + 1, len);

#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "apply_locks_and_changes: Processing segment %u/%u, x_move=%d, y_move=%d",
                 pos + 1, len, x_move, y_move);
#endif

        if (new_pos >= len) {
            /* last segment just consumed → mark curve finished */
            atomic_store(&smooth_len, 0);
            atomic_store(&smooth_pos, 0);
#ifdef DEBUG
            ESP_LOGD(COMMIT_TAG, "apply_locks_and_changes: Finished smooth move, resetting smooth_len and smooth_pos");
#endif
        }
    } else {
        /* fall back to the legacy queues */
        is_injection = atomic_exchange(&is_injection_move, false);

        x_move = is_injection ? atomic_exchange(&pending_x_move_inj, 0)
                             : atomic_exchange(&pending_x_move_phys, 0);
        y_move = is_injection ? atomic_exchange(&pending_y_move_inj, 0)
                             : atomic_exchange(&pending_y_move_phys, 0);
        w_move = is_injection ? (int8_t)atomic_exchange(&pending_wheel_move_inj, 0)
                             : (int8_t)atomic_exchange(&pending_wheel_move_phys, 0);

#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "apply_locks_and_changes: Using legacy queues, x_move=%d, y_move=%d",
                 x_move, y_move);
#endif
    }

    /* axis locks */
    if (md->axis_lock_x && !is_injection) {
        x_move = 0;
        zero_axis_in_buffer(buffer, buffer_length,
                            md->x_offset + shift, md->x_size);
    }
    if (md->axis_lock_y && !is_injection) {
        y_move = 0;
        zero_axis_in_buffer(buffer, buffer_length,
                            md->y_offset + shift, md->y_size);
    }
    if (!is_injection && md->wheel_size)
        zero_axis_in_buffer(buffer, buffer_length,
                            md->wheel_offset + shift, md->wheel_size);

    /* write axes */
    if (x_move && md->x_size &&
        md->x_offset + shift + md->x_size <= buffer_length * 8) {
        write_axis_value(buffer, buffer_length,
                         md->x_offset + shift, md->x_size, x_move);
        modified = true;
    }
    if (y_move && md->y_size &&
        md->y_offset + shift + md->y_size <= buffer_length * 8) {
        write_axis_value(buffer, buffer_length,
                         md->y_offset + shift, md->y_size, y_move);
        modified = true;
    }
    if (w_move && md->wheel_size &&
        md->wheel_offset + shift + md->wheel_size <= buffer_length * 8) {
        write_axis_value(buffer, buffer_length,
                         md->wheel_offset + shift, md->wheel_size, w_move);
        modified = true;
    }

    /* clear physical queues when they were just consumed */
    if (!is_injection) {
        atomic_store(&pending_x_move_phys,     0);
        atomic_store(&pending_y_move_phys,     0);
        atomic_store(&pending_wheel_move_phys, 0);
    }

    /* Manage commit_pending */
    if (atomic_load(&smooth_pos) >= atomic_load(&smooth_len) &&
        atomic_load(&pending_x_move_inj) == 0 &&
        atomic_load(&pending_y_move_inj) == 0 &&
        atomic_load(&pending_wheel_move_inj) == 0 &&
        atomic_load(&pending_x_move_phys) == 0 &&
        atomic_load(&pending_y_move_phys) == 0 &&
        atomic_load(&pending_wheel_move_phys) == 0) {
        atomic_store(&commit_pending, false);
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "apply_locks_and_changes: All moves processed, resetting commit_pending");
#endif
    } else {
        atomic_store(&commit_pending, true);
#ifdef DEBUG
        ESP_LOGD(COMMIT_TAG, "apply_locks_and_changes: Work remains (smooth_pos=%u, smooth_len=%u)",
                 atomic_load(&smooth_pos), atomic_load(&smooth_len));
#endif
    }

    return modified;
}



static void bezier_timer_cb(TimerHandle_t xTimer)
{
    // If there’s no endpoint, just bail out
    EndpointDescriptor *ep_desc = atomic_load(&mouse_endpoint_atomic);
    if (!ep_desc || !ep_desc->mouse_report_data) {
        return;
    }

    // Flag that work is pending, and notify the commit task.
    // mouse_commit() will run exactly one segment (via commit_frame_changes),
    // then the timer will re-arm itself below if more remain.
    atomic_store(&commit_pending, true);
    notify_commit_task();

    // If there are still Bézier segments left, schedule the next tick.
    if (atomic_load(&smooth_pos) < atomic_load(&smooth_len)) {
        xTimerStart(bezier_timer, 0);
    }

}



#define JITTER_MAGNITUDE       5   
#define ANGLE_VARIATION_DEG    3   
#define AXIS_LOCK_DROP_PERCENT 5   
#define OVERSHOOT_CHANCE       10  
#define OVERSHOOT_PERCENT      7   

static void enqueue_bezier_move(EndpointDescriptor *ep,
    int32_t  dx,  int32_t  dy,
    uint16_t segments,
    bool     use_ctrl,
    int32_t  cx,  int32_t  cy)
{
    if (!ep || !ep->mouse_report_data) return;
    if (segments == 0 || segments > SMOOTH_MAX_SEGMENTS) return;

    // cap segments so we never emit more ticks than pixels
    int32_t adx = abs(dx), ady = abs(dy);
    uint16_t maxd = adx > ady ? adx : ady;
    if (maxd > 0 && segments > maxd) segments = maxd;

    // pick randomized “max” parameters
    uint32_t jitter_mag     = esp_random() % (JITTER_MAGNITUDE + 1);
    uint32_t angle_var_deg  = esp_random() % (ANGLE_VARIATION_DEG + 1);
    uint32_t axis_drop_pct  = esp_random() % (AXIS_LOCK_DROP_PERCENT + 1);
    uint32_t os_chance_pct  = esp_random() % (OVERSHOOT_CHANCE + 1);
    uint32_t os_amount_pct  = esp_random() % (OVERSHOOT_PERCENT + 1);

    // control point: explicit or random 25–75%
    if (!use_ctrl) {
        uint32_t r1 = esp_random(), r2 = esp_random();
        cx = dx * (25 + (r1 % 51)) / 100;
        cy = dy * (25 + (r2 % 51)) / 100;
    }

    // small random rotation of entire path
    double angle = ((double)(esp_random() % (2*angle_var_deg+1)) - angle_var_deg)
                   * (M_PI/180.0);
    double cos_a = cos(angle), sin_a = sin(angle);
    double rdx   = dx * cos_a - dy * sin_a;
    double rdy   = dx * sin_a + dy * cos_a;
    double rcx   = cx * cos_a - cy * sin_a;
    double rcy   = cx * sin_a + cy * cos_a;

    // optionally overshoot by pushing control point beyond end
    if ((esp_random() % 100) < os_chance_pct) {
        double overs = 1.0 + ((double)os_amount_pct / 100.0);
        rcx *= overs;
        rcy *= overs;
    }

    // build the per-tick delta table
    double px_prev = 0.0, py_prev = 0.0;
    double resid_x = 0.0, resid_y = 0.0;

    for (uint16_t i = 0; i < segments; ++i) {
        // ease-in/ease-out interpolation
        double t   = (double)(i + 1) / segments;
        double t_e = t*t*(3.0 - 2.0*t);
        double it  = 1.0 - t_e;

        // quadratic Bézier at eased t_e
        double px = it*it*0.0 + 2.0*it*t_e*rcx + t_e*t_e*rdx;
        double py = it*it*0.0 + 2.0*it*t_e*rcy + t_e*t_e*rdy;

        double dx_f = (px - px_prev) + resid_x;
        double dy_f = (py - py_prev) + resid_y;

        // random jitter on interior ticks
        if (i < segments - 1) {
            int8_t jx = (esp_random() % (2*jitter_mag + 1)) - jitter_mag;
            int8_t jy = (esp_random() % (2*jitter_mag + 1)) - jitter_mag;
            dx_f += jx;
            dy_f += jy;
        }

        int32_t xi = (int32_t)lround(dx_f);
        int32_t yi = (int32_t)lround(dy_f);

        // axis-lock artifact: drop X or Y some ticks
        if ((esp_random() % 100) < axis_drop_pct) {
            if (esp_random() & 1) xi = 0;
            else                yi = 0;
        }

        smooth_dx[i] = xi;
        smooth_dy[i] = yi;
        resid_x = dx_f - xi;
        resid_y = dy_f - yi;
        px_prev = px;
        py_prev = py;
    }

    // error-diffusion pass to guarantee Σdx = dx and Σdy = dy
    int64_t sumx = 0, sumy = 0;
    for (uint16_t i = 0; i < segments; ++i) {
        sumx += smooth_dx[i];
        sumy += smooth_dy[i];
    }
    int32_t errx = dx - (int32_t)sumx;
    int32_t erry = dy - (int32_t)sumy;
    for (int32_t j = 0; j < abs(errx) && j < segments; ++j)
        smooth_dx[segments-1-j] += (errx > 0 ? +1 : -1);
    for (int32_t j = 0; j < abs(erry) && j < segments; ++j)
        smooth_dy[segments-1-j] += (erry > 0 ? +1 : -1);

    // kick off the commit task
    atomic_store(&smooth_pos, 0);
    atomic_store(&smooth_len, segments);
    atomic_store(&commit_pending, true);
    notify_commit_task();
    // kick off first segment on next 1 ms tick
    xTimerStart(bezier_timer, 0);
}







// -----------------------------------------------------------------------------
//  Public API – thin wrappers matching the prototypes in Commands_KM.h
// -----------------------------------------------------------------------------

/**
*  Smooth mouse move – random control‑point (human‑like).
*/
void write_pending_smooth_move(EndpointDescriptor *ep,
   int32_t dx, int32_t dy,
   uint16_t segments)
{
enqueue_bezier_move(ep, dx, dy, segments, /*use_ctrl=*/false, 0, 0);
}





void attempt_commit(bool isISR, uint8_t busid, uint8_t ep_address,
    EndpointDescriptor *ep_desc,
    const uint8_t *data, size_t data_len)
{
if (data && data_len > 0) {
portENTER_CRITICAL(&mouse_mux);
memcpy(ep_desc->hid_staging_frame, data, data_len);
ep_desc->hid_staging_frame_length = data_len;
portEXIT_CRITICAL(&mouse_mux);
atomic_store(&ep_desc->hid_staging_pending, true);
atomic_store(&commit_pending, true);
atomic_store_explicit(&mouse_endpoint_atomic, ep_desc, memory_order_relaxed);
notify_commit_task();
}
}
