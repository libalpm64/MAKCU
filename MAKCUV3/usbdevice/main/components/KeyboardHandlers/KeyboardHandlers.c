#include "KeyboardHandlers.h"
#include "Keyboard_Commit.h"
#include <string.h>
#include <esp_random.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

//#define DEBUG
#define KEYBOARD_TAG "KeyboardHandler"

uint16_t get_key_code(char key)
{
    switch (key) {
        case 'a': case 'A': return 0x04;
        case 'b': case 'B': return 0x05;
        case 'c': case 'C': return 0x06;
        case 'd': case 'D': return 0x07;
        case 'e': case 'E': return 0x08;
        case 'f': case 'F': return 0x09;
        case 'g': case 'G': return 0x0A;
        case 'h': case 'H': return 0x0B;
        case 'i': case 'I': return 0x0C;
        case 'j': case 'J': return 0x0D;
        case 'k': case 'K': return 0x0E;
        case 'l': case 'L': return 0x0F;
        case 'm': case 'M': return 0x10;
        case 'n': case 'N': return 0x11;
        case 'o': case 'O': return 0x12;
        case 'p': case 'P': return 0x13;
        case 'q': case 'Q': return 0x14;
        case 'r': case 'R': return 0x15;
        case 's': case 'S': return 0x16;
        case 't': case 'T': return 0x17;
        case 'u': case 'U': return 0x18;
        case 'v': case 'V': return 0x19;
        case 'w': case 'W': return 0x1A;
        case 'x': case 'X': return 0x1B;
        case 'y': case 'Y': return 0x1C;
        case 'z': case 'Z': return 0x1D;
        default: return 0;
    }
}

void handle_key_down(EndpointDescriptor *ep, uint16_t key_value)
{
    if (!ep || !ep->keyboard_report_data) return;
    KeyboardReportData *kbd = ep->keyboard_report_data;
    for (size_t i = 0; i < kbd->keycode_count && i < 6; i++) {
        if (kbd->keycode_offsets[i] == 0) continue;
        uint8_t current = extract_bits(ep->last_committed_frame, kbd->keycode_offsets[i],
                                      kbd->keycode_sizes[i], ep->last_committed_frame_length);
        if (current == 0) {
            set_bits_in_buffer(ep->last_committed_frame, kbd->keycode_offsets[i],
                               kbd->keycode_sizes[i], key_value, ep->last_committed_frame_length * 8);
            break;
        }
    }
    atomic_store(&keyboard_commit_pending, true);
    if (keyboard_commit_task_handle) {
        xTaskNotifyGive(keyboard_commit_task_handle);
        __asm__ volatile("" ::: "memory");
    }
#ifdef DEBUG
    ESP_LOGD(KEYBOARD_TAG, "handle_key_down: key_value=0x%04X", key_value);
#endif
}

void handle_key_up(EndpointDescriptor *ep, uint16_t key_value)
{
    if (!ep || !ep->keyboard_report_data) return;
    KeyboardReportData *kbd = ep->keyboard_report_data;
    for (size_t i = 0; i < kbd->keycode_count && i < 6; i++) {
        if (kbd->keycode_offsets[i] == 0) continue;
        uint8_t current = extract_bits(ep->last_committed_frame, kbd->keycode_offsets[i],
                                      kbd->keycode_sizes[i], ep->last_committed_frame_length);
        if (current == key_value) {
            set_bits_in_buffer(ep->last_committed_frame, kbd->keycode_offsets[i],
                               kbd->keycode_sizes[i], 0, ep->last_committed_frame_length * 8);
        }
    }
    atomic_store(&keyboard_commit_pending, true);
    if (keyboard_commit_task_handle) {
        xTaskNotifyGive(keyboard_commit_task_handle);
        __asm__ volatile("" ::: "memory");
    }
#ifdef DEBUG
    ESP_LOGD(KEYBOARD_TAG, "handle_key_up: key_value=0x%04X", key_value);
#endif
}

void handle_key_press(EndpointDescriptor *ep, uint16_t key_value, int32_t press_time, int32_t random_range)
{
    handle_key_down(ep, key_value);
    if (press_time > 0) {
        vTaskDelay(pdMS_TO_TICKS(press_time));
    } else if (random_range > 0) {
        uint32_t delay = esp_random() % random_range;
        vTaskDelay(pdMS_TO_TICKS(delay));
    }
    handle_key_up(ep, key_value);
    #ifdef DEBUG
    ESP_LOGD(KEYBOARD_TAG, "handle_key_press: key_value=0x%04X, press_time=%" PRId32 ", random_range=%" PRId32,
             key_value, press_time, random_range);
#endif
}

