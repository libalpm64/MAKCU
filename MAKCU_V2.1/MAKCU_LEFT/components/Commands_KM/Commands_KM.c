#include "Commands_KM.h"

extern MouseInstance g_mice[MAX_MICE];

ClickContext click_contexts[MAX_CLICK_TASKS];
const CommandAlias command_aliases[] = {
    {"left()",   6, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_LEFT},   KM_GET_BUTTON_STATUS},
    {"right()",  7, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_RIGHT},  KM_GET_BUTTON_STATUS},
    {"middle()", 8, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_MIDDLE}, KM_GET_BUTTON_STATUS},
    {"front()",  7, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_SIDE1},  KM_GET_BUTTON_STATUS},
    {"ms1()",    5, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_SIDE1},  KM_GET_BUTTON_STATUS},
    {"ms2()",    5, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_SIDE2},  KM_GET_BUTTON_STATUS},

    {"lock_mx()",  9, COMMAND_TYPE_AXIS,   {.axis_lock_enum = AXIS_LOCK_MX}, GET_AXIS_LOCK},
    {"lock_my()",  9, COMMAND_TYPE_AXIS,   {.axis_lock_enum = AXIS_LOCK_MY}, GET_AXIS_LOCK},
    {"lock_mx(",   8, COMMAND_TYPE_AXIS,   {.axis_lock_enum = AXIS_LOCK_MX}, SET_AXIS_LOCK}, 
    {"lock_my(",   8, COMMAND_TYPE_AXIS,   {.axis_lock_enum = AXIS_LOCK_MY}, SET_AXIS_LOCK}, 

    {"lock_ml()",   9,  COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_LEFT},   GET_KM_LOCK},
    {"lock_mr()",   9,  COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_RIGHT},  GET_KM_LOCK},
    {"lock_mm()",   9,  COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_MIDDLE}, GET_KM_LOCK},
    {"lock_ms1()", 10, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_SIDE1},  GET_KM_LOCK},
    {"lock_ms2()", 10, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_SIDE2},  GET_KM_LOCK},

    {"lock_ml(",   8, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_LEFT},   SET_KM_LOCK},
    {"lock_mr(",   8, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_RIGHT},  SET_KM_LOCK},
    {"lock_mm(",   8, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_MIDDLE}, SET_KM_LOCK},
    {"lock_ms1(",  9, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_SIDE1},  SET_KM_LOCK},
    {"lock_ms2(",  9, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_SIDE2},  SET_KM_LOCK},

    {"catch_ml()",  10, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_LEFT},   GET_CATCH},
    {"catch_mr()",  10, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_RIGHT},  GET_CATCH},
    {"catch_mm()",  10, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_MIDDLE}, GET_CATCH},
    {"catch_ms1()", 11, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_SIDE1},  GET_CATCH},
    {"catch_ms2()", 11, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_SIDE2},  GET_CATCH},

    {"catch_ml(",   9,  COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_LEFT},   SET_CATCH},
    {"catch_mr(",   9,  COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_RIGHT},  SET_CATCH},
    {"catch_mm(",   9,  COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_MIDDLE}, SET_CATCH},
    {"catch_ms1(", 10, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_SIDE1},   SET_CATCH},
    {"catch_ms2(", 10, COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_SIDE2},   SET_CATCH},

    {"click(",  6, COMMAND_TYPE_BUTTON, {0}, KM_CLICK},
    {"move(",   5, COMMAND_TYPE_GLOBAL, {0}, KM_MOVE},
    {"wheel(",  6, COMMAND_TYPE_GLOBAL, {0}, KM_WHEEL},

    {"left(",   5,  COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_LEFT},   KM_DOWN},
    {"right(",  6,  COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_RIGHT},  KM_DOWN},
    {"middle(", 7,  COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_MIDDLE}, KM_DOWN},
    {"front(",  6,  COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_SIDE1},  KM_DOWN},
    {"ms1(",    4,  COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_SIDE1},  KM_DOWN},
    {"ms2(",    4,  COMMAND_TYPE_BUTTON, {.button_enum = BUTTON_SIDE2},  KM_DOWN},

    {"version", 7, COMMAND_TYPE_RESPONSE, {0}, KM_VERSION},

    {NULL, 0, 0, {0}, 0} // Sentinel
};


