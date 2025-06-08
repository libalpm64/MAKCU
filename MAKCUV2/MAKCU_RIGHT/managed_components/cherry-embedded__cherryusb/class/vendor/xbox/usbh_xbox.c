#include "usbh_core.h"
#include "usbh_xbox.h"

#define DEV_FORMAT "/dev/xbox%d"
#define CONFIG_USBHOST_MAX_XBOX_CLASS 5
#define COMBINED_BUFFER_SIZE (MAX_XBOX_BUFFER_SIZE + 1)

extern int get_device_index(struct usbh_hubport *hport);
extern void sendMessage0(uint8_t *data, uint16_t length);
extern void sendMessage1(uint8_t *data, uint16_t length);

// Callback function declaration
static void xbox_callback(void *arg, int nbytes);

// Xbox class structures and management
static struct usbh_xbox g_xbox_class[CONFIG_USBHOST_MAX_XBOX_CLASS];
static uint32_t g_devinuse = 0;

// Allocates an available Xbox class structure
static struct usbh_xbox *usbh_xbox_class_alloc(void) {
    for (int devno = 0; devno < CONFIG_USBHOST_MAX_XBOX_CLASS; devno++) {
        if ((g_devinuse & (1 << devno)) == 0) {
            g_devinuse |= (1 << devno);
            memset(&g_xbox_class[devno], 0, sizeof(struct usbh_xbox));
            g_xbox_class[devno].minor = devno;
            return &g_xbox_class[devno];
        }
    }
    return NULL; // No available class structure
}

// Frees up the allocated Xbox class structure
static void usbh_xbox_class_free(struct usbh_xbox *xbox_class) {
    if (xbox_class) {
        int devno = xbox_class->minor;
        if (devno >= 0 && devno < CONFIG_USBHOST_MAX_XBOX_CLASS) {
            g_devinuse &= ~(1 << devno);
        }
        memset(xbox_class, 0, sizeof(struct usbh_xbox));
    }
}

// Connects the Xbox device and logs all interfaces/endpoints
int usbh_xbox_connect(struct usbh_hubport *hport, uint8_t intf) {
    uint8_t data[128];  // Buffer size for logging
    int length;

    // Allocate Xbox class instance
    struct usbh_xbox *xbox_class = usbh_xbox_class_alloc();
    if (xbox_class == NULL) {
        return -USB_ERR_NOMEM;  // No memory available
    }

    xbox_class->hport = hport;
    xbox_class->intf = intf;

    // Get the number of endpoints for the current interface
    int num_endpoints = hport->config.intf[intf].altsetting[0].intf_desc.bNumEndpoints;

    // Store xbox_class in the interface's private data
    hport->config.intf[intf].priv = xbox_class;

    // Check if there are any endpoints for this interface
    if (num_endpoints == 0) {
        usbh_xbox_class_free(xbox_class); // Free allocated class structure
        return 0; // Not an error; allows other interfaces to initialize
    }

    // Log the current interface and endpoints
    length = snprintf((char *)data, sizeof(data), "XBOX_CONNECT: Logging for Interface %d: Number of Endpoints: %d\n", intf, num_endpoints);
    sendMessage0(data, (uint16_t)length);

    // Iterate over all the endpoints for this interface
    for (uint8_t i = 0; i < num_endpoints; i++) {
        struct usb_endpoint_descriptor *ep_desc = &hport->config.intf[intf].altsetting[0].ep[i].ep_desc;

        // IN endpoint (bEndpointAddress bit 7 set to 1)
        if (ep_desc->bEndpointAddress & USB_ENDPOINT_DIR_MASK) {
            length = snprintf((char *)data, sizeof(data), "XBOX_CONNECT: Interface %d: IN endpoint. Address: 0x%02X, Max Packet Size: %d, Interval: %d\n",
                              intf, ep_desc->bEndpointAddress, ep_desc->wMaxPacketSize, ep_desc->bInterval);
            sendMessage0(data, (uint16_t)length);
            USBH_EP_INIT(xbox_class->intin, ep_desc);  // Initialize IN endpoint
        } else {
            // OUT endpoint (bEndpointAddress bit 7 set to 0)
            length = snprintf((char *)data, sizeof(data), "XBOX_CONNECT: Interface %d: OUT endpoint. Address: 0x%02X, Max Packet Size: %d, Interval: %d\n",
                              intf, ep_desc->bEndpointAddress, ep_desc->wMaxPacketSize, ep_desc->bInterval);
            sendMessage0(data, (uint16_t)length);
            USBH_EP_INIT(xbox_class->intout, ep_desc);  // Initialize OUT endpoint
        }
    }

    // Assign device name for this interface
    snprintf(hport->config.intf[intf].devname, CONFIG_USBHOST_DEV_NAMELEN, DEV_FORMAT, xbox_class->minor);

    // Start communication with the Xbox class
    usbh_xbox_run(xbox_class); // Start the communication

    return 0;  // Success
}

