#include "Commands_KM.h"
#include <stdio.h>
#include <string.h>
#include <stdatomic.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "KeyboardHandlers.h" // Added for keyboard handlers and get_key_code

//#define DEBUG
#define KM_TAG "KM_Command"

// Global flag to track if catch mode is enabled
bool catch_enabled = false;

const CommandAlias command_aliases[] = {
    { "left()", 6, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_LEFT }, KM_GET_BUTTON_STATUS },
    { "right()", 7, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_RIGHT }, KM_GET_BUTTON_STATUS },
    { "middle()", 8, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_MIDDLE }, KM_GET_BUTTON_STATUS },
    { "front()", 7, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_SIDE1 }, KM_GET_BUTTON_STATUS },
    { "ms1()", 5, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_SIDE1 }, KM_GET_BUTTON_STATUS },
    { "ms2()", 5, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_SIDE2 }, KM_GET_BUTTON_STATUS },
    { "lock_mx()", 9, COMMAND_TYPE_AXIS, { .axis_lock_enum = AXIS_LOCK_MX }, GET_AXIS_LOCK },
    { "lock_my()", 9, COMMAND_TYPE_AXIS, { .axis_lock_enum = AXIS_LOCK_MY }, GET_AXIS_LOCK },
    { "lock_mx(", 8, COMMAND_TYPE_AXIS, { .axis_lock_enum = AXIS_LOCK_MX }, SET_AXIS_LOCK },
    { "lock_my(", 8, COMMAND_TYPE_AXIS, { .axis_lock_enum = AXIS_LOCK_MY }, SET_AXIS_LOCK },
    { "lock_ml()", 9, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_LEFT }, GET_KM_LOCK },
    { "lock_mr()", 9, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_RIGHT }, GET_KM_LOCK },
    { "lock_mm()", 9, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_MIDDLE }, GET_KM_LOCK },
    { "lock_ms1()", 10, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_SIDE1 }, GET_KM_LOCK },
    { "lock_ms2()", 10, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_SIDE2 }, GET_KM_LOCK },
    { "lock_ml(", 8, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_LEFT }, SET_KM_LOCK },
    { "lock_mr(", 8, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_RIGHT }, SET_KM_LOCK },
    { "lock_mm(", 8, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_MIDDLE }, SET_KM_LOCK },
    { "lock_ms1(", 9, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_SIDE1 }, SET_KM_LOCK },
    { "lock_ms2(", 9, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_SIDE2 }, SET_KM_LOCK },
    { "catch_ml()", 10, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_LEFT }, GET_CATCH },
    { "catch_mr()", 10, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_RIGHT }, GET_CATCH },
    { "catch_mm()", 10, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_MIDDLE }, GET_CATCH },
    { "catch_ms1()", 11, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_SIDE1 }, GET_CATCH },
    { "catch_ms2()", 11, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_SIDE2 }, GET_CATCH },
    { "catch_ml(", 9, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_LEFT }, SET_CATCH },
    { "catch_mr(", 9, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_RIGHT }, SET_CATCH },
    { "catch_mm(", 9, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_MIDDLE }, SET_CATCH },
    { "catch_ms1(", 10, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_SIDE1 }, SET_CATCH },
    { "catch_ms2(", 10, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_SIDE2 }, SET_CATCH },
    { "move(", 5, COMMAND_TYPE_GLOBAL, { 0 }, KM_MOVE },
    { "wheel(", 6, COMMAND_TYPE_GLOBAL, { 0 }, KM_WHEEL },
    { "left(", 5, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_LEFT }, KM_DOWN },
    { "right(", 6, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_RIGHT }, KM_DOWN },
    { "middle(", 7, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_MIDDLE }, KM_DOWN },
    { "front(", 6, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_SIDE1 }, KM_DOWN },
    { "ms1(", 4, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_SIDE1 }, KM_DOWN },
    { "ms2(", 4, COMMAND_TYPE_BUTTON, { .button_enum = BUTTON_SIDE2 }, KM_DOWN },
    { "buttons()", 9, COMMAND_TYPE_BUTTON, { .button_enum = 0 }, KM_BUTTONS },
    { "buttons(", 8, COMMAND_TYPE_BUTTON, { .button_enum = 0 }, KM_BUTTONS },
    { "version", 7, COMMAND_TYPE_RESPONSE, { 0 }, KM_VERSION },
    // Keyboard

   // { "down(", 5, COMMAND_TYPE_KEYBOARD, { .key_value = 0 }, KM_KEY_DOWN },
   // { "up(", 3, COMMAND_TYPE_KEYBOARD, { .key_value = 0 }, KM_KEY_UP },
   // { "press(", 6, COMMAND_TYPE_KEYBOARD, { .key_value = 0 }, KM_KEY_PRESS },
   // { "string(", 7, COMMAND_TYPE_KEYBOARD, { .key_value = 0 }, KM_KEY_STRING },
   // { "isdown(", 7, COMMAND_TYPE_KEYBOARD, { .key_value = 0 }, KM_KEY_ISDOWN },
   // { "multidown(", 10, COMMAND_TYPE_KEYBOARD, { .key_value = 0 }, KM_KEY_MULTIDOWN },
   // { "multiup(", 8, COMMAND_TYPE_KEYBOARD, { .key_value = 0 }, KM_KEY_MULTIUP },
   // { "multipress(", 11, COMMAND_TYPE_KEYBOARD, { .key_value = 0 }, KM_KEY_MULTIPRESS },
   // { "mask(", 5, COMMAND_TYPE_KEYBOARD, { .key_value = 0 }, KM_KEY_MASK },
   // { "remap(", 6, COMMAND_TYPE_KEYBOARD, { .key_value = 0 }, KM_KEY_REMAP },
    { "serial(", 7, COMMAND_TYPE_GLOBAL, { 0 }, KM_SERIAL },
    { NULL, 0, 0, { 0 }, 0 }
};