void KM_Command(const uint8_t *frame_data, size_t frameSize) {
    KM_CommandItem cmdItem;
    cmdItem.frame_data = frame_data;
    cmdItem.frameSize  = frameSize;

    size_t currentFrameSize = frameSize;
    const CommandAlias *cmd = find_command_alias(frame_data, currentFrameSize, &currentFrameSize);

    if (!cmd) {
        return;
    }

    // Overwritable logic
    switch (cmd->command_type) {
        case COMMAND_TYPE_BUTTON:
        case COMMAND_TYPE_AXIS:
        case COMMAND_TYPE_RESPONSE:
            cmdItem.overwritable = false;
            break;
        case COMMAND_TYPE_GLOBAL:
            cmdItem.overwritable = true;
            break;
        default:
            cmdItem.overwritable = false;
            break;
    }

    if (cmdItem.overwritable) {
        cmdItem.command_id   = cmd->command_id;
        cmdItem.command_type = cmd->command_type;

        int *tracked_index = NULL;
        switch (cmd->command_id) {
            case KM_MOVE:
                tracked_index = &g_command_tracker.move_index;
                break;
            case KM_WHEEL:
                tracked_index = &g_command_tracker.wheel_index;
                break;
            default:
                break;
        }

        // If a command is already in the queue for this ID, overwrite it
        if (tracked_index && *tracked_index != -1) {
            int idx = *tracked_index;
            command_queue[idx] = cmdItem;
            return;
        }
        // Otherwise, enqueue normally and remember index
        if (tracked_index) {
            enqueue_command(&cmdItem, tracked_index);
            return;
        }
    }

    // Normal enqueue if not overwritable or no existing
    enqueue_command(&cmdItem, NULL);
}

//
// Actual command processing logic
//
void process_km_command(const uint8_t *frame_data, size_t frameSize){


    // Find an active endpoint
    EndpointDescriptor *matched_endpoint = NULL;
    for (int i = 0; i < MAX_MICE; i++) {
        if (atomic_load(&g_mice[i].in_use) && g_mice[i].ep_desc != NULL) {
            matched_endpoint = g_mice[i].ep_desc;
            break;
        }
    }
    if (!matched_endpoint) {
        return;
    }

    // Find which command alias was matched
    const CommandAlias *cmd = NULL;
    size_t matched_length = 0;
    cmd = find_command_alias(frame_data, frameSize, &matched_length);
    if (!cmd) {
        return;
    }

    const uint8_t *original_frame_data = frame_data;
    uint16_t original_frameSize  = frameSize;
    frame_data += matched_length;
    frameSize  -= matched_length;

    // Dispatch
    switch (cmd->command_type) {
        case COMMAND_TYPE_BUTTON:
            switch (cmd->command_id) {
                case KM_CLICK:
                    sendMessage0(original_frame_data, original_frameSize, false);
                    km_click_command(matched_endpoint, frame_data, frameSize - 1);

                    break;

                case SET_KM_LOCK:
                    sendMessage0(original_frame_data, original_frameSize, false);
                    km_lock(matched_endpoint, frame_data, frameSize, cmd->button_enum);
                    break;

                case GET_KM_LOCK:
                    km_get_lock_status(matched_endpoint, cmd->button_enum,
                                       cmd->alias, cmd->alias_length);

                    break;

                case KM_DOWN:
                    safe_km_button(matched_endpoint, frame_data, frameSize,
                                   cmd->button_enum);

                    break;

                case KM_GET_BUTTON_STATUS:
                    km_get_button_status(matched_endpoint, cmd->button_enum,
                                         cmd->alias, cmd->alias_length);

                    break;

                case SET_CATCH:
                    sendMessage0(original_frame_data, original_frameSize, false);
                    km_set_catch(matched_endpoint, frame_data, frameSize, cmd->button_enum);

                    break;

                case GET_CATCH:
                    km_get_catch(matched_endpoint, cmd->button_enum,
                                 cmd->alias, cmd->alias_length);

                    break;

                default:
                    break;
            }
            break;

        case COMMAND_TYPE_AXIS:
            switch (cmd->command_id) {
                case SET_AXIS_LOCK:
                    sendMessage0(original_frame_data, original_frameSize, false);
                    km_set_axis_lock(matched_endpoint, frame_data, frameSize,
                                     cmd->axis_lock_enum);
                    break;

                case GET_AXIS_LOCK:
                    km_get_axis_lock_status(matched_endpoint, cmd->axis_lock_enum,
                                            cmd->alias, cmd->alias_length);

                    break;

                default:
                    break;
            }
            break;

        case COMMAND_TYPE_GLOBAL:
            switch (cmd->command_id) {
                case KM_MOVE:
                    sendMessage0(original_frame_data, original_frameSize, false);
                    km_move_command(matched_endpoint, frame_data, frameSize - 1);
                    break;

                case KM_WHEEL:
                    sendMessage0(original_frame_data, original_frameSize, false);
                    km_wheel_command(matched_endpoint, frame_data, frameSize - 1);
                    break;

                default:
                    break;
            }
            break;

        case COMMAND_TYPE_RESPONSE:
            switch (cmd->command_id) {
                case KM_VERSION:
                    km_version(original_frame_data, original_frameSize);
                    break;

                default:
                    break;
            }
            break;

        default:
            break;
    }
}

