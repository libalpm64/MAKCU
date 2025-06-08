#include "usbh_ps5.h"
#include "esp_log.h"          // ESP-IDF logging library
#include <string.h>           // For memset and memcpy

#define DEV_FORMAT "/dev/ps5%d"
#define CONFIG_USBHOST_MAX_PS5_CLASS 5
#define COMBINED_BUFFER_SIZE (MAX_PS5_BUFFER_SIZE + 1)

// Function declarations (ensure these are implemented elsewhere)
int get_device_index(struct usbh_hubport *hport);
extern void sendMessage0(uint8_t *buffer, uint16_t length);
extern void sendMessage1(uint8_t *buffer, uint16_t length);

// Callback function declaration
static void ps5_callback(void *arg, int nbytes);

// PS5 Controller Management Structures
static struct usbh_ps5 g_ps5_class[CONFIG_USBHOST_MAX_PS5_CLASS];
static uint32_t g_devinuse_ps5 = 0; // Bitmask to track used instances

// Allocates an available PS5 class structure
static struct usbh_ps5 *usbh_ps5_class_alloc(void) {
    for (int devno = 0; devno < CONFIG_USBHOST_MAX_PS5_CLASS; devno++) {
        if ((g_devinuse_ps5 & (1 << devno)) == 0) {
            g_devinuse_ps5 |= (1 << devno); // Mark as used
            memset(&g_ps5_class[devno], 0, sizeof(struct usbh_ps5));
            g_ps5_class[devno].minor = devno;
            return &g_ps5_class[devno];
        }
    }
    return NULL; // No available class structure
}

// Frees the allocated PS5 class structure
static void usbh_ps5_class_free(struct usbh_ps5 *ps5_class) {
    if (ps5_class) {
        int devno = ps5_class->minor;
        if (devno >= 0 && devno < CONFIG_USBHOST_MAX_PS5_CLASS) {
            g_devinuse_ps5 &= ~(1 << devno); // Mark as free
        }
        memset(ps5_class, 0, sizeof(struct usbh_ps5));
    }
}


int usbh_ps5_connect(struct usbh_hubport *hport, uint8_t intf) {
    uint8_t data[128];  // Increased buffer size for logging

    // Iterate through all interfaces in the configuration
    for (int intf_idx = 0; intf_idx < CONFIG_USBHOST_MAX_INTERFACES; intf_idx++) {
        // Allocate PS5 class instance
        struct usbh_ps5 *ps5_class = usbh_ps5_class_alloc();
        if (ps5_class == NULL) {
            return -USB_ERR_NOMEM;  // No memory available
        }

        ps5_class->hport = hport;
        ps5_class->intf = intf_idx;  // Use the current interface index

        // Retrieve the number of endpoints from the interface descriptor
        int num_endpoints = hport->config.intf[intf_idx].altsetting[0].intf_desc.bNumEndpoints;

        // Store ps5_class in the interface's private data
        hport->config.intf[intf_idx].priv = ps5_class;

        // Skip interfaces with no endpoints
        if (num_endpoints == 0) {
            usbh_ps5_class_free(ps5_class);
            continue;
        }

        // Iterate over all the endpoints for this interface
        for (uint8_t ep_idx = 0; ep_idx < num_endpoints; ep_idx++) {
            struct usb_endpoint_descriptor *ep_desc = &hport->config.intf[intf_idx].altsetting[0].ep[ep_idx].ep_desc;
            int length;

            if (ep_desc->bEndpointAddress & USB_ENDPOINT_DIR_MASK) {
                // Log IN endpoint
                length = snprintf((char *)data, sizeof(data), "Interface %d: Found IN endpoint. Address: 0x%02X, Max Packet Size: %d, Interval: %d\n",
                                  intf_idx, ep_desc->bEndpointAddress, ep_desc->wMaxPacketSize, ep_desc->bInterval);
                USBH_EP_INIT(ps5_class->intin, ep_desc);  // Initialize IN endpoint
            } else {
                // Log OUT endpoint
                length = snprintf((char *)data, sizeof(data), "Interface %d: Found OUT endpoint. Address: 0x%02X, Max Packet Size: %d, Interval: %d\n",
                                  intf_idx, ep_desc->bEndpointAddress, ep_desc->wMaxPacketSize, ep_desc->bInterval);
                USBH_EP_INIT(ps5_class->intout, ep_desc); // Initialize OUT endpoint
            }

            // Send the message through sendMessage0
            sendMessage0(data, (uint16_t)length);
        }

        // Assign device name for this interface
        snprintf(hport->config.intf[intf_idx].devname, CONFIG_USBHOST_DEV_NAMELEN, DEV_FORMAT, ps5_class->minor);

        // Start communication with the PS5 class for this interface
        usbh_ps5_run(ps5_class); // Start the communication
    }

    return 0;  // Success
}






// Disconnects the PS5 device and frees the allocated class structure
int usbh_ps5_disconnect(struct usbh_hubport *hport, uint8_t intf) {
    struct usbh_ps5 *ps5_class = (struct usbh_ps5 *)hport->config.intf[intf].priv;

    // Step 1: Verify device index
    if (ps5_class == NULL || get_device_index(ps5_class->hport) == -1) {
        return 0;
    }

    if (ps5_class) {
        // Step 2: Kill IN URBs
        if (ps5_class->intin) {
            usbh_kill_urb(&ps5_class->intin_urb);
        }

        // Step 3: Kill OUT URBs
        if (ps5_class->intout) {
            usbh_kill_urb(&ps5_class->intout_urb);
        }

        // Step 4: Free the PS5 class structure
        usbh_ps5_class_free(ps5_class);
        hport->config.intf[intf].priv = NULL;
    }

    return 0;
}