// Disconnects the Xbox device and frees the allocated class structure
int usbh_xbox_disconnect(struct usbh_hubport *hport, uint8_t intf) {
    struct usbh_xbox *xbox_class = (struct usbh_xbox *)hport->config.intf[intf].priv;

    if (xbox_class) {
        // Step 1: Stop any pending communication and free the class structure
        if (xbox_class->intin) {
            usbh_kill_urb(&xbox_class->intin_urb); // Stop IN URB
        }
        if (xbox_class->intout) {
            usbh_kill_urb(&xbox_class->intout_urb); // Stop OUT URB
        }
        usbh_xbox_class_free(xbox_class);  // Free the class structure
        hport->config.intf[intf].priv = NULL;
    }

    return 0;
}

// Starts Xbox communication by submitting the initial URB for both IN and OUT endpoints
void usbh_xbox_run(struct usbh_xbox *xbox_class) {
    int ret;

    // IN endpoint (for receiving data)
    if (xbox_class->intin) {
        usbh_int_urb_fill(&xbox_class->intin_urb,
                          xbox_class->hport,         // Host port
                          xbox_class->intin,         // IN endpoint
                          xbox_class->g_xbox_buf,    // Buffer for incoming data
                          xbox_class->intin->wMaxPacketSize, // Size of buffer
                          0,                         // Timeout (0 for none)
                          xbox_callback,             // Callback function
                          xbox_class);               // Argument passed to callback

        ret = usbh_submit_urb(&xbox_class->intin_urb);
        if (ret < 0) {
            return; // Avoid further execution on failure
        }
    }

    // OUT endpoint (for sending data)
    if (xbox_class->intout) {
        memset(xbox_class->g_xbox_buf, 0, sizeof(xbox_class->g_xbox_buf));  // Clear buffer
        xbox_class->g_xbox_buf[0] = 0x01;  // Example command byte (replace with actual command)

        usbh_int_urb_fill(&xbox_class->intout_urb,
                          xbox_class->hport,         // Host port
                          xbox_class->intout,        // OUT endpoint
                          xbox_class->g_xbox_buf,    // Buffer for outgoing data
                          xbox_class->intout->wMaxPacketSize, // Size of buffer
                          0,                         // Timeout (0 for none)
                          NULL,                      // No callback needed for OUT transmission
                          xbox_class);               // Argument passed to callback

        ret = usbh_submit_urb(&xbox_class->intout_urb);
        if (ret < 0) {
            return; // Avoid further execution on failure
        }
    }
}

// Callback function to handle data received from Xbox device
static void xbox_callback(void *arg, int nbytes) {
    struct usbh_xbox *xbox_class = (struct usbh_xbox *)arg;

    if (xbox_class == NULL || get_device_index(xbox_class->hport) == -1) {
        return; // Invalid class or device index
    }

    if (nbytes > 0) {
        // Ensure nbytes does not exceed buffer size
        if (nbytes > MAX_XBOX_BUFFER_SIZE) {
            return; // Prevent buffer overflow
        }

        // Prepare combined buffer (IN endpoint address + data)
        uint8_t combined_buffer[COMBINED_BUFFER_SIZE];
        combined_buffer[0] = xbox_class->intin->bEndpointAddress; // Store the endpoint address
        memcpy(&combined_buffer[1], xbox_class->g_xbox_buf, nbytes); // Copy received data

        // Send the combined message (to your Serial/UART interface or processing logic)
        sendMessage0(combined_buffer, (uint16_t)(nbytes + 1));  // Send to message handler 0
        sendMessage1(combined_buffer, (uint16_t)(nbytes + 1));  // Send to message handler 1
    }

    // Refill the URB for the next data reception
    usbh_int_urb_fill(&xbox_class->intin_urb,
                      xbox_class->hport,         // Host port
                      xbox_class->intin,         // IN endpoint
                      xbox_class->g_xbox_buf,    // Buffer for incoming data
                      xbox_class->intin->wMaxPacketSize, // Size of buffer
                      0,                         // Timeout (0 for none)
                      xbox_callback,             // Callback function
                      xbox_class);               // Argument passed to callback

    usbh_submit_urb(&xbox_class->intin_urb);  // Resubmit the URB for continuous reception
}

