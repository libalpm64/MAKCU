#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "usbd_core.h"
#include "usbd_hid.h"
#include <stdio.h>
#include <string.h>

#define MAX_INTERFACES 6
#define ESP_USBD_BASE 0x60080000
#define LOG_QUEUE_SIZE 10
#define LOG_MESSAGE_SIZE 128

const uint8_t usb_descriptor[] = {
0x12, 0x1, 0x0, 0x2, 0x0, 0x0, 0x0, 0x20, 0x6d, 0x4, 0x3f, 
0xc5, 0x1, 0x44, 0x1, 0x2, 0x0, 0x1, 0x9, 0x2, 0x54, 0x0, 0x3, 0x1, 0x4, 0xa0, 0x31, 
0x9, 0x4, 0x0, 0x0, 0x1, 0x3, 0x1, 0x1, 0x0, 0x9, 0x21, 0x11, 0x1, 0x0, 0x1, 0x22, 
0x3b, 0x0, 0x7, 0x5, 0x81, 0x3, 0xc, 0x0, 0x1, 0x9, 0x4, 0x1, 0x0, 0x1, 0x3, 0x1, 
0x2, 0x0, 0x9, 0x21, 0x11, 0x1, 0x0, 0x1, 0x22, 0x94, 0x0, 0x7, 0x5, 0x82, 0x3, 
0x20, 0x0, 0x1, 0x9, 0x4, 0x2, 0x0, 0x1, 0x3, 0x0, 0x0, 0x0, 0x9, 0x21, 0x11, 
0x1, 0x0, 0x1, 0x22, 0x62, 0x0, 0x7, 0x5, 0x83, 0x3, 0x20, 0x0, 0x1};

const uint8_t report_desc_1[] = {
0x1a, 0x3, 0x55, 0x0, 0x53, 0x0, 0x42, 0x0, 0x20, 0x0, 0x52, 0x0, 0x65, 0x0, 0x63, 
0x0, 0x65, 0x0, 0x69, 0x0, 0x76, 0x0, 0x65, 0x0, 0x72, 0x0, 0x5, 0x1, 0x9, 0x6, 0xa1, 
0x1, 0x5, 0x7, 0x19, 0xe0, 0x29, 0xe7, 0x15, 0x0, 0x25, 0x1, 0x75, 0x1, 0x95, 0x8, 
0x81, 0x2, 0x81, 0x3, 0x95, 0x5, 0x5, 0x8, 0x19, 0x1, 0x29, 0x5, 0x91, 0x2, 0x95, 
0x1, 0x75, 0x3, 0x91, 0x1, 0x95, 0xa, 0x75, 0x8, 0x15, 0x0, 0x26, 0xa4, 0x0, 0x5, 
0x7, 0x19, 0x0, 0x2a, 0xa4, 0x0, 0x81, 0x0, 0xc0};

const uint8_t report_desc_2[] = {
0x5, 0x1, 0x9, 0x2, 0xa1, 0x1, 0x85, 0x2, 0x9, 0x1, 0xa1, 0x0, 0x5, 0x9, 0x19, 
0x1, 0x29, 0x10, 0x15, 0x0, 0x25, 0x1, 0x95, 0x10, 0x75, 0x1, 0x81, 0x2, 0x5, 
0x1, 0x16, 0x1, 0x80, 0x26, 0xff, 0x7f, 0x75, 0x10, 0x95, 0x2, 0x9, 0x30, 0x9,
0x31, 0x81, 0x6, 0x15, 0x81, 0x25, 0x7f, 0x75, 0x8, 0x95, 0x1, 0x9, 0x38, 0x81, 
0x6, 0x5, 0xc, 0xa, 0x38, 0x2, 0x95, 0x1, 0x81, 0x6, 0xc0, 0xc0, 0x5, 0xc, 0x9,
0x1, 0xa1, 0x1, 0x85, 0x3, 0x75, 0x10, 0x95, 0x2, 0x15, 0x1, 0x26, 0xff, 0x2,
0x19, 0x1, 0x2a, 0xff, 0x2, 0x81, 0x0, 0xc0, 0x5, 0x1, 0x9, 0x80, 0xa1, 0x1, 
0x85, 0x4, 0x75, 0x2, 0x95, 0x1, 0x15, 0x1, 0x25, 0x3, 0x9, 0x82, 0x9, 0x81, 
0x9, 0x83, 0x81, 0x60, 0x75, 0x6, 0x81, 0x3, 0xc0, 0x6, 0xbc, 0xff, 0x9, 0x88, 
0xa1, 0x1, 0x85, 0x8, 0x19, 0x1, 0x29, 0xff, 0x15, 0x1, 0x26, 0xff, 0x0, 0x75, 
0x8, 0x95, 0x1, 0x81, 0x0, 0xc0};

