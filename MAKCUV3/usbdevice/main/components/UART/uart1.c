#include "uart_.h"
#include "usb_dev.h"
#include <stdio.h>
#include <inttypes.h>
#include <string.h>
#include <stdint.h>

// ==================================================
// UART1 - USB/Protocol Code Section
// ==================================================
//#define DEBUG 

static const char *UART1_TAG = "uart_events";

USB_MEM_ALIGNX uart_protocol_response_t g_uart_response;

static QueueHandle_t uart1_queue;
static SemaphoreHandle_t uart1_rxsem;
static SemaphoreHandle_t uart1_mutex;
static QueueHandle_t hid_parse_queue;

SemaphoreHandle_t usb_disconnect_sem = NULL;
#define HID_DATA_QUEUE_SIZE 50
static QueueHandle_t hid_processing_queue;

// Global flag to indicate USB connection status
static volatile bool is_connected = false;

volatile bool hid_ready = false;

// Function prototypes
static void uart_event_task(void *pvParameters);
static void hid_parse_task(void *pvParameters);
static void hid_data_processing_task(void *pvParameters);
static void usbd_event_handler(uint8_t busid, uint8_t event);
static void usb_connect_poll_task(void *pvParameters);
extern const struct usb_descriptor usb_descriptor;

// Helper functions for handling UART responses
static void handle_usb_connect_response(uart_protocol_response_t *response);
static void handle_usb_setup_response(uart_protocol_response_t *response);
static void handle_usb_hid_data_response(uart_protocol_response_t *response);
static void handle_hid_ready_response(uart_protocol_response_t *response);
static void handle_usb_set_serial_response(uart_protocol_response_t *response);
extern void handle_endpoint_transfer_mouse(const struct usb_hiddev_request *req, EndpointDescriptor *ep);
extern void handle_endpoint_keyboard(const struct usb_hiddev_request *req, EndpointDescriptor *ep);


