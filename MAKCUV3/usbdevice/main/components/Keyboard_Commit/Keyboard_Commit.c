#include "Keyboard_Commit.h"
#include "Commands_KM.h"
#include "usb_dev.h"
#include "uart_.h"
#include <string.h>
#include <stdatomic.h>
#include <esp_log.h>

//#define DEBUG
#define KEYBOARD_COMMIT_TAG "KeyboardCommit"

_Atomic(EndpointDescriptor *) keyboard_endpoint_atomic;
TaskHandle_t keyboard_commit_task_handle = NULL;
_Atomic bool keyboard_commit_pending = ATOMIC_VAR_INIT(false);
portMUX_TYPE keyboard_mux = portMUX_INITIALIZER_UNLOCKED;
extern EndpointDescriptor endpoint_descriptors[MAX_ENDPOINTS];
_Atomic bool keyboard_catch_enabled = ATOMIC_VAR_INIT(false);

static bool contains(const uint8_t *array, size_t size, uint8_t key) {
    for (size_t i = 0; i < size; i++) {
        if (array[i] == key) return true;
    }
    return false;
}

void commit_keyboard_frame_changes(uint8_t busid, uint8_t ep_address, EndpointDescriptor *ep_desc,
                                  const uint8_t *input_data, size_t input_length)
{
    uint8_t final_buffer[MAX_DESCRIPTOR_SIZE] = {0};
    uint8_t active_index = ep_desc->active_frame_index;
    uint8_t inactive_index = 1 - active_index;
    KeyboardReportData *kbd_data = ep_desc->keyboard_report_data;
    size_t report_size = kbd_data ? kbd_data->keyboard_urb_report_size : 8;

    if (!ep_desc || !kbd_data) {
#ifdef DEBUG
        ESP_LOGW(KEYBOARD_COMMIT_TAG, "commit_keyboard_frame_changes: Invalid ep_desc=%p or kbd_data=%p",
                 ep_desc, kbd_data);
#endif
        return;
    }

    size_t expected_len = ep_desc->has_report_id ? report_size + 1 : report_size;
    if (input_length > 0 && input_length != expected_len) {
#ifdef DEBUG
        ESP_LOGW(KEYBOARD_COMMIT_TAG, "commit_keyboard_frame_changes: Invalid input length: got %u, expected %u",
                 input_length, expected_len);
#endif
        return;
    }

    const uint8_t *base_frame;
    size_t base_length;
    if (atomic_load(&ep_desc->hid_staging_pending) && input_data && input_length > 0) {
        base_frame = input_data;
        base_length = input_length;
        atomic_store(&ep_desc->hid_staging_pending, false);
    } else {
        base_frame = ep_desc->last_committed_frame;
        base_length = ep_desc->last_committed_frame_length;
        if (base_length == 0) base_length = expected_len;
    }

    size_t length_to_copy = base_length <= MAX_DESCRIPTOR_SIZE ? base_length : MAX_DESCRIPTOR_SIZE;
    if (length_to_copy != expected_len) length_to_copy = expected_len;

    if (ep_desc->has_report_id && length_to_copy > 0) {
        final_buffer[0] = ep_desc->report_id;
        if (base_frame && length_to_copy > 1) {
            memcpy(final_buffer + 1, base_frame + 1, length_to_copy - 1);
        }
    } else {
        if (base_frame) {
            memcpy(final_buffer, base_frame, length_to_copy);
        }
    }

    // Apply mask and remap only to physical input
    if (base_frame == input_data) {
        KeyboardReportData *kbd = ep_desc->keyboard_report_data;
        for (size_t i = 0; i < kbd->keycode_count; i++) {
            if (kbd->keycode_offsets[i] == 0) continue;
            uint8_t key_code = extract_bits(final_buffer, kbd->keycode_offsets[i],
                                           kbd->keycode_sizes[i], length_to_copy);
            if (key_code != 0) {
                if (kbd->masked_keys[key_code]) {
                    set_bits_in_buffer(final_buffer, kbd->keycode_offsets[i],
                                      kbd->keycode_sizes[i], 0, length_to_copy * 8);
                } else {
                    uint8_t remapped = kbd->remap_table[key_code];
                    set_bits_in_buffer(final_buffer, kbd->keycode_offsets[i],
                                      kbd->keycode_sizes[i], remapped, length_to_copy * 8);
                }
            }
        }
    }

    portENTER_CRITICAL(&keyboard_mux);
    memcpy(ep_desc->cached_frames[inactive_index], final_buffer, length_to_copy);
    ep_desc->cached_frame_lengths[inactive_index] = length_to_copy;
    ep_desc->last_frame_was_empty = (memcmp(final_buffer, "\0\0\0\0\0\0\0\0", length_to_copy) == 0);
    memcpy(ep_desc->last_committed_frame, final_buffer, length_to_copy);
    ep_desc->last_committed_frame_length = length_to_copy;
    portEXIT_CRITICAL(&keyboard_mux);
    ep_desc->active_frame_index = inactive_index;

    struct usb_hiddev_request updated_req = {
        .ep_addr = ep_address,
        .len = length_to_copy
    };
    memcpy(updated_req.data, final_buffer, length_to_copy);
    usb_hiddev_write(&updated_req);
}