// Stops Xbox communication and cancels any pending URBs
__WEAK void usbh_xbox_stop(struct usbh_xbox *xbox_class) {
    if (xbox_class) {
         usbh_kill_urb(&xbox_class->intin_urb);  // Stop IN URB
         usbh_kill_urb(&xbox_class->intout_urb); // Stop OUT URB
    }
}

const uint16_t xbox_id_table[][2] = {
    { 0x045E, 0x0B12 },  // Example VID/PID for Xbox
    { 0x0079, 0x18D4 },  // Example for other compatible devices
    { 0x0000, 0x0000 }   // Termination entry
};

const struct usbh_class_driver xbox_class_driver = {
    .driver_name = "xbox",
    .connect = usbh_xbox_connect,
    .disconnect = usbh_xbox_disconnect
};

CLASS_INFO_DEFINE const struct usbh_class_info xbox_custom_class_info = {
    .match_flags = USB_CLASS_MATCH_VID_PID |
                   USB_CLASS_MATCH_INTF_CLASS |
                   USB_CLASS_MATCH_INTF_SUBCLASS |
                   USB_CLASS_MATCH_INTF_PROTOCOL,
    .class = USB_DEVICE_CLASS_VEND_SPECIFIC,  
    .subclass = 0x47,                         
    .protocol = 0xD0,                         
    .id_table = xbox_id_table,                
    .class_driver = &xbox_class_driver        
};