//
// ----- Helpers & subcommands -----
//

const CommandAlias *find_command_alias(const uint8_t *data, size_t data_len, size_t *matched_length) {
    if (!data || data_len == 0) {
        return NULL;
    }

    for (int i = 0; command_aliases[i].alias != NULL; ++i) {
        size_t alias_len = command_aliases[i].alias_length;
        if (alias_len > data_len) {
            continue;
        }
        if (memcmp(data, command_aliases[i].alias, alias_len) == 0) {
            if (matched_length) {
                *matched_length = alias_len;
            }
            return &command_aliases[i];
        }
    }
    return NULL;
}

const char* get_button_name(MouseButtons button_enum) {
    switch (button_enum) {
        case BUTTON_LEFT:   return "left";
        case BUTTON_RIGHT:  return "right";
        case BUTTON_MIDDLE: return "middle";
        case BUTTON_SIDE1:  return "ms1";
        case BUTTON_SIDE2:  return "ms2";
        default:            return "unknown_button";
    }
}

const char* catch_alias_for_button(MouseButtons button) {
    switch(button) {
        case BUTTON_LEFT:   return "catch_ml()";
        case BUTTON_RIGHT:  return "catch_mr()";
        case BUTTON_MIDDLE: return "catch_mm()";
        case BUTTON_SIDE1:  return "catch_ms1()";
        case BUTTON_SIDE2:  return "catch_ms2()";
        default:            return "catch_unknown()";
    }
}

const char* click_alias_for_button(MouseButtons button) {
    static char alias_buffer[32];
    snprintf(alias_buffer, sizeof(alias_buffer), "click(%d)", button);
    return alias_buffer;
}

void km_version(const uint8_t *data, uint16_t length) {
    const uint8_t welcome_text[] = { 'M', 'A', 'K', 'C', 'U' }; 
    uint16_t welcome_size = (uint16_t)sizeof(welcome_text);
    sendMessage0(welcome_text, welcome_size, false);
}

int parse_raw_integer(const uint8_t *data, size_t length) {
    int value = 0;
    for (size_t i = 0; i < length; ++i) {
        if (data[i] < '0' || data[i] > '9') {
            break; 
        }
        value = value * 10 + (data[i] - '0');
    }
    return value;
}

void km_get_button_status(EndpointDescriptor *endpoint, MouseButtons button_enum,
                          const char *cmd_alias, size_t alias_length) {
    if (!endpoint || !endpoint->mouse_report_data) {
        return;
    }
    if (button_enum < BUTTON_LEFT || button_enum > BUTTON_MAX) {
        return;
    }

    uint16_t button_index = button_enum - 1;
    bool state        = endpoint->mouse_report_data->button_states[button_index];
    bool cached_state = endpoint->mouse_report_data->cached_button_states[button_index];

    uint8_t combined_status = (cached_state ? 1 : 0) | (state ? 2 : 0);
    char response_state = '0' + combined_status;

    if (alias_length + 2 > 32) {
        return;
    }

    char formatted_message[32];
    memcpy(formatted_message, cmd_alias, alias_length);
    formatted_message[alias_length]     = '\n';
    formatted_message[alias_length + 1] = response_state;
    size_t formatted_length = alias_length + 2;

    sendMessage0((uint8_t *)formatted_message, (uint16_t)formatted_length, false);
}