// Starts PS5 communication by submitting the initial URB for both IN and OUT endpoints
void usbh_ps5_run(struct usbh_ps5 *ps5_class) {
    int ret;

    // IN endpoint (for receiving data)
    if (ps5_class->intin) {
        usbh_int_urb_fill(&ps5_class->intin_urb,
                          ps5_class->hport,         // Host port
                          ps5_class->intin,         // IN endpoint
                          ps5_class->g_ps5_buf,     // Buffer for incoming data
                          ps5_class->intin->wMaxPacketSize, // Size of buffer
                          0,                         // Timeout (0 for none)
                          ps5_callback,             // Callback function
                          ps5_class);               // Argument passed to callback

        ret = usbh_submit_urb(&ps5_class->intin_urb);
        if (ret < 0) {
            return; // Avoid further execution on failure
        }
    }

    // OUT endpoint (for sending data)
    if (ps5_class->intout) {
        // Prepare data to send (replace with actual command or data)
        memset(ps5_class->g_ps5_buf, 0, sizeof(ps5_class->g_ps5_buf));  // Clear buffer
        ps5_class->g_ps5_buf[0] = 0x01;  // Example command byte (replace with actual command)

        // Fill and submit URB for OUT endpoint
        usbh_int_urb_fill(&ps5_class->intout_urb,
                          ps5_class->hport,         // Host port
                          ps5_class->intout,        // OUT endpoint
                          ps5_class->g_ps5_buf,     // Buffer for outgoing data
                          ps5_class->intout->wMaxPacketSize, // Size of buffer
                          0,                         // Timeout (0 for none)
                          NULL,                      // No callback needed for OUT transmission
                          ps5_class);               // Argument passed to callback

        ret = usbh_submit_urb(&ps5_class->intout_urb);
        if (ret < 0) {
            return;
        }
    }
}


// Callback function to handle data received from PS5 device
static void ps5_callback(void *arg, int nbytes) {
    struct usbh_ps5 *ps5_class = (struct usbh_ps5 *)arg;

    if (ps5_class == NULL || get_device_index(ps5_class->hport) == -1) {
        // Invalid class or device index
        return;
    }

    if (nbytes > 0) {
        // Ensure nbytes does not exceed buffer size
        if (nbytes > MAX_PS5_BUFFER_SIZE) {
            // Prevent buffer overflow
            return;
        }

        // Prepare combined buffer (IN endpoint address + data)
        uint8_t combined_buffer[COMBINED_BUFFER_SIZE];
        combined_buffer[0] = ps5_class->intin->bEndpointAddress; // Store the endpoint address
        memcpy(&combined_buffer[1], ps5_class->g_ps5_buf, nbytes); // Copy received data

        // Send the combined message (to your Serial/UART interface or processing logic)
        sendMessage0(combined_buffer, (uint16_t)(nbytes + 1));  // Send to message handler 0
        sendMessage1(combined_buffer, (uint16_t)(nbytes + 1));  // Send to message handler 1
    }

    // Refill the URB for the next data reception
    usbh_int_urb_fill(&ps5_class->intin_urb,
                      ps5_class->hport,         // Host port
                      ps5_class->intin,         // IN endpoint
                      ps5_class->g_ps5_buf,     // Buffer for incoming data
                      ps5_class->intin->wMaxPacketSize, // Size of buffer
                      0,                         // Timeout (0 for none)
                      ps5_callback,             // Callback function
                      ps5_class);               // Argument passed to callback

    usbh_submit_urb(&ps5_class->intin_urb);  // Resubmit the URB for continuous reception
}

// Stops PS5 communication and cancels any pending URBs
__WEAK void usbh_ps5_stop(struct usbh_ps5 *ps5_class) {
    if (ps5_class) {
        usbh_kill_urb(&ps5_class->intin_urb);  // Stop IN URB
        usbh_kill_urb(&ps5_class->intout_urb); // Stop OUT URB
    }
}


const uint16_t ps5_id_table[][2] = {
    { 0x054C, 0x09CC }, 
    { 0x054C, 0x0CE6 }, 
    { 0x0000, 0x0000 } 
};

// PS5 Class Driver Definition
const struct usbh_class_driver ps5_class_driver = {
    .driver_name = "ps5",
    .connect = usbh_ps5_connect,
    .disconnect = usbh_ps5_disconnect
};


// PS5 Class Info Definition
CLASS_INFO_DEFINE const struct usbh_class_info ps5_custom_class_info = {
    .match_flags = USB_CLASS_MATCH_VID_PID |
                   USB_CLASS_MATCH_INTF_CLASS |
                   USB_CLASS_MATCH_INTF_SUBCLASS |
                   USB_CLASS_MATCH_INTF_PROTOCOL,
    .class = USB_DEVICE_CLASS_VEND_SPECIFIC, 
    .subclass = 0x00,               
    .protocol = 0x00,              
    .id_table = ps5_id_table,                
    .class_driver = &ps5_class_driver        
};