void handle_key_string(EndpointDescriptor *ep, const char *str, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        uint16_t key_code = get_key_code(str[i]);
        if (key_code != 0) {
            handle_key_press(ep, key_code, 50, 0);
        }
    }
#ifdef DEBUG
    ESP_LOGD(KEYBOARD_TAG, "handle_key_string: str=%.*s, len=%zu", (int)len, str, len);
#endif
}

uint8_t handle_key_isdown(EndpointDescriptor *ep, uint16_t key_value)
{
    if (!ep || !ep->keyboard_report_data || key_value >= 256) return 0;
    KeyboardReportData *kbd = ep->keyboard_report_data;
    bool software = false;
    for (size_t i = 0; i < kbd->keycode_count && i < 6; i++) {
        if (kbd->keycode_offsets[i] == 0) continue;
        uint8_t current = extract_bits(ep->last_committed_frame, kbd->keycode_offsets[i],
                                      kbd->keycode_sizes[i], ep->last_committed_frame_length);
        if (current == key_value) {
            software = true;
            break;
        }
    }
    bool physical = (ep->physical_keys[key_value] == 1);
    uint8_t state = 0;
    if (physical) state |= 1;
    if (software) state |= 2;
#ifdef DEBUG
    ESP_LOGD(KEYBOARD_TAG, "handle_key_isdown: key_value=0x%04X, state=%d", key_value, state);
#endif
    return state;
}

void handle_key_multidown(EndpointDescriptor *ep, uint16_t *key_values, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        handle_key_down(ep, key_values[i]);
    }
#ifdef DEBUG
    ESP_LOGD(KEYBOARD_TAG, "handle_key_multidown: count=%zu", count);
#endif
}

void handle_key_multiup(EndpointDescriptor *ep, uint16_t *key_values, size_t count)
{
    for (size_t i = 0; i < count; i++) {
        handle_key_up(ep, key_values[i]);
    }
#ifdef DEBUG
    ESP_LOGD(KEYBOARD_TAG, "handle_key_multiup: count=%zu", count);
#endif
}

void handle_key_multipress(EndpointDescriptor *ep, uint16_t *key_values, size_t count,
                           int32_t press_time, int32_t random_range)
{
    handle_key_multidown(ep, key_values, count);
    if (press_time > 0) {
        vTaskDelay(pdMS_TO_TICKS(press_time));
    } else if (random_range > 0) {
        uint32_t delay = esp_random() % random_range;
        vTaskDelay(pdMS_TO_TICKS(delay));
    }
    handle_key_multiup(ep, key_values, count);
    #ifdef DEBUG
    ESP_LOGD(KEYBOARD_TAG, "handle_key_multipress: count=%zu, press_time=%" PRId32 ", random_range=%" PRId32,
             count, press_time, random_range);
#endif
}

void handle_key_mask(EndpointDescriptor *ep, uint16_t key_value, uint8_t mode)
{
    if (!ep || !ep->keyboard_report_data || key_value >= 256) return;
    KeyboardReportData *kbd = ep->keyboard_report_data;
    if (mode == 0) {
        kbd->masked_keys[key_value] = false;
    } else if (mode == 1) {
        kbd->masked_keys[key_value] = true;
    }
    // Mode 2 (capture) is not implemented yet
#ifdef DEBUG
    ESP_LOGD(KEYBOARD_TAG, "handle_key_mask: key_value=0x%04X, mode=%d", key_value, mode);
#endif
}

void handle_key_remap(EndpointDescriptor *ep, uint16_t source_key, uint16_t target_key)
{
    if (!ep || !ep->keyboard_report_data || source_key >= 256 || target_key >= 256) return;
    KeyboardReportData *kbd = ep->keyboard_report_data;
    kbd->remap_table[source_key] = (uint8_t)target_key;
#ifdef DEBUG
    ESP_LOGD(KEYBOARD_TAG, "handle_key_remap: source_key=0x%04X, target_key=0x%04X", source_key, target_key);
#endif
}