void km_send_button_states(const char *button_name, uint8_t status) {
    char formatted_message[32];
    int len = snprintf(formatted_message, sizeof(formatted_message),
                       "%s(%d)", button_name, status);

    if (len > 0 && len < (int)sizeof(formatted_message)) {
        sendMessage0((uint8_t *)formatted_message, (uint16_t)len, false);
    }
}

void km_move_command(EndpointDescriptor *endpoint, const uint8_t *params, size_t len) {
    if (len < 3) {
        return;
    }

    int16_t x = 0, y = 0;
    size_t comma_index = (size_t)-1;

    for (size_t i = 0; i < len; i++) {
        if (params[i] == ',') {
            comma_index = i;
            break;
        }
    }
    if (comma_index == (size_t)-1 || comma_index == 0 || comma_index >= len - 1) {
        return;
    }

    x = parse_signed_int(params, 0, comma_index);
    y = parse_signed_int(params, comma_index + 1, len);

    write_pending_move(endpoint, x, y);
}

void km_wheel_command(EndpointDescriptor *endpoint, const uint8_t *params, size_t len) {
    if (len < 1) {
        return;
    }

    int8_t wheel_value = (int8_t)parse_signed_int(params, 0, len);
    write_pending_wheel_move(endpoint, wheel_value);
}

void km_lock(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, MouseButtons button_enum) {
    if (!buffer || !endpoint || !endpoint->mouse_report_data || len < 1) {
        return;
    }
    if (button_enum < BUTTON_LEFT || button_enum > MAX_BUTTONS) {
        return;
    }

    uint8_t lock_state_char = buffer[0];
    if (lock_state_char != '0' && lock_state_char != '1') {
        return;
    }

    uint8_t lock_state = lock_state_char - '0';
    set_button_lock(endpoint, button_enum, lock_state);
}

void km_set_axis_lock(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, AxisLocks axis_lock_enum) {
    if (!buffer || len < 1) {
        return;
    }

    uint8_t lock_state_char = buffer[0];
    if (lock_state_char != '1' && lock_state_char != '0') {
        return;
    }
    bool lock_state = (lock_state_char == '1');

    if (axis_lock_enum == AXIS_LOCK_MX) {
        set_axis_lock_x(endpoint, lock_state);
    } else if (axis_lock_enum == AXIS_LOCK_MY) {
        set_axis_lock_y(endpoint, lock_state);
    }
}

void km_get_lock_status(EndpointDescriptor *endpoint, MouseButtons button_enum,
                        const char *cmd_alias, size_t alias_length) {
    if (!endpoint || !endpoint->mouse_report_data) {
        return;
    }
    if (button_enum < BUTTON_LEFT || button_enum > BUTTON_SIDE2) {
        return;
    }

    bool lock_state = get_button_lock_state(endpoint, button_enum);

    char formatted_message[32];
    if (alias_length + 2 > sizeof(formatted_message)) {
        return;
    }

    memcpy(formatted_message, cmd_alias, alias_length);
    formatted_message[alias_length]     = '\n';
    formatted_message[alias_length + 1] = lock_state ? '1' : '0';

    size_t formatted_length = alias_length + 2;
    sendMessage0((uint8_t *)formatted_message, (uint16_t)formatted_length, false);
}

void km_get_axis_lock_status(EndpointDescriptor *endpoint, AxisLocks axis_lock_enum,
                             const char *cmd_alias, size_t alias_length) {
    if (!endpoint) {
        return;
    }

    bool lock_state = false;
    if (axis_lock_enum == AXIS_LOCK_MX) {
        lock_state = get_axis_lock_x(endpoint);
    } else if (axis_lock_enum == AXIS_LOCK_MY) {
        lock_state = get_axis_lock_y(endpoint);
    } else {
        return;
    }

    char formatted_message[32];
    if (alias_length + 2 > sizeof(formatted_message)) {
        return;
    }

    memcpy(formatted_message, cmd_alias, alias_length);
    formatted_message[alias_length]     = '\n';
    formatted_message[alias_length + 1] = lock_state ? '1' : '0';

    size_t formatted_length = alias_length + 2;
    sendMessage0((uint8_t *)formatted_message, (uint16_t)formatted_length, false);
}