const uint8_t report_desc_3[] = {
0x6, 0x0, 0xff, 0x9, 0x1, 0xa1, 0x1, 0x85, 0x10, 0x75, 0x8, 0x95, 0x6, 0x15, 
0x0, 0x26, 0xff, 0x0, 0x9, 0x1, 0x81, 0x0, 0x9, 0x1, 0x91, 0x0, 0xc0, 0x6, 
0x0, 0xff, 0x9, 0x2, 0xa1, 0x1, 0x85, 0x11, 0x75, 0x8, 0x95, 0x13, 0x15, 
0x0, 0x26, 0xff, 0x0, 0x9, 0x2, 0x81, 0x0, 0x9, 0x2, 0x91, 0x0, 0xc0, 0x6, 
0x0, 0xff, 0x9, 0x4, 0xa1, 0x1, 0x85, 0x20, 0x75, 0x8, 0x95, 0xe, 0x15, 0x0,
0x26, 0xff, 0x0, 0x9, 0x41, 0x81, 0x0, 0x9, 0x41, 0x91, 0x0, 0x85, 0x21, 0x95, 
0x1f, 0x15, 0x0, 0x26, 0xff, 0x0, 0x9, 0x42, 0x81, 0x0, 0x9, 0x42, 0x91, 0x0, 0xc0};

const uint8_t report_desc_4[] = {0x00};
const uint8_t report_desc_5[] = {0x00};
const uint8_t report_desc_6[] = {0x00};

const uint8_t *report_descs[MAX_INTERFACES] = {
    report_desc_1,
    report_desc_2,
    report_desc_3,
    report_desc_4,
    report_desc_5,
    report_desc_6};

size_t report_desc_sizes[MAX_INTERFACES] = {
    sizeof(report_desc_1),
    sizeof(report_desc_2),
    sizeof(report_desc_3),
    sizeof(report_desc_4),
    sizeof(report_desc_5),
    sizeof(report_desc_6)};

struct usbd_endpoint hid_in_eps[MAX_INTERFACES] = {
    {.ep_addr = 0, .ep_cb = NULL},
    {.ep_addr = 0, .ep_cb = NULL},
    {.ep_addr = 0, .ep_cb = NULL},
    {.ep_addr = 0, .ep_cb = NULL},
    {.ep_addr = 0, .ep_cb = NULL},
    {.ep_addr = 0, .ep_cb = NULL}};

struct usbd_endpoint hid_out_eps[MAX_INTERFACES] = {
    {.ep_addr = 0, .ep_cb = NULL},
    {.ep_addr = 0, .ep_cb = NULL},
    {.ep_addr = 0, .ep_cb = NULL},
    {.ep_addr = 0, .ep_cb = NULL},
    {.ep_addr = 0, .ep_cb = NULL},
    {.ep_addr = 0, .ep_cb = NULL}};

struct usbd_interface interfaces[MAX_INTERFACES];

static QueueHandle_t log_queue;

