#ifndef USB_DEV_H
#define USB_DEV_H

#include "usb_osal.h"

struct usb_hiddev_request {
    uint8_t intf;
    uint8_t ep_addr;
    uint8_t len;
    uint8_t reserved2;
    uint8_t data[64];
};

extern TaskHandle_t commit_task_handle;

void usb_hiddev_init(void);
void usb_hiddev_reset(void);
void usb_hiddev_write(const struct usb_hiddev_request *req);

#endif