/*
#include "usbh_core.h"
#include "usbh_xbox.h"

#define DEV_FORMAT "/dev/xbox%d"
#define CONFIG_USBHOST_MAX_XBOX_CLASS 5
#define COMBINED_BUFFER_SIZE (MAX_XBOX_BUFFER_SIZE + 1)

extern int get_device_index(struct usbh_hubport *hport);
extern void sendMessage0(uint8_t *data, uint16_t length);
extern void sendMessage1(uint8_t *data, uint16_t length);

// Callback function declaration
static void xbox_callback(void *arg, int nbytes);

// Xbox class structures and management
static struct usbh_xbox g_xbox_class[CONFIG_USBHOST_MAX_XBOX_CLASS];
static uint32_t g_devinuse = 0;

// Allocates an available Xbox class structure
static struct usbh_xbox *usbh_xbox_class_alloc(void) {
    for (int devno = 0; devno < CONFIG_USBHOST_MAX_XBOX_CLASS; devno++) {
        if ((g_devinuse & (1 << devno)) == 0) {
            g_devinuse |= (1 << devno);
            memset(&g_xbox_class[devno], 0, sizeof(struct usbh_xbox));
            g_xbox_class[devno].minor = devno;
            return &g_xbox_class[devno];
        }
    }
    return NULL; // No available class structure
}

// Frees up the allocated Xbox class structure
static void usbh_xbox_class_free(struct usbh_xbox *xbox_class) {
    if (xbox_class) {
        int devno = xbox_class->minor;
        if (devno >= 0 && devno < CONFIG_USBHOST_MAX_XBOX_CLASS) {
            g_devinuse &= ~(1 << devno);
        }
        memset(xbox_class, 0, sizeof(struct usbh_xbox));
    }
}

// Connects the Xbox device and logs all interfaces/endpoints
int usbh_xbox_connect(struct usbh_hubport *hport, uint8_t intf) {
    uint8_t data[128];  // Buffer size for logging
    int length;

    // Allocate Xbox class instance
    struct usbh_xbox *xbox_class = usbh_xbox_class_alloc();
    if (xbox_class == NULL) {
        return -USB_ERR_NOMEM;  // No memory available
    }

    xbox_class->hport = hport;
    xbox_class->intf = intf;

    // Get the number of endpoints for the current interface
    int num_endpoints = hport->config.intf[intf].altsetting[0].intf_desc.bNumEndpoints;

    // Store xbox_class in the interface's private data
    hport->config.intf[intf].priv = xbox_class;

    // Check if there are any endpoints for this interface
    if (num_endpoints == 0) {
        usbh_xbox_class_free(xbox_class); // Free allocated class structure
        return 0; // Not an error; allows other interfaces to initialize
    }

    // Log the current interface and endpoints
    length = snprintf((char *)data, sizeof(data), "XBOX_CONNECT: Logging for Interface %d: Number of Endpoints: %d\n", intf, num_endpoints);
    sendMessage0(data, (uint16_t)length);

    // Iterate over all the endpoints for this interface
    for (uint8_t i = 0; i < num_endpoints; i++) {
        struct usb_endpoint_descriptor *ep_desc = &hport->config.intf[intf].altsetting[0].ep[i].ep_desc;

        // IN endpoint (bEndpointAddress bit 7 set to 1)
        if (ep_desc->bEndpointAddress & USB_ENDPOINT_DIR_MASK) {
            length = snprintf((char *)data, sizeof(data), "XBOX_CONNECT: Interface %d: IN endpoint. Address: 0x%02X, Max Packet Size: %d, Interval: %d\n",
                              intf, ep_desc->bEndpointAddress, ep_desc->wMaxPacketSize, ep_desc->bInterval);
            sendMessage0(data, (uint16_t)length);
            USBH_EP_INIT(xbox_class->intin, ep_desc);  // Initialize IN endpoint
        } else {
            // OUT endpoint (bEndpointAddress bit 7 set to 0)
            length = snprintf((char *)data, sizeof(data), "XBOX_CONNECT: Interface %d: OUT endpoint. Address: 0x%02X, Max Packet Size: %d, Interval: %d\n",
                              intf, ep_desc->bEndpointAddress, ep_desc->wMaxPacketSize, ep_desc->bInterval);
            sendMessage0(data, (uint16_t)length);
            USBH_EP_INIT(xbox_class->intout, ep_desc);  // Initialize OUT endpoint
        }
    }

    // Assign device name for this interface
    snprintf(hport->config.intf[intf].devname, CONFIG_USBHOST_DEV_NAMELEN, DEV_FORMAT, xbox_class->minor);

    // Start communication with the Xbox class
    usbh_xbox_run(xbox_class); // Start the communication

    return 0;  // Success
}


// Disconnects the Xbox device and frees the allocated class structure
int usbh_xbox_disconnect(struct usbh_hubport *hport, uint8_t intf) {
    struct usbh_xbox *xbox_class = (struct usbh_xbox *)hport->config.intf[intf].priv;

    if (xbox_class) {
        // Step 1: Stop any pending communication and free the class structure
        if (xbox_class->intin) {
            usbh_kill_urb(&xbox_class->intin_urb); // Stop IN URB
        }
        if (xbox_class->intout) {
            usbh_kill_urb(&xbox_class->intout_urb); // Stop OUT URB
        }
        usbh_xbox_class_free(xbox_class);  // Free the class structure
        hport->config.intf[intf].priv = NULL;
    }

    return 0;
}

// Starts Xbox communication by submitting the initial URB for both IN and OUT endpoints
void usbh_xbox_run(struct usbh_xbox *xbox_class) {
    int ret;

    // IN endpoint (for receiving data)
    if (xbox_class->intin) {
        usbh_int_urb_fill(&xbox_class->intin_urb,
                          xbox_class->hport,         // Host port
                          xbox_class->intin,         // IN endpoint
                          xbox_class->g_xbox_buf,    // Buffer for incoming data
                          xbox_class->intin->wMaxPacketSize, // Size of buffer
                          0,                         // Timeout (0 for none)
                          xbox_callback,             // Callback function
                          xbox_class);               // Argument passed to callback

        ret = usbh_submit_urb(&xbox_class->intin_urb);
        if (ret < 0) {
            return; // Avoid further execution on failure
        }
    }

    // OUT endpoint (for sending data)
    if (xbox_class->intout) {
        memset(xbox_class->g_xbox_buf, 0, sizeof(xbox_class->g_xbox_buf));  // Clear buffer
        xbox_class->g_xbox_buf[0] = 0x01;  // Example command byte (replace with actual command)

        usbh_int_urb_fill(&xbox_class->intout_urb,
                          xbox_class->hport,         // Host port
                          xbox_class->intout,        // OUT endpoint
                          xbox_class->g_xbox_buf,    // Buffer for outgoing data
                          xbox_class->intout->wMaxPacketSize, // Size of buffer
                          0,                         // Timeout (0 for none)
                          NULL,                      // No callback needed for OUT transmission
                          xbox_class);               // Argument passed to callback

        ret = usbh_submit_urb(&xbox_class->intout_urb);
        if (ret < 0) {
            return; // Avoid further execution on failure
        }
    }
}

// Callback function to handle data received from Xbox device
static void xbox_callback(void *arg, int nbytes) {
    struct usbh_xbox *xbox_class = (struct usbh_xbox *)arg;

    if (xbox_class == NULL || get_device_index(xbox_class->hport) == -1) {
        return; // Invalid class or device index
    }

    if (nbytes > 0) {
        // Ensure nbytes does not exceed buffer size
        if (nbytes > MAX_XBOX_BUFFER_SIZE) {
            return; // Prevent buffer overflow
        }

        // Prepare combined buffer (IN endpoint address + data)
        uint8_t combined_buffer[COMBINED_BUFFER_SIZE];
        combined_buffer[0] = xbox_class->intin->bEndpointAddress; // Store the endpoint address
        memcpy(&combined_buffer[1], xbox_class->g_xbox_buf, nbytes); // Copy received data

        // Send the combined message (to your Serial/UART interface or processing logic)
        sendMessage0(combined_buffer, (uint16_t)(nbytes + 1));  // Send to message handler 0
        sendMessage1(combined_buffer, (uint16_t)(nbytes + 1));  // Send to message handler 1
    }

    // Refill the URB for the next data reception
    usbh_int_urb_fill(&xbox_class->intin_urb,
                      xbox_class->hport,         // Host port
                      xbox_class->intin,         // IN endpoint
                      xbox_class->g_xbox_buf,    // Buffer for incoming data
                      xbox_class->intin->wMaxPacketSize, // Size of buffer
                      0,                         // Timeout (0 for none)
                      xbox_callback,             // Callback function
                      xbox_class);               // Argument passed to callback

    usbh_submit_urb(&xbox_class->intin_urb);  // Resubmit the URB for continuous reception
}

// Stops Xbox communication and cancels any pending URBs
__WEAK void usbh_xbox_stop(struct usbh_xbox *xbox_class) {
    if (xbox_class) {
         usbh_kill_urb(&xbox_class->intin_urb);  // Stop IN URB
         usbh_kill_urb(&xbox_class->intout_urb); // Stop OUT URB
    }
}

const uint16_t xbox_id_table[][2] = {
    { 0x045E, 0x0B12 },  // Example VID/PID for Xbox
    { 0x0079, 0x18D4 },  // Example for other compatible devices
    { 0x0000, 0x0000 }   // Termination entry
};

const struct usbh_class_driver xbox_class_driver = {
    .driver_name = "xbox",
    .connect = usbh_xbox_connect,
    .disconnect = usbh_xbox_disconnect
};

CLASS_INFO_DEFINE const struct usbh_class_info xbox_custom_class_info = {
    .match_flags = USB_CLASS_MATCH_VID_PID |
                   USB_CLASS_MATCH_INTF_CLASS |
                   USB_CLASS_MATCH_INTF_SUBCLASS |
                   USB_CLASS_MATCH_INTF_PROTOCOL,
    .class = USB_DEVICE_CLASS_VEND_SPECIFIC,  
    .subclass = 0x47,                         
    .protocol = 0xD0,                         
    .id_table = xbox_id_table,                
    .class_driver = &xbox_class_driver        
};
*/