// Function declarations
static void send_ack(const uint8_t *frame_data, size_t frameSize);
static void send_status_response(const char *alias, size_t alias_length, uint8_t state);
static void send_bool_status_response(const char *alias, size_t alias_length, bool state);
typedef void (*km_handler_f)(
    const uint8_t *frame_data,
    size_t frameSize,
    EndpointDescriptor *ep,
    const CommandAlias *c,
    const uint8_t *params,
    size_t param_len);
static void h_down(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_set_lock(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_get_lock(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_get_btn(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_set_cat(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_get_cat(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_axis_set(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_axis_get(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_move(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_wheel(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_buttons(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_version(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_click(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_key_down(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_key_up(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_key_press(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_key_string(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_key_isdown(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_key_multidown(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_key_multiup(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_key_multipress(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_key_mask(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_key_remap(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_catch_kb(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);
static void h_set_catch_kb(const uint8_t *, size_t, EndpointDescriptor *, const CommandAlias *, const uint8_t *, size_t);

// Helper function declarations
static uint16_t parse_key_value(const uint8_t *buffer, size_t len);
static size_t parse_string(const uint8_t *buffer, size_t len, char *out, size_t out_size);
static void parse_press_params(const uint8_t *buffer, size_t len, int32_t *press_time, int32_t *random_range);
static size_t parse_multi_keys(const uint8_t *buffer, size_t len, uint16_t *key_values, size_t max_keys);

// Dispatch table
static const km_handler_f km_dispatch[] = {
    [SET_KM_LOCK] = h_set_lock,
    [GET_KM_LOCK] = h_get_lock,
    [SET_AXIS_LOCK] = h_axis_set,
    [GET_AXIS_LOCK] = h_axis_get,
    [KM_DOWN] = h_down,
    [KM_GET_BUTTON_STATUS] = h_get_btn,
    [KM_MOVE] = h_move,
    [KM_WHEEL] = h_wheel,
    [KM_CLICK] = h_click,
    [KM_VERSION] = h_version,
    [SET_CATCH] = h_set_cat,
    [GET_CATCH] = h_get_cat,
    [KM_BUTTONS] = h_buttons,
    [KM_KEY_DOWN] = h_key_down,
    [KM_KEY_UP] = h_key_up,
    [KM_KEY_PRESS] = h_key_press,
    [KM_KEY_STRING] = h_key_string,
    [KM_KEY_ISDOWN] = h_key_isdown,
    [KM_KEY_MULTIDOWN] = h_key_multidown,
    [KM_KEY_MULTIUP] = h_key_multiup,
    [KM_KEY_MULTIPRESS] = h_key_multipress,
    [KM_KEY_MASK] = h_key_mask,
    [KM_KEY_REMAP] = h_key_remap,
    [KM_CATCH_KB] = h_catch_kb,
    [KM_SET_CATCH_KB] = h_set_catch_kb,
    [KM_SERIAL] = h_serial 
};

// Main command handler
void KM_Command(const uint8_t *frame_data, size_t frameSize)
{
    if (!frame_data || frameSize == 0)
        return;

#ifdef DEBUG
    char hex_buf[frameSize * 3 + 1];
    char *p = hex_buf;
    for (size_t i = 0; i < frameSize; i++) {
        p += sprintf(p, "%02X%s", frame_data[i], (i + 1 < frameSize) ? " " : "");
    }
    *p = '\0';
    ESP_LOGD(KM_TAG, "Incoming bytes (len=%u): %s", frameSize, hex_buf);
#endif

    size_t matched_len = 0;
    const CommandAlias *cmd = find_command_alias(frame_data, frameSize, &matched_len);

#ifdef DEBUG
    if (!cmd) {
        ESP_LOGD(KM_TAG, "No matching command alias found");
    } else {
        ESP_LOGD(KM_TAG, "Command alias matched: %.*s", (int)cmd->alias_length, cmd->alias);
    }
#endif

    EndpointDescriptor *ep = NULL;
    if (cmd) {
        if (cmd->command_type == COMMAND_TYPE_BUTTON ||
            cmd->command_type == COMMAND_TYPE_AXIS ||
            cmd->command_type == COMMAND_TYPE_GLOBAL ||
            cmd->command_type == COMMAND_TYPE_CLICK) {
                ep = atomic_load_explicit(&mouse_endpoint_atomic, memory_order_relaxed);
            if (!ep || !ep->mouse_report_data) {
#ifdef DEBUG
                ESP_LOGD(KM_TAG, "No mouse endpoint available");
#endif
                return;
            }
        } else if (cmd->command_type == COMMAND_TYPE_KEYBOARD) {
            ep = atomic_load_explicit(&keyboard_endpoint_atomic, memory_order_relaxed);
            if (!ep || !ep->keyboard_report_data) {
#ifdef DEBUG
                ESP_LOGD(KM_TAG, "No keyboard endpoint available");
#endif
                return;
            }
        } else if (cmd->command_type == COMMAND_TYPE_RESPONSE) {
            ep = NULL;
        }
    }

#ifdef DEBUG
    if (!ep && cmd && cmd->command_type != COMMAND_TYPE_RESPONSE) {
        ESP_LOGD(KM_TAG, "No endpoint available for command");
    }
#endif

    if (cmd && cmd->command_id < (int)(sizeof(km_dispatch) / sizeof(km_dispatch[0]))) {
        const uint8_t *params = frame_data + matched_len;
        size_t plen = frameSize - matched_len;
        km_handler_f f = km_dispatch[cmd->command_id];
        if (f)
            f(frame_data, frameSize, ep, cmd, params, plen);
    }
}

// Version and click handlers
static void h_version(const uint8_t *frame_data, size_t frameSize,
                      EndpointDescriptor *ep, const CommandAlias *c,
                      const uint8_t *p, size_t l)
{
    (void)ep;
    (void)c;
    (void)p;
    (void)l;
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "Processing KM_VERSION command");
#endif
    uint8_t response[32];
    size_t response_length;
    handle_version_response(response, &response_length);
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "km_version response length: %u", response_length);
#endif
    sendMessage0(response, response_length, false);
}

static void h_click(const uint8_t *frame_data, size_t frameSize,
                    EndpointDescriptor *ep, const CommandAlias *c,
                    const uint8_t *p, size_t l)
{
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "Processing KM_CLICK command (not implemented)");
#endif
    send_ack(frame_data, frameSize);
}

// Mouse handlers
static void h_down(const uint8_t *frame_data, size_t frameSize,
                   EndpointDescriptor *ep, const CommandAlias *c,
                   const uint8_t *p, size_t l)
{
    if (l == 0)
        return;
    bool state = (p[0] == '1');
    handle_button_command(ep, c->button_enum, state);
    send_ack(frame_data, frameSize);
}

static void h_set_lock(const uint8_t *frame_data, size_t frameSize,
                       EndpointDescriptor *ep, const CommandAlias *c,
                       const uint8_t *p, size_t l)
{
    if (l == 0)
        return;
    bool lock = (p[0] == '1');
    handle_button_lock(ep, c->button_enum, lock);
    if (!lock) {
        handle_catch_set(ep, c->button_enum, false);
        catch_enabled = false;
    }
    send_ack(frame_data, frameSize);
}

static void h_get_lock(const uint8_t *frame_data, size_t frameSize,
                       EndpointDescriptor *ep, const CommandAlias *c,
                       const uint8_t *p, size_t l)
{
    (void)frame_data;
    (void)frameSize;
    (void)p;
    (void)l;
    km_get_lock_status(ep, c->button_enum, c->alias, c->alias_length);
}

static void h_get_btn(const uint8_t *frame_data, size_t frameSize,
                      EndpointDescriptor *ep, const CommandAlias *c,
                      const uint8_t *p, size_t l)
{
    (void)frame_data;
    (void)frameSize;
    (void)p;
    (void)l;
    km_get_button_status(ep, c->button_enum, c->alias, c->alias_length);
}

static void h_set_cat(const uint8_t *frame_data, size_t frameSize,
                      EndpointDescriptor *ep, const CommandAlias *c,
                      const uint8_t *p, size_t l)
{
    if (l == 0)
        return;
    size_t idx = c->button_enum - 1;
    if (!ep->mouse_report_data->button_locks[idx]) {
#ifdef DEBUG
        ESP_LOGD(KM_TAG, "h_set_cat: Button %s not locked", get_button_name(c->button_enum));
#endif
        send_ack(frame_data, frameSize);
        return;
    }
    if (p[0] != '0' && p[0] != '1') {
#ifdef DEBUG
        ESP_LOGD(KM_TAG, "h_set_cat: Invalid catch mode %c", p[0]);
#endif
        send_ack(frame_data, frameSize);
        return;
    }
    bool en = (p[0] == '1');
    handle_catch_set(ep, c->button_enum, en);
    catch_enabled = true;
    send_ack(frame_data, frameSize);
}

static void h_get_cat(const uint8_t *frame_data, size_t frameSize,
                      EndpointDescriptor *ep, const CommandAlias *c,
                      const uint8_t *p, size_t l)
{
    (void)frame_data;
    (void)frameSize;
    (void)p;
    (void)l;
    km_get_catch(ep, c->button_enum, c->alias, c->alias_length);
}

static void h_axis_set(const uint8_t *frame_data, size_t frameSize,
                       EndpointDescriptor *ep, const CommandAlias *c,
                       const uint8_t *p, size_t l)
{
    if (l == 0)
        return;
    bool lock = (p[0] == '1');
    handle_axis_lock(ep, c->axis_lock_enum, lock);
    send_ack(frame_data, frameSize);
}

static void h_axis_get(const uint8_t *frame_data, size_t frameSize,
                       EndpointDescriptor *ep, const CommandAlias *c,
                       const uint8_t *p, size_t l)
{
    (void)frame_data;
    (void)frameSize;
    (void)p;
    (void)l;
    km_get_axis_lock_status(ep, c->axis_lock_enum, c->alias, c->alias_length);
}

static void h_move(const uint8_t *fd, size_t fl,
    EndpointDescriptor *ep, const CommandAlias *c,
    const uint8_t *p, size_t l)
{
int16_t pr[5]={0}; size_t np=0, st=0;
for (size_t i=0;i<=l&&np<5;i++) {
if (i==l||p[i]==','||p[i]==')') pr[np++]=parse_signed_int(p,st,i), st=i+1;
}
if (np<2) return;
int16_t x=pr[0], y=pr[1]; uint16_t seg=1; int32_t cx=0, cy=0;
if (np>=3) seg=pr[2];
if (np==5) cx=pr[3], cy=pr[4], write_pending_smooth_move_ctrl(ep,x,y,seg,cx,cy);
else if (seg>1) handle_movement_segments(ep,x,y,seg);
else handle_movement_segments(ep,x,y,1);
send_ack(fd,fl);
}



static void h_wheel(const uint8_t *frame_data, size_t frameSize,
                    EndpointDescriptor *ep, const CommandAlias *c,
                    const uint8_t *p, size_t l)
{
    int8_t w = (int8_t)parse_signed_int(p, 0, l);
    handle_wheel(ep, w);
    send_ack(frame_data, frameSize);
}

static void h_buttons(const uint8_t *frame_data, size_t frameSize,
                      EndpointDescriptor *ep, const CommandAlias *c,
                      const uint8_t *p, size_t l)
{
    if (strncmp((const char *)c->alias, "buttons()", 9) == 0 || (l == 0 || (l == 1 && p[0] == ')'))) {
        km_get_buttons_state(ep, "buttons()", 9);
        return;
    }
    if (l == 2 && (p[0] == '0' || p[0] == '1') && p[1] == ')') {
        bool enable = (p[0] == '1');
        handle_buttons_command(ep, enable);
        send_ack(frame_data, frameSize);
        return;
    }
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "h_buttons: Invalid parameter");
#endif
    send_ack(frame_data, frameSize);
}

// Keyboard handlers
static void h_key_down(const uint8_t *frame_data, size_t frameSize,
                       EndpointDescriptor *ep, const CommandAlias *c,
                       const uint8_t *p, size_t l)
{
    if (l == 0)
        return;
    uint16_t key_value = parse_key_value(p, l);
    if (key_value != 0) {
        handle_key_down(ep, key_value);
        send_ack(frame_data, frameSize);
    }
}

static void h_key_up(const uint8_t *frame_data, size_t frameSize,
                     EndpointDescriptor *ep, const CommandAlias *c,
                     const uint8_t *p, size_t l)
{
    if (l == 0)
        return;
    uint16_t key_value = parse_key_value(p, l);
    if (key_value != 0) {
        handle_key_up(ep, key_value);
        send_ack(frame_data, frameSize);
    }
}

static void h_key_press(const uint8_t *frame_data, size_t frameSize,
                        EndpointDescriptor *ep, const CommandAlias *c,
                        const uint8_t *p, size_t l)
{
    if (l == 0)
        return;
    uint16_t key_value = parse_key_value(p, l);
    int32_t press_time = 0, random_range = 0;
    parse_press_params(p, l, &press_time, &random_range);
    if (key_value != 0) {
        handle_key_press(ep, key_value, press_time, random_range);
        send_ack(frame_data, frameSize);
    }
}

static void h_key_string(const uint8_t *frame_data, size_t frameSize,
                         EndpointDescriptor *ep, const CommandAlias *c,
                         const uint8_t *p, size_t l)
{
    if (l == 0)
        return;
    char string_buf[64];
    size_t string_len = parse_string(p, l, string_buf, sizeof(string_buf));
    if (string_len > 0) {
        handle_key_string(ep, string_buf, string_len);
        send_ack(frame_data, frameSize);
    }
}

static void h_key_isdown(const uint8_t *frame_data, size_t frameSize,
                         EndpointDescriptor *ep, const CommandAlias *c,
                         const uint8_t *p, size_t l)
{
    if (l == 0)
        return;
    uint16_t key_value = parse_key_value(p, l);
    if (key_value != 0) {
        uint8_t state = handle_key_isdown(ep, key_value);
        send_status_response(c->alias, c->alias_length, state);
    }
}

static void h_key_multidown(const uint8_t *frame_data, size_t frameSize,
                            EndpointDescriptor *ep, const CommandAlias *c,
                            const uint8_t *p, size_t l)
{
    if (l == 0)
        return;
    uint16_t key_values[6];
    size_t count = parse_multi_keys(p, l, key_values, 6);
    if (count > 0) {
        handle_key_multidown(ep, key_values, count);
        send_ack(frame_data, frameSize);
    }
}

static void h_key_multiup(const uint8_t *frame_data, size_t frameSize,
                          EndpointDescriptor *ep, const CommandAlias *c,
                          const uint8_t *p, size_t l)
{
    if (l == 0)
        return;
    uint16_t key_values[6];
    size_t count = parse_multi_keys(p, l, key_values, 6);
    if (count > 0) {
        handle_key_multiup(ep, key_values, count);
        send_ack(frame_data, frameSize);
    }
}

static void h_key_multipress(const uint8_t *frame_data, size_t frameSize,
                             EndpointDescriptor *ep, const CommandAlias *c,
                             const uint8_t *p, size_t l)
{
    if (l == 0)
        return;
    uint16_t key_values[6];
    size_t count = parse_multi_keys(p, l, key_values, 6);
    int32_t press_time = 0, random_range = 0;
    parse_press_params(p, l, &press_time, &random_range);
    if (count > 0) {
        handle_key_multipress(ep, key_values, count, press_time, random_range);
        send_ack(frame_data, frameSize);
    }
}

static void h_key_mask(const uint8_t *frame_data, size_t frameSize,
                       EndpointDescriptor *ep, const CommandAlias *c,
                       const uint8_t *p, size_t l)
{
    if (l == 0)
        return;
    uint16_t key_value = parse_key_value(p, l);
    uint8_t mode = (l > 2) ? parse_signed_int(p + 2, 0, l - 2) : 0;
    if (key_value != 0) {
        handle_key_mask(ep, key_value, mode);
        send_ack(frame_data, frameSize);
    }
}

static void h_key_remap(const uint8_t *frame_data, size_t frameSize,
                        EndpointDescriptor *ep, const CommandAlias *c,
                        const uint8_t *p, size_t l)
{
    if (l == 0)
        return;
    uint16_t source_key = parse_key_value(p, l);
    size_t comma_pos = 0;
    for (size_t i = 0; i < l; i++) {
        if (p[i] == ',') {
            comma_pos = i;
            break;
        }
    }
    uint16_t target_key = (comma_pos > 0) ? parse_key_value(p + comma_pos + 1, l - comma_pos - 1) : 0;
    if (source_key != 0 && target_key != 0) {
        handle_key_remap(ep, source_key, target_key);
        send_ack(frame_data, frameSize);
    }
}

// Keyboard catch handlers
static void h_catch_kb(const uint8_t *frame_data, size_t frameSize,
                       EndpointDescriptor *ep, const CommandAlias *c,
                       const uint8_t *p, size_t l)
{
    (void)frame_data;
    (void)frameSize;
    (void)c;
    (void)p;
    (void)l;
    if (!ep || !ep->keyboard_report_data) {
#ifdef DEBUG
        ESP_LOGD(KM_TAG, "h_catch_kb: No keyboard endpoint available");
#endif
        sendMessage0((uint8_t *)"0", 1, false);
        return;
    }
    KeyboardReportData *kbd = ep->keyboard_report_data;
    // Check for any key in manual catch mode that is physically pressed
    for (int i = 0; i < 256; i++) {
        if (kbd->catch_key_states[i] && kbd->capture_keys[i] && ep->physical_keys[i]) {
            char msg[16];
            int msg_len = snprintf(msg, sizeof(msg), "%d", i);
            if (msg_len > 0 && msg_len < (int)sizeof(msg)) {
#ifdef DEBUG
                ESP_LOGD(KM_TAG, "h_catch_kb: Key %d pressed in manual mode, sending: %s", i, msg);
#endif
                sendMessage0((uint8_t *)msg, msg_len, false);
                return;
            }
        }
    }
    sendMessage0((uint8_t *)"0", 1, false); // No captured key pressed
}

static void h_set_catch_kb(const uint8_t *frame_data, size_t frameSize,
                           EndpointDescriptor *ep, const CommandAlias *c,
                           const uint8_t *p, size_t l)
{
    if (l < 3 || !ep || !ep->keyboard_report_data) {
#ifdef DEBUG
        ESP_LOGD(KM_TAG, "h_set_catch_kb: Invalid params or no endpoint, l=%u, ep=%p", l, ep);
#endif
        send_ack(frame_data, frameSize);
        return;
    }
    uint16_t key_value = parse_key_value(p, l);
    if (key_value >= 256) {
#ifdef DEBUG
        ESP_LOGD(KM_TAG, "h_set_catch_kb: Invalid key_value=%u", key_value);
#endif
        send_ack(frame_data, frameSize);
        return;
    }
    KeyboardReportData *kbd = ep->keyboard_report_data;
    if (!kbd->capture_keys[key_value]) {
#ifdef DEBUG
        ESP_LOGD(KM_TAG, "h_set_catch_kb: Key %u not in capture mode", key_value);
#endif
        send_ack(frame_data, frameSize);
        return;
    }
    size_t comma_pos = 0;
    for (size_t i = 0; i < l; i++) {
        if (p[i] == ',') {
            comma_pos = i;
            break;
        }
    }
    if (comma_pos == 0 || comma_pos >= l - 2) {
#ifdef DEBUG
        ESP_LOGD(KM_TAG, "h_set_catch_kb: Invalid mode parameter format");
#endif
        send_ack(frame_data, frameSize);
        return;
    }
    bool enable = (p[comma_pos + 1] == '1'); // e.g., catch_kb(4,1) for manual mode
    kbd->catch_key_states[key_value] = enable;
    if (enable) {
        atomic_store(&keyboard_catch_enabled, false); // Disable automatic notifications
    } else {
        atomic_store(&keyboard_catch_enabled, true); // Enable automatic notifications
    }
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "h_set_catch_kb: Set key %u catch mode to %d, keyboard_catch_enabled=%d",
             key_value, enable, atomic_load(&keyboard_catch_enabled));
#endif
    send_ack(frame_data, frameSize);
}

// Helper functions
static void send_ack(const uint8_t *frame_data, size_t frameSize)
{
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "Sending ACK for frame (len=%u)", frameSize);
#endif
    sendMessage0(frame_data, frameSize, false);
}

static void send_status_response(const char *alias, size_t alias_length, uint8_t state)
{
    char formatted_message[32];
    if (alias_length + 2 > sizeof(formatted_message))
        return;
    memcpy(formatted_message, alias, alias_length);
    formatted_message[alias_length] = '\n';
    formatted_message[alias_length + 1] = '0' + state;
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "Sending status response: %.*s", (int)(alias_length + 2), formatted_message);
#endif
    sendMessage0((uint8_t *)formatted_message, alias_length + 2, false);
}

static void send_bool_status_response(const char *alias, size_t alias_length, bool state)
{
    char formatted_message[32];
    const char *response_alias = alias;
    if (strncmp(alias, "buttons(", 8) == 0) {
        response_alias = "buttons()";
        alias_length = 9;
    }
    if (alias_length + 2 > sizeof(formatted_message))
        return;
    memcpy(formatted_message, response_alias, alias_length);
    formatted_message[alias_length] = '\n';
    formatted_message[alias_length + 1] = state ? '1' : '0';
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "Sending bool status response: %.*s", (int)(alias_length + 2), formatted_message);
#endif
    sendMessage0((uint8_t *)formatted_message, alias_length + 2, false);
}

static uint16_t parse_key_value(const uint8_t *buffer, size_t len)
{
    if (len == 0)
        return 0;
    if (buffer[0] == '\'') {
        if (len < 3 || buffer[len - 1] != '\'')
            return 0;
        char key = buffer[1];
        return get_key_code(key);
    }
    return (uint16_t)parse_signed_int(buffer, 0, len);
}

static size_t parse_string(const uint8_t *buffer, size_t len, char *out, size_t out_size)
{
    if (len < 3 || buffer[0] != '\'' || buffer[len - 1] != '\'')
        return 0;
    size_t copy_len = len - 2;
    if (copy_len >= out_size)
        copy_len = out_size - 1;
    memcpy(out, buffer + 1, copy_len);
    out[copy_len] = '\0';
    return copy_len;
}

static void parse_press_params(const uint8_t *buffer, size_t len, int32_t *press_time, int32_t *random_range)
{
    *press_time = 0;
    *random_range = 0;
    size_t i = 0, param_count = 0;
    size_t param_starts[3] = { 0 };
    while (i < len && param_count < 2) {
        if (buffer[i] == ',') {
            param_starts[param_count] = i + 1;
            param_count++;
        }
        i++;
    }
    if (param_count >= 1) {
        *press_time = parse_signed_int(buffer, param_starts[0], param_starts[1] ? param_starts[1] - 1 : len);
    }
    if (param_count >= 2) {
        *random_range = parse_signed_int(buffer, param_starts[1], len);
    }
}

static size_t parse_multi_keys(const uint8_t *buffer, size_t len, uint16_t *key_values, size_t max_keys)
{
    size_t count = 0;
    size_t i = 0, start = 0;
    while (i < len && count < max_keys) {
        if (buffer[i] == ',' || buffer[i] == ')') {
            if (start < i) {
                key_values[count] = parse_key_value(buffer + start, i - start);
                if (key_values[count] != 0)
                    count++;
            }
            start = i + 1;
        }
        i++;
    }
    if (start < i && count < max_keys) {
        key_values[count] = parse_key_value(buffer + start, i - start);
        if (key_values[count] != 0)
            count++;
    }
    return count;
}

void km_get_buttons_state(EndpointDescriptor *endpoint, const char *cmd_alias, size_t alias_length)
{
    if (!endpoint)
        return;
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "km_get_buttons_state");
#endif
    bool state = handle_buttons_state(endpoint);
    send_bool_status_response(cmd_alias, alias_length, state);
}

const CommandAlias *find_command_alias(const uint8_t *data, size_t data_len, size_t *matched_length)
{
    if (!data || data_len == 0) {
#ifdef DEBUG
        ESP_LOGD(KM_TAG, "find_command_alias: No data received");
#endif
        return NULL;
    }
    for (int i = 0; command_aliases[i].alias != NULL; ++i) {
        size_t alias_len = command_aliases[i].alias_length;
        if (alias_len > data_len)
            continue;
        if (memcmp(data, command_aliases[i].alias, alias_len) == 0) {
            if (matched_length)
                *matched_length = alias_len;
#ifdef DEBUG
            ESP_LOGD(KM_TAG, "Command alias matched: %.*s", (int)alias_len, command_aliases[i].alias);
#endif
            return &command_aliases[i];
        }
    }
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "No command alias matched");
#endif
    return NULL;
}

void km_version(const uint8_t *data, size_t length)
{
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "Processing km_version command");
#endif
    uint8_t response[32];
    size_t response_length;
    handle_version_response(response, &response_length);
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "km_version response length: %u", response_length);
#endif
    sendMessage0(response, response_length, false);
}

void km_get_button_status(EndpointDescriptor *endpoint, MouseButtons button_enum,
                          const char *cmd_alias, size_t alias_length)
{
    if (!endpoint)
        return;
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "km_get_button_status for button: %s", get_button_name(button_enum));
#endif
    uint8_t combined = handle_button_status(endpoint, button_enum);
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "Raw status for button=%s: %u", get_button_name(button_enum), combined);
#endif
    send_status_response(cmd_alias, alias_length, combined);
}

void km_get_lock_status(EndpointDescriptor *endpoint, MouseButtons button_enum,
                        const char *cmd_alias, size_t alias_length)
{
    if (!endpoint)
        return;
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "km_get_lock_status for button: %s", get_button_name(button_enum));
#endif
    MouseStatus status = handle_get_status(endpoint, GET_KM_LOCK, button_enum);
    send_bool_status_response(cmd_alias, alias_length, status.lock_state);
}

void km_get_axis_lock_status(EndpointDescriptor *endpoint, AxisLocks axis_lock_enum,
                             const char *cmd_alias, size_t alias_length)
{
    if (!endpoint)
        return;
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "km_get_axis_lock_status for axis: %d", axis_lock_enum);
#endif
    bool state = handle_axis_status(endpoint, axis_lock_enum);
    send_bool_status_response(cmd_alias, alias_length, state);
}

void km_send_lock_status(const char *name, uint8_t status, const char *cmd_alias)
{
    if (status > 1)
        return;
    char formatted_message[32];
    int len = snprintf(formatted_message, sizeof(formatted_message),
                       "%s(%d)", name, status);
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "km_send_lock_status: %s", formatted_message);
#endif
    if (len > 0 && len < (int)sizeof(formatted_message))
        sendMessage0((uint8_t *)formatted_message, len, false);
}

void km_get_catch(EndpointDescriptor *endpoint, MouseButtons button_enum,
                  const char *cmd_alias, size_t alias_length)
{
    if (!endpoint || !endpoint->mouse_report_data)
        return;
    size_t idx = button_enum - 1;
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "Processing km_get_catch for button: %s", get_button_name(button_enum));
#endif
    if (!endpoint->mouse_report_data->button_locks[idx]) {
#ifdef DEBUG
        ESP_LOGD(KM_TAG, "km_get_catch: Button %s not locked, returning 0", get_button_name(button_enum));
#endif
        send_bool_status_response(cmd_alias, alias_length, false);
        return;
    }
    if (!endpoint->mouse_report_data->catch_button_states[idx]) {
#ifdef DEBUG
        ESP_LOGD(KM_TAG, "km_get_catch: Automatic mode for button %s, returning 0", get_button_name(button_enum));
#endif
        send_bool_status_response(cmd_alias, alias_length, false);
        return;
    }
    bool state = endpoint->mouse_report_data->actual_button_states[idx];
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "km_get_catch: Manual mode for button %s, actual_state=%u", get_button_name(button_enum), state);
#endif
    send_bool_status_response(cmd_alias, alias_length, state);
}

/* ─────────────  serial() / serial(0) / serial(<str>)  ───────────── */
void h_serial(const uint8_t *frame, size_t frame_len,
    EndpointDescriptor *ep, const CommandAlias *c,
    const uint8_t *p, size_t l)
{
    static const char* no_serial_response = "Mouse does not have a serial number\n";
    (void)ep; (void)c;          /* not needed */

#ifdef DEBUG
    ESP_LOGD(KM_TAG, "h_serial: frame_len=%zu, l=%zu, params='%.*s'",
             frame_len, l, (int)l, p);
#endif

    /* 1. serial() → query */
    if (l == 0 || (l == 1 && p[0] == ')')) {
        uint8_t serial_buf[21]; // Buffer for raw serial data (max 20 bytes + null)
        size_t serial_len = 0;
        uint8_t indicator;

#ifdef DEBUG
        ESP_LOGD(KM_TAG, "h_serial: Processing SERIAL_OP_QUERY");
#endif

        if (handle_serial_command(SERIAL_OP_QUERY, NULL, serial_buf, sizeof(serial_buf), &serial_len, &indicator)) {
            char response[64]; // Buffer for the formatted output

            if (indicator == 0xFF) {
                strncpy(response, no_serial_response, sizeof(response) - 1);
                response[sizeof(response) - 1] = '\0';
            } else if (indicator == 0x00 || indicator == 0x01) {
                // Null-terminate the serial number for string operations
                if (serial_len < sizeof(serial_buf)) {
                    serial_buf[serial_len] = '\0';
                } else {
                    serial_buf[sizeof(serial_buf) - 1] = '\0';
                }

                const char *type = (indicator == 0x00) ? "Original" : "Spoofed";
                snprintf(response, sizeof(response), "%s Serial %s\n", type, serial_buf);
            } else {
                snprintf(response, sizeof(response), "Unknown indicator: 0x%02X\n", indicator);
            }

#ifdef DEBUG
            ESP_LOGD(KM_TAG, "h_serial: Sending response: '%s'", response);
#endif
            sendMessage0((uint8_t *)response, strlen(response), false);
        } else {
#ifdef DEBUG
            ESP_LOGD(KM_TAG, "h_serial: SERIAL_OP_QUERY failed, sending no serial response");
#endif
            sendMessage0((uint8_t *)no_serial_response, strlen(no_serial_response), false);
        }
        return;
    }

    /* 2. serial(0) → reset */
    if (l == 2 && p[0] == '0' && p[1] == ')') {
#ifdef DEBUG
        ESP_LOGD(KM_TAG, "h_serial: Processing SERIAL_OP_RESET");
#endif
        if (handle_serial_command(SERIAL_OP_RESET, NULL, NULL, 0, NULL, NULL)) {
#ifdef DEBUG
            ESP_LOGD(KM_TAG, "h_serial: SERIAL_OP_RESET succeeded, sending ACK");
#endif
            send_ack(frame, frame_len);
        } else {
#ifdef DEBUG
            ESP_LOGD(KM_TAG, "h_serial: SERIAL_OP_RESET failed, sending no serial response");
#endif
            sendMessage0((uint8_t *)no_serial_response, strlen(no_serial_response), false);
        }
        return;
    }

    /* 3. serial(<str>) → set (max 20 chars) */
    size_t n = (p[l - 1] == ')') ? l - 1 : l;
    if (n > 20) n = 20;
    char new_ser[21];
    memcpy(new_ser, p, n);
    new_ser[n] = '\0';
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "h_serial: Processing SERIAL_OP_SET, new_serial='%s'", new_ser);
    ESP_LOG_BUFFER_HEX(KM_TAG, new_ser, n);
#endif
    if (handle_serial_command(SERIAL_OP_SET, new_ser, NULL, 0, NULL, NULL)) {
#ifdef DEBUG
        ESP_LOGD(KM_TAG, "h_serial: SERIAL_OP_SET succeeded, sending ACK");
#endif
        send_ack(frame, frame_len);
    } else {
#ifdef DEBUG
        ESP_LOGD(KM_TAG, "h_serial: SERIAL_OP_SET failed, sending no serial response");
#endif
        sendMessage0((uint8_t *)no_serial_response, strlen(no_serial_response), false);
    }
}


void api_send_button_states(const char *button_name, uint8_t status)
{
    char formatted_message[32];
    int len = snprintf(formatted_message, sizeof(formatted_message),
                       "%s(%d)", button_name, status);
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "api_send_button_states: %s", formatted_message);
#endif
    if (len > 0 && len < (int)sizeof(formatted_message))
        sendMessage0((uint8_t *)formatted_message, len, false);
}

const char *get_button_name(MouseButtons b)
{
    switch (b) {
        case BUTTON_LEFT:
            return "left";
        case BUTTON_RIGHT:
            return "right";
        case BUTTON_MIDDLE:
            return "middle";
        case BUTTON_SIDE1:
            return "ms1";
        case BUTTON_SIDE2:
            return "ms2";
        default:
            return "unknown_button";
    }
}

const char *catch_alias_for_button(MouseButtons b)
{
    switch (b) {
        case BUTTON_LEFT:
            return "catch_ml";
        case BUTTON_RIGHT:
            return "catch_mr";
        case BUTTON_MIDDLE:
            return "catch_mm";
        case BUTTON_SIDE1:
            return "catch_ms1";
        case BUTTON_SIDE2:
            return "catch_ms2";
        default:
            return "catch_unknown";
    }
}

const char *click_alias_for_button(MouseButtons b)
{
    static __thread char alias_buffer[32];
    snprintf(alias_buffer, sizeof(alias_buffer), "click(%d)", b);
    return alias_buffer;
}

inline int16_t parse_signed_int(const uint8_t *buffer, size_t start, size_t end)
{
    if (start >= end)
        return 0;
    int32_t value = 0;
    bool negative = false;
    size_t i = start;
    while (i < end && (buffer[i] == ' ' || buffer[i] == '\t'))
        i++;
    if (i < end && buffer[i] == '-') {
        negative = true;
        i++;
    } else if (i < end && buffer[i] == '+') {
        i++;
    }
    while (i < end && (buffer[i] == ' ' || buffer[i] == '\t'))
        i++;
    bool has_digits = false;
    for (; i < end; ++i) {
        if (buffer[i] >= '0' && buffer[i] <= '9') {
            value = value * 10 + (buffer[i] - '0');
            has_digits = true;
        } else if (buffer[i] != ' ' && buffer[i] != '\t') {
            break;
        }
    }
    if (!has_digits)
        return 0;
    if (negative)
        value = -value;
    if (value > 32767)
        value = 32767;
    else if (value < -32768)
        value = -32768;
#ifdef DEBUG
    ESP_LOGD(KM_TAG, "Parsed signed integer: %d", (int16_t)value);
#endif
    return (int16_t)value;
}