void keyboard_commit_task(void *param)
{
    EndpointDescriptor *kbd_ep = NULL;
    while (1) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        kbd_ep = (EndpointDescriptor *)atomic_load_explicit(&keyboard_endpoint_atomic, memory_order_relaxed);
        if (!kbd_ep || !kbd_ep->keyboard_report_data) continue;

        bool kbd_work = atomic_load(&keyboard_commit_pending) ||
                        atomic_load(&kbd_ep->hid_staging_pending);
        if (!kbd_work) continue;

        const uint8_t *base;
        size_t len;
        bool is_physical_report = false;
        portENTER_CRITICAL(&keyboard_mux);
        if (atomic_load(&kbd_ep->hid_staging_pending)) {
            base = kbd_ep->hid_staging_frame;
            len = kbd_ep->hid_staging_frame_length;
            atomic_store(&kbd_ep->hid_staging_pending, false);
            is_physical_report = true;
        } else {
            base = kbd_ep->last_committed_frame;
            len = kbd_ep->last_committed_frame_length;
        }
        portEXIT_CRITICAL(&keyboard_mux);

        if (is_physical_report && atomic_load(&keyboard_catch_enabled)) {
            KeyboardReportData *kbd = kbd_ep->keyboard_report_data;
            uint8_t current_keys[6];
            memcpy(current_keys, base + 2, 6); // Assuming boot protocol

            // Find pressed keys (in current but not in previous)
            for (int i = 0; i < 6; i++) {
                uint8_t key = current_keys[i];
                if (key == 0) continue;
                if (!contains(kbd->previous_keys, 6, key) && kbd->capture_keys[key] && !kbd->catch_key_states[key]) {
                    char msg[16];
                    int msg_len = snprintf(msg, sizeof(msg), "catch_kb(%d,1)", key);
                    if (msg_len > 0 && msg_len < (int)sizeof(msg)) {
#ifdef DEBUG
                        ESP_LOGD(KEYBOARD_COMMIT_TAG, "Key %d pressed, sending: %s", key, msg);
#endif
                        sendMessage0((uint8_t *)msg, msg_len, false);
                    }
                }
            }

            // Find released keys (in previous but not in current)
            for (int i = 0; i < 6; i++) {
                uint8_t prev_key = kbd->previous_keys[i];
                if (prev_key == 0) continue;
                if (!contains(current_keys, 6, prev_key) && kbd->capture_keys[prev_key] && !kbd->catch_key_states[prev_key]) {
                    char msg[16];
                    int msg_len = snprintf(msg, sizeof(msg), "catch_kb(%d,2)", prev_key);
                    if (msg_len > 0 && msg_len < (int)sizeof(msg)) {
#ifdef DEBUG
                        ESP_LOGD(KEYBOARD_COMMIT_TAG, "Key %d released, sending: %s", prev_key, msg);
#endif
                        sendMessage0((uint8_t *)msg, msg_len, false);
                    }
                }
            }

            // Update previous keys
            memcpy(kbd->previous_keys, current_keys, 6);
        }

        commit_keyboard_frame_changes(0, kbd_ep->in_endpoint, kbd_ep, base, len);
        atomic_store(&keyboard_commit_pending, false);
    }
}