void km_send_lock_status(const char *name, uint8_t status, const char *cmd_alias) {
    if (status > 1) {
        return;
    }

    char formatted_message[32];
    int len = snprintf(formatted_message, sizeof(formatted_message),
                       "%s(%d)", name, status);
    
    if (len > 0 && len < (int)sizeof(formatted_message)) {
        sendMessage0((uint8_t *)formatted_message, (uint16_t)len, false);
    }
}

void km_set_catch(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, MouseButtons button_enum) {
    if (!endpoint || !endpoint->mouse_report_data) {
        return;
    }
    if (!buffer || len < 1) {
        return;
    }

    uint8_t state_char = buffer[0];
    if (state_char != '0' && state_char != '1') {
        return;
    }
    bool enable = (state_char == '1');

    MouseReportData *mouse_data = endpoint->mouse_report_data;
    int adjusted_index = button_enum - 1;
    if (adjusted_index < 0 || adjusted_index >= MAX_BUTTONS) {
        return;
    }

    mouse_data->catch_button_states[adjusted_index] = enable ? 1 : 0;
}

void km_get_catch(EndpointDescriptor *endpoint, MouseButtons button_enum,
                  const char *cmd_alias, size_t alias_length) {
    if (!endpoint || !endpoint->mouse_report_data) {
        return;
    }

    MouseReportData *mouse_data = endpoint->mouse_report_data;
    int adjusted_index = button_enum - 1;
    if (adjusted_index < 0 || adjusted_index >= MAX_BUTTONS) {
        return;
    }

    bool is_catching = (mouse_data->catch_button_states[adjusted_index] != 0);

    char formatted_message[32];
    if (alias_length + 2 > sizeof(formatted_message)) {
        return;
    }

    memcpy(formatted_message, cmd_alias, alias_length);
    formatted_message[alias_length]     = '\n';
    formatted_message[alias_length + 1] = is_catching ? '1' : '0';

    sendMessage0((uint8_t *)formatted_message, (uint16_t)(alias_length + 2), false);
}

void km_get_all_catches(EndpointDescriptor *endpoint) {
    static uint8_t previous_button_states[MAX_BUTTONS] = {0};

    if (!endpoint || !endpoint->mouse_report_data) {
        return;
    }

    MouseReportData *mouse_data = endpoint->mouse_report_data;

    for (MouseButtons btn = BUTTON_LEFT; btn <= BUTTON_MAX; ++btn) {
        int adjusted_index = btn - 1;
        if (adjusted_index < 0 || adjusted_index >= MAX_BUTTONS) {
            continue;
        }

        if (mouse_data->catch_button_states[adjusted_index] == 0) {
            continue;
        }

        uint8_t current_state = mouse_data->actual_button_states[adjusted_index];
        if (current_state == previous_button_states[adjusted_index]) {
            continue;
        }

        previous_button_states[adjusted_index] = current_state;
        const char *alias = catch_alias_for_button(btn);

        char formatted_message[64];
        int alias_len = snprintf(formatted_message, sizeof(formatted_message),
                                 "%s\n%c", alias, current_state ? '1' : '0');
        if (alias_len <= 0 || (size_t)alias_len >= sizeof(formatted_message)) {
            continue;
        }

        sendMessage0((uint8_t *)formatted_message, (uint16_t)(alias_len), false);
    }
}

void km_click_command(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len) {
    if (!buffer || len == 0) {
        return;
    }

    int button    = 0;
    int num_clicks = 1; // default 1

    int parsed = sscanf((const char *)buffer, "%d,%d", &button, &num_clicks);
    if (parsed < 1) {
        return;
    }

    if (button < BUTTON_LEFT || button > MAX_BUTTONS) {
        return;
    }

    ClickContext *ctx = NULL;
    for (int i = 0; i < MAX_CLICK_TASKS; i++) {
        if (!click_contexts[i].in_use) {
            ctx = &click_contexts[i];
            break;
        }
    }
    if (!ctx) {
        return;
    }

    ctx->endpoint         = endpoint;
    ctx->button_enum      = (MouseButtons)button;
    ctx->remaining_clicks = num_clicks;
    ctx->in_use           = true;

    if (ctx->task_handle != NULL) {
        xTaskNotifyGive(ctx->task_handle);
    }
}

