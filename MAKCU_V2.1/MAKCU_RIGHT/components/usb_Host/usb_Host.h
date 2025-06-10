#ifndef USB_HOST_H
#define USB_HOST_H

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "main.h"
#include "usbh_xbox.h"
#include "commands.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define INVALID_ENDPOINT 0xFF
#define MAX_DEVICES 10
#define CONFIG_DESC_BUFFER_SIZE 310            
#define MAX_HID_BUFFER_SIZE 512                
#define COMBINED_BUFFER_SIZE (1 + MAX_HID_BUFFER_SIZE) 

#define USB_HOST_TAG "USB_HOST"

extern struct usbh_hid g_hid_class[CONFIG_USBHOST_MAX_HID_CLASS];

// External Buffers
extern USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t g_xbox_buf[128];
extern USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t hid_buffer[128];
extern USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t out_buffer[128];

// Task Handles
extern TaskHandle_t deviceMonitorTaskHandle;
extern TaskHandle_t usb_poll_task_handle;

// Global Variables
extern bool hid_ready;
extern bool device_start;
extern void* device_ports[MAX_DEVICES];
extern int device_counter;
extern int last_connected_device_index;

int get_device_index(void *hport);
void usbh_hid_poll(void *arg, int nbytes);
void usbh_hid_run(struct usbh_hid *hid_class);
void usbh_submit_hid_urb(struct usbh_hid *hid_class);

#endif // USB_HOST_H
