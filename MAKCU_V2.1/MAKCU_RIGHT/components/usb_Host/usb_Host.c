
#include "usb_Host.h"



USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t g_xbox_buf[128];
USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t hid_buffer[128];
USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t out_buffer[128];

// Task and global variables
TaskHandle_t deviceMonitorTaskHandle = NULL;
bool hid_ready = false;
bool device_start = false;
void* device_ports[MAX_DEVICES] = {0};
int device_counter = 0;
int last_connected_device_index = -1;

int get_device_index(void *hport) {
    for (int i = 0; i < device_counter; i++) {
        if (device_ports[i] == hport) {
            last_connected_device_index = i;
            return i;
        }
    }
    if (device_counter < MAX_DEVICES) {
        device_ports[device_counter] = hport;
        last_connected_device_index = device_counter;
        return device_counter++;
    }
    return -1;
}

void usbh_hid_run(struct usbh_hid *hid_class) {
    int ret;
    hid_ready = true;

    usbh_int_urb_fill(&hid_class->intin_urb, hid_class->hport, hid_class->intin, hid_buffer, hid_class->intin->wMaxPacketSize, 0, usbh_hid_poll, hid_class);
    ret = usbh_submit_urb(&hid_class->intin_urb);

    if (ret < 0) {
        ESP_LOGE(USB_HOST_TAG, "URB submission failed");
    }
}




void usbh_hid_poll(void *arg, int nbytes) {
    struct usbh_hid *hid_class = (struct usbh_hid *)arg;
    int device_index = get_device_index(hid_class->hport);
    
    if (device_index == -1) {
        return;
    }

    if (nbytes > 0) {
        if (nbytes > MAX_HID_BUFFER_SIZE) {
            return;
        }

        static uint8_t combined_buffer[COMBINED_BUFFER_SIZE + 2];
        combined_buffer[0] = (uint8_t)NORMAL;
        combined_buffer[1] = (uint8_t)device_index;
        combined_buffer[2] = hid_class->intin->bEndpointAddress;
        memcpy(&combined_buffer[3], hid_buffer, nbytes);

        if (device_start)
        {
            //printf("Sending message: combined_buffer[%p], length: %u\n", (void *)combined_buffer, (uint16_t)(nbytes + 3));
            sendMessage1(combined_buffer, (uint16_t)(nbytes + 3));
        }
    }

    // Trigger LED flash effects
    triggerLedFlash();
    rgb_led_flash();
    usbh_submit_hid_urb(hid_class);
}



void usbh_submit_hid_urb(struct usbh_hid *hid_class) {
    int ret;
    usbh_int_urb_fill(&hid_class->intin_urb, hid_class->hport, hid_class->intin, hid_buffer, hid_class->intin->wMaxPacketSize, 0, usbh_hid_poll, hid_class);
    ret = usbh_submit_urb(&hid_class->intin_urb);

    if (ret < 0) {
        ESP_LOGE(USB_HOST_TAG, "URB submission failed");
    }
}




void handle_device_out(struct usbh_hubport *hport, struct usbh_hid *hid_class, uint8_t *frame, uint16_t length)
{
    if (length <= 3) {
        printf("Invalid frame length.\n");
        return;
    }

    uint8_t ep = frame[2];
    uint8_t *data = &frame[3];
    uint16_t data_length = length - 3;

    int device_index = get_device_index(hport);
    if (device_index == -1) {
        printf("Device not found in device_ports.\n");
        return;
    }

    if (hid_class->intout->bEndpointAddress != ep) {
        printf("Endpoint mismatch. Expected %d, got %d.\n", hid_class->intout->bEndpointAddress, ep);
        return;
    }

    if (data_length > sizeof(out_buffer)) {
        printf("Data length exceeds buffer size.\n");
        return;
    }

    memcpy(out_buffer, data, data_length);

    usbh_int_urb_fill(&hid_class->intout_urb, hport, hid_class->intout, out_buffer, data_length, 0, NULL, NULL);
    int result = usbh_submit_urb(&hid_class->intout_urb);
    if (result != 0) {
        printf("Error submitting OUT URB: %d\n", result);
    }
}