void initialize_keyboard_commit_task(void)
{
    atomic_store_explicit(&keyboard_endpoint_atomic, NULL, memory_order_relaxed);
    BaseType_t result = xTaskCreate(
        keyboard_commit_task,
        "KeyboardCommitTask",
        4096,
        NULL,
        6,
        &keyboard_commit_task_handle);
    if (result != pdPASS) {
        ESP_LOGE(KEYBOARD_COMMIT_TAG, "Failed to create keyboard commit task, result=%d", result);
        keyboard_commit_task_handle = NULL;
    }
}

void handle_endpoint_keyboard(const struct usb_hiddev_request *req, EndpointDescriptor *ep) {
    if (!req || req->len == 0) {
#ifdef DEBUG
        ESP_LOGW("Keyboard_Commit", "Invalid request: req=%p, len=%u", req, req ? req->len : 0);
#endif
        return;
    }

    // Log raw report bytes, endpoint, and report ID (if present)
#ifdef DEBUG
    ESP_LOGI("Keyboard_Commit", "Received report for ep 0x%02X, len=%u", req->ep_addr, req->len);
    if (ep->has_report_id && req->len > 0) {
        ESP_LOGI("Keyboard_Commit", "Report ID: 0x%02X", req->data[0]);
    } else {
        ESP_LOGI("Keyboard_Commit", "No Report ID");
    }
    ESP_LOG_BUFFER_HEX("Keyboard_Commit", req->data, req->len);
#endif

    size_t expected_len = ep->has_report_id ? ep->keyboard_report_data->keyboard_urb_report_size + 1
                                           : ep->keyboard_report_data->keyboard_urb_report_size;
    if (req->len != expected_len) {
#ifdef DEBUG
        ESP_LOGW("Keyboard_Commit", "Invalid report length for ep 0x%02X: got %u, expected %u",
                 req->ep_addr, req->len, expected_len);
#endif
        return;
    }

    // Update physical_keys
    memset(ep->physical_keys, 0, sizeof(ep->physical_keys));
    KeyboardReportData *kbd = ep->keyboard_report_data;
    for (size_t i = 0; i < kbd->keycode_count; i++) {
        if (kbd->keycode_offsets[i] == 0) continue;
        uint8_t key_code = extract_bits(req->data, kbd->keycode_offsets[i], kbd->keycode_sizes[i], req->len);
        if (key_code != 0) {
            ep->physical_keys[key_code] = 1;
        }
    }

    portENTER_CRITICAL(&keyboard_mux);
    memcpy(ep->hid_staging_frame, req->data, req->len);
    ep->hid_staging_frame_length = req->len;
    atomic_store(&ep->hid_staging_pending, true);
    portEXIT_CRITICAL(&keyboard_mux);

    EndpointDescriptor *current_kbd_ep = (EndpointDescriptor *)atomic_load_explicit(&keyboard_endpoint_atomic, memory_order_relaxed);
    if (current_kbd_ep != ep) {
        atomic_store_explicit(&keyboard_endpoint_atomic, ep, memory_order_relaxed);
#ifdef DEBUG
        ESP_LOGI("Keyboard_Commit", "Updated keyboard_endpoint_atomic to ep 0x%02X", ep->in_endpoint);
#endif
    }

    atomic_store(&keyboard_commit_pending, true);
    if (keyboard_commit_task_handle) {
        xTaskNotifyGive(keyboard_commit_task_handle);
#ifdef DEBUG
        ESP_LOGI("Keyboard_Commit", "Notified keyboard commit task for ep 0x%02X, len=%u", req->ep_addr, req->len);
#endif
    }
}