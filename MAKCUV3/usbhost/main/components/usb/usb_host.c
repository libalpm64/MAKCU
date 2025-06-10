#include "uart_protocol.h"
#include "usbh_hid.h"

USB_MEM_ALIGNX uint8_t hid_buffer[8][12 + 64];

void usbh_hid_callback(void *arg, int nbytes) {
    struct usbh_hid *hid_class = (struct usbh_hid *)arg;
    struct uart_protocol_response *response;

    response = (struct uart_protocol_response *)hid_buffer[hid_class->intin->bEndpointAddress & 0x0F];

    if (nbytes > 0) {
        response->start = UART_START_BYTE;
        response->command = UART_COMMAND_USB_HID_DATA;
        response->data[0] = hid_class->intf;
        response->data[1] = hid_class->intin->bEndpointAddress;
        response->data[2] = nbytes;
        response->data[3] = 0;
        response->len = 4 + nbytes;

        if (hid_ready) {
            uart_protocol_send_direct((const uint8_t *)response, response->len + 4);
        }

        usbh_int_urb_fill(&hid_class->intin_urb, hid_class->hport, hid_class->intin,
                          &response->data[4], hid_class->intin->wMaxPacketSize, 0,
                          usbh_hid_callback, hid_class);
        usbh_submit_urb(&hid_class->intin_urb);
    } else if (nbytes == -USB_ERR_NAK) {
        usbh_int_urb_fill(&hid_class->intin_urb, hid_class->hport, hid_class->intin,
                          &response->data[4], hid_class->intin->wMaxPacketSize, 0,
                          usbh_hid_callback, hid_class);
        usbh_submit_urb(&hid_class->intin_urb);
    }
}


void usbh_hid_run(struct usbh_hid *hid_class) {
    struct uart_protocol_response *response = (struct uart_protocol_response *)hid_buffer[hid_class->intin->bEndpointAddress & 0x0f];
    usbh_int_urb_fill(&hid_class->intin_urb, hid_class->hport, hid_class->intin,
                      &response->data[4], hid_class->intin->wMaxPacketSize, 0,
                      usbh_hid_callback, hid_class);
    usbh_submit_urb(&hid_class->intin_urb);
}

void usbh_hid_stop(struct usbh_hid *hid_class) {
    // No specific stop actions defined
}