void initialize_km_click_() {
    // Create the mutex
    km_button_semaphore = xSemaphoreCreateMutex();
    if (km_button_semaphore == NULL) {
        return;
    }

    for (int i = 0; i < MAX_CLICK_TASKS; i++) {
        click_contexts[i].in_use      = false;
        click_contexts[i].task_handle = NULL;

        BaseType_t result = xTaskCreate(
            km_click_task, 
            "ClickTask", 
            5096,
            &click_contexts[i],
            tskIDLE_PRIORITY + 1,
            &click_contexts[i].task_handle
        );
        if (result != pdPASS) {
            continue;
        }
    }
}

void km_click_task(void *param) {
    ClickContext *ctx = (ClickContext *)param;

    while (1) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        if (!ctx->in_use) {
            continue;
        }

        // Retrieve endpoint and endpoint number once for use in this notification cycle
        EndpointDescriptor *ep = ctx->endpoint;
        uint8_t ep_num = 0;
        if (ep && ep->in_endpoint != 0) {
            ep_num = ep->in_endpoint;
        }

        suppress_send_state = true;

        for (int i = 0; i < ctx->remaining_clicks; ++i) {
            vTaskDelay(pdMS_TO_TICKS(1));

            char state_buffer[2] = "1";
            if (xSemaphoreTake(km_button_semaphore, portMAX_DELAY) == pdTRUE) {
                km_button(ep, (const uint8_t *)state_buffer, 1, ctx->button_enum);
                if (ep_num != 0) {
                    commit_frame_changes_with_cached_frame(ep_num, ep);
                }
                xSemaphoreGive(km_button_semaphore);
            }

            vTaskDelay(1);

            snprintf(state_buffer, sizeof(state_buffer), "0");
            if (xSemaphoreTake(km_button_semaphore, portMAX_DELAY) == pdTRUE) {
                km_button(ep, (const uint8_t *)state_buffer, 1, ctx->button_enum);
                if (ep_num != 0) {
                    commit_frame_changes_with_cached_frame(ep_num, ep);
                }
                xSemaphoreGive(km_button_semaphore);
            }

            if (i < ctx->remaining_clicks - 1) {
                vTaskDelay(pdMS_TO_TICKS(1));
            }
        }

        suppress_send_state = false;
        ctx->in_use         = false;
    }
}


bool get_button_lock_state(EndpointDescriptor *endpoint, MouseButtons button_enum) {
    if (button_enum < BUTTON_LEFT || button_enum > BUTTON_SIDE2) {
        return false;
    }
    uint16_t button_index = button_enum - 1; 
    return endpoint->mouse_report_data->button_locks[button_index];
}

bool get_axis_lock_x(EndpointDescriptor *endpoint) {
    return endpoint->mouse_report_data->axis_lock_x;
}

bool get_axis_lock_y(EndpointDescriptor *endpoint) {
    return endpoint->mouse_report_data->axis_lock_y;
}

void safe_km_button(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, MouseButtons button_enum) {
    if (xSemaphoreTake(km_button_semaphore, portMAX_DELAY) == pdTRUE) {
        km_button(endpoint, buffer, len, button_enum);
        xSemaphoreGive(km_button_semaphore);
    }
}

void km_button(EndpointDescriptor *endpoint, const uint8_t *buffer, size_t len, MouseButtons button_enum) {
    if (!buffer || len < 1) {
        return;
    }
    uint8_t state_char = buffer[0];
    if (state_char != '1' && state_char != '0') {
        return;
    }

    bool state = (state_char == '1');
    set_button_state(endpoint, button_enum, state);

    const char *button_name = "UNKNOWN";
    if (button_enum >= BUTTON_LEFT && button_enum <= MAX_BUTTONS) {
        button_name = get_button_name(button_enum);
    }

    if (!suppress_send_state) {
        km_send_button_states(button_name, state ? 1 : 0);
    }

    if (!state) {
        clear_button_in_last_cached_frame(endpoint, button_enum);
    }

}

inline int16_t parse_signed_int(const uint8_t *buffer, size_t start, size_t end) {
    int16_t value  = 0;
    bool negative  = false;

    if (buffer[start] == '-') {
        negative = true;
        start++;
    }

    for (size_t i = start; i < end; i++) {
        if (buffer[i] < '0' || buffer[i] > '9') {
            return 0;
        }
        value = value * 10 + (buffer[i] - '0');
    }

    return negative ? -value : value;
}