// Task: Poll USB connection status and manage USB stack
static void usb_connect_poll_task(void *pvParameters) {
    uint8_t command = UART_COMMAND_USB_CONNECT;
    uint8_t txbuf[1] = {0};
    uint8_t rxbuf[1];
    uint32_t rxlen;

#ifdef DEBUG
    ESP_LOGI(UART1_TAG, "Starting USB connect/disconnect poll task.");
#endif

    while (1) {
        // Check for disconnect request (e.g., after serial number set)
        if (usb_disconnect_sem != NULL && xSemaphoreTake(usb_disconnect_sem, 0) == pdTRUE) {
            if (is_connected) {
#ifdef DEBUG
                ESP_LOGI(UART1_TAG, "Received disconnect request, deinitializing USB stack");
#endif
                is_connected = false;
                usbd_deinitialize(0);
                usb_hiddev_reset(); // Clear any HID state
                vTaskDelay(pdMS_TO_TICKS(200)); // Wait for host to detect disconnect
                // Reinitialize immediately
                int init_ret = usbd_initialize(0, ESP_USBH_BASE, usbd_event_handler);
                if (init_ret == 0) {
                    is_connected = true;
#ifdef DEBUG
                    ESP_LOGI(UART1_TAG, "USB stack reinitialized for re-enumeration");
#endif
                } else {
#ifdef DEBUG
                    ESP_LOGW(UART1_TAG, "USB reinitialization failed: %d", init_ret);
#endif
                }
            }
            continue; // Skip regular polling this cycle
        }

        if (!is_connected) {
            // Poll for connection
#ifdef DEBUG
            ESP_LOGI(UART1_TAG, "Polling for USB connection...");
#endif
            int ret = uart_protocol_send_recv(command, txbuf, 0, rxbuf, &rxlen);
            if (ret == 0 && rxlen == 1 && rxbuf[0] == 0x00) {
                is_connected = true;
#ifdef DEBUG
                ESP_LOGI(UART1_TAG, "USB connection detected, initializing USB device stack.");
#endif
                int init_ret = usbd_initialize(0, ESP_USBH_BASE, usbd_event_handler);
                if (init_ret != 0) {
#ifdef DEBUG
                    ESP_LOGW(UART1_TAG, "USB initialization failed: %d", init_ret);
#endif
                    is_connected = false;
                }
            } else {
                if (ret == -1) {
#ifdef DEBUG
                    ESP_LOGW(UART1_TAG, "USB connect poll timed out.");
#endif
                } else if (ret == -2) {
#ifdef DEBUG
                    ESP_LOGW(UART1_TAG, "USB connect poll failed (response: 0x%02x).", rxbuf[0]);
#endif
                } else {
#ifdef DEBUG
                    ESP_LOGW(UART1_TAG, "Unexpected response: ret=%d, rxlen=%" PRIu32 ", data=0x%02x", ret, rxlen, rxbuf[0]);
#endif
                }
            }
        } else {
            // Poll for disconnection
#ifdef DEBUG
            ESP_LOGI(UART1_TAG, "Polling for USB disconnection...");
#endif
            int ret = uart_protocol_send_recv(command, txbuf, 0, rxbuf, &rxlen);
            if (ret != 0 || rxlen != 1 || rxbuf[0] != 0x00) {
                is_connected = false;
#ifdef DEBUG
                ESP_LOGI(UART1_TAG, "USB disconnection detected, deinitializing USB device stack.");
#endif
                usbd_deinitialize(0);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(500)); // Poll every 1 second
    }

    vTaskDelete(NULL);
}

// Helper function: Handle USB connect response
static void handle_usb_connect_response(uart_protocol_response_t *response)
{
    if (response->len == 0) {
#ifdef DEBUG
        ESP_LOGW(UART1_TAG, "No response received within timeout: assuming host missing, USB disconnected.");
#endif
        is_connected = false;
    }
    else if (response->len == 1) {
        if (response->data[0] == 0x00) {
            is_connected = true;
#ifdef DEBUG
            ESP_LOGI(UART1_TAG, "UART_COMMAND_USB_CONNECT handled: USB connected.");
#endif
        } else {
            is_connected = false;
#ifdef DEBUG
            ESP_LOGW(UART1_TAG, "UART_COMMAND_USB_CONNECT failed: response 0x%02x", response->data[0]);
#endif
        }
    } else {
        is_connected = false;
#ifdef DEBUG
        ESP_LOGW(UART1_TAG, "UART_COMMAND_USB_CONNECT invalid response length: %d", response->len);
#endif
    }
    xSemaphoreGive(uart1_rxsem);
}

// Helper function: Handle USB setup response
static void handle_usb_setup_response(uart_protocol_response_t *response)
{
    xSemaphoreGive(uart1_rxsem);
}

// Helper function: Handle USB HID data response
static void handle_usb_hid_data_response(uart_protocol_response_t *response)
{
    struct usb_hiddev_request *request = (struct usb_hiddev_request *)response->data;
    int i;
    for (i = 0; i < MAX_ENDPOINTS; i++) {
        if (endpoint_descriptors[i].in_endpoint == request->ep_addr) {
            break;
        }
    }
    if (i == MAX_ENDPOINTS || !endpoint_descriptors[i].has_parsed) {
#ifdef DEBUG
        ESP_LOGI(UART1_TAG, "Endpoint 0x%02X not parsed; len %d; sending directly to HID data queue", 
                 request->ep_addr, request->len);
#endif
        usb_hiddev_write(request);
    } else {
        EndpointDescriptor *ep = &endpoint_descriptors[i];
        if (ep->is_mouse && ep->has_report_id && request->len > 0) {
            uint8_t report_id = request->data[0];
            if (report_id == ep->mouse_report_data->mouse_report_id) {
#ifdef DEBUG
                ESP_LOGD(UART1_TAG, "Mouse report ID 0x%02X for ep 0x%02X; sending to HID processing queue", 
                         report_id, request->ep_addr);
#endif
                xQueueSend(hid_processing_queue, request, portMAX_DELAY);
            } else {
#ifdef DEBUG
                ESP_LOGD(UART1_TAG, "Non-mouse report ID 0x%02X for mouse ep 0x%02X; sending directly to HID data queue", 
                         report_id, request->ep_addr);
#endif
                usb_hiddev_write(request);
            }
        } else if (ep->is_keyboard && ep->has_report_id && request->len > 0) {
            uint8_t report_id = request->data[0];
            if (ep->keyboard_report_data && report_id == ep->report_id) {
#ifdef DEBUG
                ESP_LOGD(UART1_TAG, "Keyboard report ID 0x%02X for ep 0x%02X; sending to HID processing queue", 
                         report_id, request->ep_addr);
#endif
                xQueueSend(hid_processing_queue, request, portMAX_DELAY);
            } else {
#ifdef DEBUG
                ESP_LOGD(UART1_TAG, "Non-keyboard report ID 0x%02X for keyboard ep 0x%02X; sending directly to HID data queue", 
                         report_id, request->ep_addr);
#endif
                usb_hiddev_write(request);
            }
        } else {
#ifdef DEBUG
            ESP_LOGD(UART1_TAG, "Endpoint 0x%02X parsed (mouse=%d, keyboard=%d, report_id=%d); sending to HID processing queue", 
                     request->ep_addr, ep->is_mouse, ep->is_keyboard, ep->has_report_id);
#endif
            xQueueSend(hid_processing_queue, request, portMAX_DELAY);
        }
    }
}

// Helper function: Handle HID ready response
static void handle_hid_ready_response(uart_protocol_response_t *response)
{
    if (response->len == 1 && response->data[0] == 0x00) {
#ifdef DEBUG
        ESP_LOGI(UART1_TAG, "Received HID ready acknowledgment from host");
#endif
    } else {
#ifdef DEBUG
        ESP_LOGW(UART1_TAG, "Unexpected HID ready response: len=%d, data=0x%02x", response->len, response->data[0]);
#endif
    }
    xSemaphoreGive(uart1_rxsem);
}

static void handle_usb_set_serial_response(uart_protocol_response_t *response)
{
    xSemaphoreGive(uart1_rxsem);
}

// Main UART protocol response handler
static void uart_protocol_handle(uart_protocol_response_t *response)
{
    switch (response->command) {
        case UART_COMMAND_USB_CONNECT:
            handle_usb_connect_response(response);
            break;
        case UART_COMMAND_USB_SETUP:
            handle_usb_setup_response(response);
            break;
        case UART_COMMAND_USB_HID_DATA:
            handle_usb_hid_data_response(response);
            break;
        case UART_COMMAND_HID_READY:
            handle_hid_ready_response(response);
            break;
        case UART_COMMAND_USB_SET_SERIAL:
            handle_usb_set_serial_response(response);
            break;
        default:
            xSemaphoreGive(uart1_rxsem);
            break;
    }
}

// New function: Set or reset USB serial number over UART1
int uart_set_usb_serial(const char *serial_number) {
    uint8_t command = UART_COMMAND_USB_SET_SERIAL;
    uint8_t rxbuf[1];       // Expecting 1 byte response
    uint32_t rxlen;
    size_t txlen = 0;
    uint8_t *txbuf = NULL;
    int ret;

    if (serial_number && serial_number[0] != '\0') {
        txlen = strlen(serial_number);
        txbuf = (uint8_t *)serial_number;
    } else {
        txlen = 0;
        txbuf = NULL;
    }

    ret = uart_protocol_send_recv(command, txbuf, txlen, rxbuf, &rxlen);
    if (ret == 0 && rxlen == 1 && rxbuf[0] == 0x00) {
        // Success: Signal disconnect for re-enumeration
        if (usb_disconnect_sem != NULL) {
            xSemaphoreGive(usb_disconnect_sem);
#ifdef DEBUG
            ESP_LOGI(UART1_TAG, "Serial number set successfully, signaling USB disconnect");
#endif
        }
        return 0; // Success
    } else {
        if (ret == -1) {
            return -1; // Timeout
        } else if (ret == -2 || (rxlen == 1 && rxbuf[0] == 0xff)) {
            return -2; // Failure
        } else {
            return -3; // Unexpected response
        }
    }
}

int uart_get_usb_serial(uint8_t *buf, size_t buf_len, size_t *outlen)
{
    uint8_t  cmd   = UART_COMMAND_USB_GET_SERIAL;   /* you already defined 0x1A */
    uint32_t rxl   = 0;
    int ret        = uart_protocol_send_recv(cmd, NULL, 0, buf, &rxl);

    if (ret == 0 && rxl && rxl < buf_len) {
        buf[rxl] = '\0'; // Still null-terminate for compatibility with string handling
        if (outlen) *outlen = rxl;
        return 0;           /* success */
    }
    return -1;              /* timeout / failure / no serial yet */
}

void initialize_all_commit_tasks(void)
{
    initialize_mouse_commit_task(); // For mouse
   // initialize_keyboard_commit_task(); //    unused for now
}


// UART1 Protocol Initialization
// MAKCU UART
int UART1_TX_PIN = 2;  
int UART1_RX_PIN = 1;  

// ETHERNET
//int UART1_TX_PIN = 40;  
//int UART1_RX_PIN = 41;  

void uart1_protocol_init(void)
{
    esp_log_level_set(UART1_TAG, ESP_LOG_INFO);

    uart_config_t uart_config = {
        .baud_rate = 5000000,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    uart_driver_install(EX_UART_NUM, UART_BUF_SIZE * 2, UART_BUF_SIZE * 2, 20, &uart1_queue, 0);
    uart_param_config(EX_UART_NUM, &uart_config);
    uart_set_pin(EX_UART_NUM, UART1_TX_PIN, UART1_RX_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);

    uart1_mutex = xSemaphoreCreateMutex();
    uart1_rxsem = xSemaphoreCreateCounting(1, 0);

    usb_disconnect_sem = xSemaphoreCreateBinary();

    xTaskCreate(uart_event_task, "uart_event_task", 4096, NULL, 8, NULL);

    hid_parse_queue = xQueueCreate(10, sizeof(HidParseMessage));
    if (hid_parse_queue == NULL) {
#ifdef DEBUG
        ESP_LOGI(UART1_TAG, "Failed to create HID parse queue");
#endif
    }

    hid_processing_queue = xQueueCreate(HID_DATA_QUEUE_SIZE, sizeof(struct usb_hiddev_request));
    if (hid_processing_queue == NULL) {
#ifdef DEBUG
        ESP_LOGE(UART1_TAG, "Failed to create HID processing queue");
#endif
    }
#ifdef DEBUG
    ESP_LOGI(UART1_TAG, "HID processing queue created with size %d", HID_DATA_QUEUE_SIZE);
#endif
    xTaskCreate(hid_data_processing_task, "hid_data_processing", 4096, NULL, 7, NULL);
    xTaskCreate(hid_parse_task, "hid_parse_task", 4096, NULL, 3, NULL); // Ensure task is created

    usbd_desc_register(0, &usb_descriptor);
    usb_hiddev_init();

    is_connected = false;
    xTaskCreate(usb_connect_poll_task, "usb_connect_poll_task", 4096, NULL, 4, NULL);
    initialize_all_commit_tasks();

}

// UART Event Task: Process incoming UART events and frame data
static void uart_event_task(void *pvParameters)
{
    uart_event_t event;
    size_t buffered_size;
    uint8_t data;
    size_t state = UART_STATE_IDLE;
    size_t len = 0;
    size_t offset = 0;
    uint8_t *p;

    for (;;) {
        if (xQueueReceive(uart1_queue, (void *)&event, portMAX_DELAY)) {
            switch (event.type) {
                case UART_DATA:
                    while (event.size > 0) {
                        uart_read_bytes(EX_UART_NUM, &data, 1, portMAX_DELAY);
                        event.size--;
                        switch (state) {
                            case UART_STATE_IDLE:
                                if (data == 0x5a) {
                                    g_uart_response.start = data;
                                    state = UART_STATE_COMMAND;
                                }
                                break;
                            case UART_STATE_COMMAND:
                                g_uart_response.command = data;
                                state = UART_STATE_LEN_LOW;
                                break;
                            case UART_STATE_LEN_LOW:
                                len = data;
                                state = UART_STATE_LEN_HIGH;
                                break;
                            case UART_STATE_LEN_HIGH:
                                len |= (data << 8);
                                g_uart_response.len = len;
                                p = g_uart_response.data;
                                offset = 0;
                                state = (len == 0) ? UART_STATE_IDLE : UART_STATE_DATA;
                                if (len == 0) {
                                    uart_protocol_handle(&g_uart_response);
                                }
                                break;
                            case UART_STATE_DATA:
                                p[offset++] = data;
                                if (offset == len) {
                                    state = UART_STATE_IDLE;
                                    uart_protocol_handle(&g_uart_response);
                                } else if (offset > len) {
                                    state = UART_STATE_IDLE;
                                }
                                break;
                            default:
                                state = UART_STATE_IDLE;
                                break;
                        }
                    }
                    break;
                case UART_FIFO_OVF:
#ifdef DEBUG
                    ESP_LOGI(UART1_TAG, "hw fifo overflow");
#endif
                    uart_flush_input(EX_UART_NUM);
                    xQueueReset(uart1_queue);
                    break;
                case UART_BUFFER_FULL:
#ifdef DEBUG
                    ESP_LOGI(UART1_TAG, "ring buffer full");
#endif
                    uart_flush_input(EX_UART_NUM);
                    xQueueReset(uart1_queue);
                    break;
                case UART_BREAK:
#ifdef DEBUG
                    ESP_LOGI(UART1_TAG, "uart rx break");
#endif
                    break;
                case UART_PARITY_ERR:
#ifdef DEBUG
                    ESP_LOGI(UART1_TAG, "uart parity error");
#endif
                    break;
                case UART_FRAME_ERR:
#ifdef DEBUG
                    ESP_LOGI(UART1_TAG, "uart frame error");
#endif
                    break;
                case UART_PATTERN_DET:
                    uart_get_buffered_data_len(EX_UART_NUM, &buffered_size);
                    {
                        int pos = uart_pattern_pop_pos(EX_UART_NUM);
#ifdef DEBUG
                        ESP_LOGI(UART1_TAG, "[UART PATTERN DETECTED] pos: %d, buffered size: %d", pos, buffered_size);
#endif
                        if (pos == -1) {
                            uart_flush_input(EX_UART_NUM);
                        }
                    }
                    break;
                default:
#ifdef DEBUG
                    ESP_LOGI(UART1_TAG, "uart event type: %d", event.type);
#endif
                    break;
            }
        }
    }
    vTaskDelete(NULL);
}

// Descriptor Data and Callback Functions
uint8_t hid_report_descriptors[8][2048];
uint8_t config_descriptor[2048];

static const uint8_t *config_descriptor_callback(uint8_t speed)
{
    return config_descriptor;
}

void handle_config_desc(const uint8_t *data, size_t length)
{
#ifdef DEBUG
    ESP_LOGI(UART1_TAG, "Config Descriptor (len %d):", length);
    ESP_LOG_BUFFER_HEX(UART1_TAG, data, length);
#endif

    if (length < MIN_FULL_CONFIG_DESC_LENGTH) {
#ifdef DEBUG
        ESP_LOGI(UART1_TAG, "Short config descriptor (len %d) received; not updating full config info.", length);
#endif
        return;
    }

    if (device_info.config_desc_length >= MIN_FULL_CONFIG_DESC_LENGTH &&
        device_info.config_desc_length == length &&
        memcmp(device_info.config_desc, data, length) == 0) {
#ifdef DEBUG
        ESP_LOGD(UART1_TAG, "Duplicate full config descriptor received, skipping update.");
#endif
        return;
    }

    if (length > sizeof(device_info.config_desc)) {
        length = sizeof(device_info.config_desc);
    }
    memcpy(device_info.config_desc, data, length);
    device_info.config_desc_length = length;
    device_info.max_interfaces = data[4];

    size_t offset = 0;
    device_info.max_endpoints = 0;

    while (offset < length) {
        uint8_t descriptor_length = data[offset];
        uint8_t descriptor_type = data[offset + 1];

        if (descriptor_type == 0x04) {
            if (descriptor_length >= 8) {
                uint8_t bInterfaceNumber = data[offset + 2];
                uint8_t bInterfaceProtocol = data[offset + 7];
#ifdef DEBUG
                ESP_LOGD(UART1_TAG, "Interface Descriptor: bInterfaceNumber: %d, bInterfaceProtocol: %d",
                         bInterfaceNumber, bInterfaceProtocol);
#endif
                if (bInterfaceProtocol == 1) {
                    if (bInterfaceNumber < MAX_ENDPOINTS) {
                        endpoint_descriptors[bInterfaceNumber].is_boot_keyboard = true;
#ifdef DEBUG
                        ESP_LOGD(UART1_TAG, "Endpoint %d marked as boot keyboard.", bInterfaceNumber);
#endif
                    }
                }
            }
        }

        if (descriptor_type == ENDPOINT_DESCRIPTOR_TYPE) {
            uint8_t ep_addr = data[offset + 2];
            uint8_t ep_num = ep_addr & 0x0F;
            int found_index = -1;

            for (size_t j = 0; j < device_info.max_endpoints; j++) {
                uint8_t existing_ep_num = 0;
                if (endpoint_descriptors[j].in_endpoint != 0) {
                    existing_ep_num = endpoint_descriptors[j].in_endpoint & 0x0F;
                } else if (endpoint_descriptors[j].out_endpoint != 0) {
                    existing_ep_num = endpoint_descriptors[j].out_endpoint & 0x0F;
                }
                if (existing_ep_num == ep_num) {
                    found_index = j;
                    break;
                }
            }

            if (found_index == -1 && device_info.max_endpoints < MAX_ENDPOINTS) {
                found_index = device_info.max_endpoints;
                endpoint_descriptors[found_index].in_endpoint = 0;
                endpoint_descriptors[found_index].out_endpoint = 0;
                endpoint_descriptors[found_index].is_boot_keyboard = false;
                device_info.max_endpoints++;
            }

            if (found_index != -1) {
                if (ep_addr & 0x80) {
                    endpoint_descriptors[found_index].in_endpoint = ep_addr;
                } else {
                    endpoint_descriptors[found_index].out_endpoint = ep_addr;
                }
#ifdef DEBUG
                ESP_LOGI(UART1_TAG, "Endpoint %d updated: %s endpoint 0x%02X", found_index,
                         (ep_addr & 0x80) ? "IN" : "OUT", ep_addr);
#endif
            }
        }
        offset += descriptor_length;
    }
}

// Task: HID Parse Task (Process and parse HID report descriptors)
static void hid_parse_task(void *pvParameters)
{
    HidParseMessage msg;
    static int processed_endpoints = 0; // Persist count across iterations

    for (;;) {
        if (xQueueReceive(hid_parse_queue, &msg, portMAX_DELAY) == pdPASS) {
            handle_report_desc(&device_info, msg.endpoint, msg.data, msg.length);

            // Process endpoint (parse if mouse/keyboard, else skip)
            if (msg.endpoint->is_mouse || msg.endpoint->is_keyboard) {
                if (!parse_hid_report(msg.endpoint, msg.endpoint->report_desc, msg.endpoint->report_desc_length)) {
#ifdef DEBUG
                    ESP_LOGI(UART1_TAG, "Failed to parse HID report for endpoint 0x%02X", msg.endpoint->in_endpoint);
#endif
                } else {
#ifdef DEBUG
                    ESP_LOGI(UART1_TAG, "Successfully parsed HID report for endpoint 0x%02X", msg.endpoint->in_endpoint);
#endif
                }
            } else {
#ifdef DEBUG
                ESP_LOGI(UART1_TAG, "Endpoint 0x%02X is not a mouse or keyboard; skipping parse.", msg.endpoint->in_endpoint);
#endif
            }

            processed_endpoints = device_info.endpoint_count;

            // When all endpoints have been handled, send a ready signal
            if (processed_endpoints >= device_info.max_endpoints && device_info.max_endpoints > 0) {
#ifdef DEBUG
                ESP_LOGI(UART1_TAG, "All %d HID endpoints have been handled (parsed or skipped).", device_info.max_endpoints);
#endif
                send_hid_ready_signal();
                processed_endpoints = 0; // Reset for future re-processing
            }
        }
    }
}
// Helper: Process HID report descriptor for an endpoint
void handle_report_desc(DeviceInfo* device_info, EndpointDescriptor* endpoint, const uint8_t* data, size_t length)
{
    if (device_info == NULL || endpoint == NULL) {
        return;
    }

    // Dump the raw descriptor bytes straight from the incoming pointer
#ifdef DEBUG
    ESP_LOGI(UART1_TAG, "HID report desc for ep 0x%02X (len=%u):",
             endpoint->in_endpoint, (unsigned)length);
    ESP_LOG_BUFFER_HEX(UART1_TAG, data, length);
#endif

    // Copy into our local buffer (truncating if necessary) and record length
    size_t report_desc_length = length;
    if (report_desc_length > sizeof(endpoint->report_desc)) {
        report_desc_length = sizeof(endpoint->report_desc);
    }
    memcpy(endpoint->report_desc, data, report_desc_length);
    endpoint->report_desc_length = report_desc_length;

    // Detect mouse vs. keyboard
    bool is_mouse_device = false;
    bool is_keyboard_device = false;
    for (size_t i = 0; i + 3 < report_desc_length; i++) {
        if (endpoint->report_desc[i] == 0x05 &&
            endpoint->report_desc[i + 1] == 0x01) {
            if (endpoint->report_desc[i + 2] == 0x09 && endpoint->report_desc[i + 3] == 0x02) {
                is_mouse_device = true;
                break;
            }
            if (endpoint->report_desc[i + 2] == 0x09 && endpoint->report_desc[i + 3] == 0x06) {
                //is_keyboard_device = true;
                is_keyboard_device = false;
                break;
            }
        }
    }
    endpoint->is_mouse = is_mouse_device;
    endpoint->is_keyboard = is_keyboard_device;

#ifdef DEBUG
    ESP_LOGI(UART1_TAG, "Endpoint 0x%02X is_mouse = %s, is_keyboard = %s",
             endpoint->in_endpoint,
             is_mouse_device ? "true" : "false",
             is_keyboard_device ? "true" : "false");
#endif

    device_info->endpoint_count++;
}

// USB Descriptor registration and HID ready signal
const struct usb_descriptor usb_descriptor = {
    .device_descriptor_callback = NULL,
    .config_descriptor_callback = config_descriptor_callback,
    .device_quality_descriptor_callback = NULL,
    .string_descriptor_callback = NULL
};

void send_hid_ready_signal(void)
{
    uint8_t command = UART_COMMAND_HID_READY;
    uint8_t txbuf[1] = {0x00}; // Dummy data or status
    uint8_t rxbuf[1];          // Response buffer
    uint32_t rxlen;

#ifdef DEBUG
    ESP_LOGI(UART1_TAG, "Sending HID ready signal to host");
#endif
    int ret = uart_protocol_send_recv(command, txbuf, 1, rxbuf, &rxlen);
    if (ret == 0 && rxlen == 1 && rxbuf[0] == 0x00) {
        hid_ready = true;  // Set HID ready flag
#ifdef DEBUG
        ESP_LOGI(UART1_TAG, "HID ready signal confirmed by host, hid_ready set to true");
#endif
    } else {
        hid_ready = false;  // Ensure flag is cleared on failure
#ifdef DEBUG
        if (ret == -1) {
            ESP_LOGW(UART1_TAG, "HID ready signal send failed: timeout");
        } else if (ret == 0) {
            ESP_LOGW(UART1_TAG, "Unexpected HID ready response: len=%" PRIu32 ", data=0x%02x", rxlen, rxbuf[0]);
        } else {
            ESP_LOGW(UART1_TAG, "HID ready signal send failed: ret=%d", ret);
        }
#endif
    }
}

// USBD event handler callback function
static void usbd_event_handler(uint8_t busid, uint8_t event)
{
    switch (event) {
        case USBD_EVENT_RESET:
            break;
        case USBD_EVENT_CONFIGURED:
            usb_hiddev_reset();
            break;
        case USBD_EVENT_CONNECTED:
            break;
        case USBD_EVENT_DISCONNECTED:
            break;
        case USBD_EVENT_RESUME:
            break;
        case USBD_EVENT_SUSPEND:
            break;
        case USBD_EVENT_SET_REMOTE_WAKEUP:
        case USBD_EVENT_CLR_REMOTE_WAKEUP:
            break;
        default:
            break;
    }
}

static void hid_data_processing_task(void *argument) {
    struct usb_hiddev_request req;
    for (;;) {
        if (xQueueReceive(hid_processing_queue, &req, portMAX_DELAY) == pdTRUE) {
#ifdef DEBUG
            ESP_LOGI(UART1_TAG, "HID Processing Task: Endpoint 0x%02X, Data Length %d", req.ep_addr, req.len);
            ESP_LOG_BUFFER_HEX(UART1_TAG, req.data, req.len);
#endif

            EndpointDescriptor *ep = NULL;
            for (int i = 0; i < MAX_ENDPOINTS; i++) {
                if (endpoint_descriptors[i].in_endpoint == req.ep_addr) {
                    ep = &endpoint_descriptors[i];
                    break;
                }
            }

            if (ep == NULL || !ep->has_parsed) {
#ifdef DEBUG
                ESP_LOGI(UART1_TAG, "Endpoint 0x%02X not parsed; sending directly", req.ep_addr);
#endif
                usb_hiddev_write(&req);
                continue;
            }

#ifdef DEBUG
            ESP_LOGI(UART1_TAG, "Endpoint 0x%02X: has_report_id=%d, is_mouse=%d, is_keyboard=%d",
                     req.ep_addr, ep->has_report_id, ep->is_mouse, ep->is_keyboard);
#endif

            if (ep->has_report_id && req.len > 0 && req.data[0] != ep->report_id) {
#ifdef DEBUG
                ESP_LOGI(UART1_TAG, "Endpoint 0x%02X report ID mismatch: expected 0x%02X, got 0x%02X; sending directly",
                         req.ep_addr, ep->report_id, req.data[0]);
#endif
                usb_hiddev_write(&req);
                continue;
            }

#ifdef DEBUG
            if (!ep->has_report_id) {
                ESP_LOGI(UART1_TAG, "Endpoint 0x%02X has no report ID; processing report", req.ep_addr);
            }
#endif

            if (ep->is_mouse) {
#ifdef DEBUG
                ESP_LOGI(UART1_TAG, "Endpoint 0x%02X processing as mouse", req.ep_addr);
#endif
                handle_endpoint_transfer_mouse(&req, ep);
            } else if (ep->is_keyboard) {
#ifdef DEBUG
                ESP_LOGI(UART1_TAG, "Endpoint 0x%02X processing as keyboard", req.ep_addr);
#endif
                handle_endpoint_keyboard(&req, ep);
            } else {
#ifdef DEBUG
                ESP_LOGI(UART1_TAG, "Endpoint 0x%02X neither mouse nor keyboard; sending directly", req.ep_addr);
#endif
                usb_hiddev_write(&req);
            }
        }
    }
}

// UART protocol send/receive functions
int uart_protocol_send_recv(uint8_t command, uint8_t *txbuf, size_t txlen, uint8_t *rxbuf, uint32_t *rxlen)
{
    int ret = 0;
    uint8_t start = 0x5a;

    xSemaphoreTake(uart1_mutex, portMAX_DELAY);

    g_uart_response.len = 0;

    uart_write_bytes(EX_UART_NUM, (const char *)&start, 1);
    uart_write_bytes(EX_UART_NUM, (const char *)&command, 1);
    uart_write_bytes(EX_UART_NUM, (const char *)&txlen, 2);
    if (txbuf && txlen) {
        uart_write_bytes(EX_UART_NUM, (const char *)txbuf, txlen);
    }

    if (xSemaphoreTake(uart1_rxsem, pdMS_TO_TICKS(1000)) != pdPASS) {
        ret = -1;
        goto errout;
    }

    if (command == UART_COMMAND_USB_CONNECT) {
        if (g_uart_response.len < 1 || g_uart_response.data[0] == 0xff) {
            ret = -2;
            goto errout;
        }
    } else if (command == UART_COMMAND_USB_SETUP) {
        if (g_uart_response.len > 0 && g_uart_response.data[0] == 0xff) {
            ret = -2;
            goto errout;
        }
    } else if (command == UART_COMMAND_USB_SET_SERIAL) {
        if (g_uart_response.len < 1 || g_uart_response.data[0] == 0xff) {
            ret = -2;
            goto errout;
        }
    }

    if (rxbuf && rxlen) {
        memcpy(rxbuf, g_uart_response.data, g_uart_response.len);
        *rxlen = g_uart_response.len;
    }

errout:
    xSemaphoreGive(uart1_mutex);
    return ret;
}

int uart_protocol_send_recv_usb_req(struct usb_setup_packet *setup, uint8_t *txbuf, size_t txlen, uint8_t *rxbuf, uint32_t *rxlen)
{
    int ret = 0;
    uint8_t start = 0x5a;

    xSemaphoreTake(uart1_mutex, portMAX_DELAY);

    g_uart_response.len = 0;

    size_t total_len = txlen + sizeof(struct usb_setup_packet);
    uint8_t command = UART_COMMAND_USB_SETUP;

    uart_write_bytes(EX_UART_NUM, (const char *)&start, 1);
    uart_write_bytes(EX_UART_NUM, (const char *)&command, 1);
    uart_write_bytes(EX_UART_NUM, (const char *)&total_len, 2);
    uart_write_bytes(EX_UART_NUM, (const char *)setup, sizeof(struct usb_setup_packet));
    if (txbuf && txlen)
        uart_write_bytes(EX_UART_NUM, (const char *)txbuf, txlen);

    if (xSemaphoreTake(uart1_rxsem, pdMS_TO_TICKS(3000)) != pdPASS) {
        ret = -1;
        goto errout;
    }

    if (g_uart_response.len > 0 && g_uart_response.data[0] == 0xff) {
        ret = -2;
        goto errout;
    }

    if (rxbuf && rxlen) {
        memcpy(rxbuf, g_uart_response.data, g_uart_response.len);
        *rxlen = g_uart_response.len;
    }

errout:
    xSemaphoreGive(uart1_mutex);
    return ret;
}

// USBD UART request handler (processes setup packet descriptors)
bool usbd_uart_request_handler(uint8_t busid, struct usb_setup_packet *setup, uint8_t **data, uint32_t *len)
{
    int res;
    uint8_t type = HI_BYTE(setup->wValue);
    uint8_t intf_num = LO_BYTE(setup->wIndex);

    if ((setup->bmRequestType & USB_REQUEST_DIR_MASK) == USB_REQUEST_DIR_OUT) {
        res = uart_protocol_send_recv_usb_req(setup, *data, *len, NULL, NULL);
    } else {
        res = uart_protocol_send_recv_usb_req(setup, NULL, 0, *data, len);
    }

    if (res < 0) {
        return false;
    }

    if (setup->bmRequestType == 0x80 && setup->bRequest == USB_REQUEST_GET_DESCRIPTOR && setup->wValue == 0x0100) {
        (*data)[7] = 0x40;
    }

    if (setup->bmRequestType == 0x80 && setup->bRequest == USB_REQUEST_GET_DESCRIPTOR && setup->wValue == 0x0200) {
        memcpy(config_descriptor, *data, *len);
        handle_config_desc(*data, *len);
    }

    if (setup->bmRequestType == 0x81 && setup->bRequest == USB_REQUEST_GET_DESCRIPTOR && type == HID_DESCRIPTOR_TYPE_HID_REPORT) {
        memcpy(hid_report_descriptors[intf_num], *data, *len);
        if (intf_num < MAX_ENDPOINTS) {
            HidParseMessage msg;
            msg.endpoint = &endpoint_descriptors[intf_num];
            msg.data = hid_report_descriptors[intf_num];
            msg.length = *len;
            if (xQueueSend(hid_parse_queue, &msg, 0) != pdPASS) {
#ifdef DEBUG
                ESP_LOGI(UART1_TAG, "Failed to enqueue HID descriptor for endpoint 0x%02X", endpoint_descriptors[intf_num].in_endpoint);
#endif
            }
        }
    }

    return true;
}

bool is_usb_connected(void)
{
    return is_connected;
}