void hid_in_callback(unsigned char event, unsigned char ep_addr, unsigned long data)
{
    char log_message[LOG_MESSAGE_SIZE];
    snprintf(log_message, LOG_MESSAGE_SIZE, "IN Endpoint 0x%02X Event %d with Data %lu.\n", ep_addr, event, data);
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    xQueueSendFromISR(log_queue, log_message, &xHigherPriorityTaskWoken);
    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

void hid_out_callback(unsigned char event, unsigned char ep_addr, unsigned long data)
{
    char log_message[LOG_MESSAGE_SIZE];
    snprintf(log_message, LOG_MESSAGE_SIZE, "OUT Endpoint 0x%02X Event %d with Data %lu.\n", ep_addr, event, data);
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    xQueueSendFromISR(log_queue, log_message, &xHigherPriorityTaskWoken);
    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

static void usbd_event_handler(uint8_t busid, uint8_t event)
{
    char log_message[LOG_MESSAGE_SIZE];
    snprintf(log_message, LOG_MESSAGE_SIZE, "USB Event Handler: BusID=%d, Event=%d\n", busid, event);
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    if (xQueueSendFromISR(log_queue, log_message, &xHigherPriorityTaskWoken) != pdPASS)
    {
    }
    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

static void logging_task(void *pvParameters)
{
    char received_message[LOG_MESSAGE_SIZE];
    while (1)
    {
        if (xQueueReceive(log_queue, &received_message, portMAX_DELAY))
        {
            printf("%s", received_message);
        }
    }
}

void parse_usb_descriptor(const uint8_t *desc, size_t size,
                          uint8_t *in_eps, uint8_t *out_eps,
                          uint8_t *interface_numbers, int max_interfaces)
{
    int interface_index = -1;
    for (int i = 0; i < size;)
    {
        uint8_t len = desc[i];
        if (len < 2 || (i + len) > size)
        {
            printf("Invalid descriptor length at index %d: len=%d\n", i, len);
            break;
        }
        uint8_t type = desc[i + 1];
        switch (type)
        {
        case 0x04:
        {
            interface_index++;
            if (interface_index >= max_interfaces)
            {
                printf("Exceeded maximum number of interfaces: %d\n", interface_index);
                return;
            }
            in_eps[interface_index] = 0;
            out_eps[interface_index] = 0;
            interface_numbers[interface_index] = desc[i + 2];
            printf("Found Interface Descriptor: interface_index=%d, interface_number=%d\n",
                   interface_index, interface_numbers[interface_index]);
            break;
        }
        case 0x05:
        {
            if (interface_index < 0 || interface_index >= max_interfaces)
            {
                printf("Found Endpoint Descriptor without valid Interface: ep_addr=0x%02X\n", desc[i + 2]);
                break;
            }
            uint8_t ep_addr = desc[i + 2];
            if (ep_addr & 0x80)
            {
                in_eps[interface_index] = ep_addr;
                printf("Found IN Endpoint: ep_addr=0x%02X for interface_index=%d\n", ep_addr, interface_index);
            }
            else
            {
                out_eps[interface_index] = ep_addr;
                printf("Found OUT Endpoint: ep_addr=0x%02X for interface_index=%d\n", ep_addr, interface_index);
            }
            break;
        }
        default:
            break;
        }
        i += len;
    }
}

void initUSB()
{
    usbd_desc_register(0, usb_descriptor);

    uint8_t in_eps_parsed[MAX_INTERFACES] = {0};
    uint8_t out_eps_parsed[MAX_INTERFACES] = {0};
    uint8_t interface_numbers[MAX_INTERFACES] = {0};

    parse_usb_descriptor(usb_descriptor, sizeof(usb_descriptor),
                         in_eps_parsed, out_eps_parsed,
                         interface_numbers, MAX_INTERFACES);

    for (int i = 0; i < MAX_INTERFACES; i++)
    {
        if (report_descs[i] != NULL && report_descs[i][0] == 0x00)
        {
            char skip_message[LOG_MESSAGE_SIZE];
            snprintf(skip_message, LOG_MESSAGE_SIZE, "Report descriptor %d is marked as unused.\n", i + 1);
            xQueueSend(log_queue, skip_message, portMAX_DELAY);
            continue;
        }

        if (report_descs[i] != NULL && report_desc_sizes[i] > 0)
        {
            uint8_t in_ep = in_eps_parsed[i];
            uint8_t out_ep = out_eps_parsed[i];
            uint8_t interface_number = interface_numbers[i];

            if (in_ep == 0)
            {
                char skip_message[LOG_MESSAGE_SIZE];
                snprintf(skip_message, LOG_MESSAGE_SIZE, "Skipping report descriptor %d: No IN endpoint found.\n", i + 1);
                xQueueSend(log_queue, skip_message, portMAX_DELAY);
                continue;
            }

            usbd_hid_init_intf(interface_number, &interfaces[i], report_descs[i], report_desc_sizes[i]);

            usbd_add_interface(0, &interfaces[i]);

            hid_in_eps[i].ep_addr = in_ep;
            hid_in_eps[i].ep_cb = hid_in_callback;
            usbd_add_endpoint(0, &hid_in_eps[i]);

            if (out_ep != 0)
            {
                hid_out_eps[i].ep_addr = out_ep;
                hid_out_eps[i].ep_cb = hid_out_callback;
                usbd_add_endpoint(0, &hid_out_eps[i]);
            }

            char add_message[LOG_MESSAGE_SIZE];
            snprintf(add_message, LOG_MESSAGE_SIZE, "Added HID Interface %d (Interface Number %d) with IN endpoint 0x%02X",
                     i + 1, interface_number, in_ep);
            if (out_ep != 0)
            {
                snprintf(add_message + strlen(add_message), LOG_MESSAGE_SIZE - strlen(add_message), " and OUT endpoint 0x%02X", out_ep);
            }
            snprintf(add_message + strlen(add_message), LOG_MESSAGE_SIZE - strlen(add_message), ".\n");
            xQueueSend(log_queue, add_message, portMAX_DELAY);
        }
        else
        {
            char invalid_message[LOG_MESSAGE_SIZE];
            snprintf(invalid_message, LOG_MESSAGE_SIZE, "Report descriptor %d is invalid or not provided.\n", i + 1);
            xQueueSend(log_queue, invalid_message, portMAX_DELAY);
        }
    }
    usbd_initialize(0, ESP_USBD_BASE, usbd_event_handler);
}

void app_main(void)
{
    log_queue = xQueueCreate(LOG_QUEUE_SIZE, LOG_MESSAGE_SIZE);
    if (log_queue == NULL)
    {
        printf("Failed to create log queue.\n");
        return;
    }

    if (xTaskCreate(logging_task, "LoggingTask", 2048, NULL, 5, NULL) != pdPASS)
    {
        printf("Failed to create logging task.\n");
        return;
    }

    initUSB();

    while (1)
    {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
