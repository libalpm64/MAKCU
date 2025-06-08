/*
 * Copyright (c) 2022, sakumisu
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "usbh_core.h"

#undef USB_DBG_TAG
#define USB_DBG_TAG "usbh_core"
#include "usb_log.h"
#include "usbh_xbox.h"
#include "esp_log.h"
#include <stdio.h>


#define EINVAL 22


extern void sendMessage0(uint8_t *buffer, uint16_t length);
extern void sendMessage1(uint8_t *buffer, uint16_t length);

static bool config_finalized = false;


/* External Symbols from Linker Script */
extern uint32_t __usbh_class_info_start__;
extern uint32_t __usbh_class_info_end__;

struct usbh_class_info *usbh_class_info_table_begin = NULL;
struct usbh_class_info *usbh_class_info_table_end = NULL;

usb_slist_t g_bus_head = USB_SLIST_OBJECT_INIT(g_bus_head);

USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX uint8_t ep0_request_buffer[CONFIG_USBHOST_MAX_BUS][USB_ALIGN_UP(CONFIG_USBHOST_REQUEST_BUFFER_LEN, CONFIG_USB_ALIGN_SIZE)];
USB_NOCACHE_RAM_SECTION USB_MEM_ALIGNX struct usb_setup_packet g_setup_buffer[CONFIG_USBHOST_MAX_BUS][CONFIG_USBHOST_MAX_EXTHUBS + 1][CONFIG_USBHOST_MAX_EHPORTS];

struct usbh_bus g_usbhost_bus[CONFIG_USBHOST_MAX_BUS];

/* general descriptor field offsets */
#define DESC_bLength         0 /** Length offset */
#define DESC_bDescriptorType 1 /** Descriptor type offset */

#define USB_DEV_ADDR_MAX         0x7f
#define USB_DEV_ADDR_MARK_OFFSET 5
#define USB_DEV_ADDR_MARK_MASK   0x1f

static int usbh_allocate_devaddr(struct usbh_devaddr_map *devgen)
{
    uint8_t startaddr = devgen->next;
    uint8_t devaddr;
    int index;
    int bitno;

    for (;;) {
        devaddr = devgen->next;
        if (devgen->next >= 0x7f) {
            devgen->next = 2;
        } else {
            devgen->next++;
        }

        index = devaddr >> 5;
        bitno = devaddr & 0x1f;
        if ((devgen->alloctab[index] & (1 << bitno)) == 0) {
            devgen->alloctab[index] |= (1 << bitno);
            return (int)devaddr;
        }

        if (startaddr == devaddr) {
            return -USB_ERR_NOMEM;
        }
    }
}

static int __usbh_free_devaddr(struct usbh_devaddr_map *devgen, uint8_t devaddr)
{
    int index;
    int bitno;

    if ((devaddr > 0) && (devaddr < USB_DEV_ADDR_MAX)) {
        index = devaddr >> USB_DEV_ADDR_MARK_OFFSET;
        bitno = devaddr & USB_DEV_ADDR_MARK_MASK;

        /* Free the address  */
        if ((devgen->alloctab[index] |= (1 << bitno)) != 0) {
            devgen->alloctab[index] &= ~(1 << bitno);
        } else {
            return -1;
        }

        if (devaddr < devgen->next) {
            devgen->next = devaddr;
        }
    }

    return 0;
}

static int usbh_free_devaddr(struct usbh_hubport *hport)
{
    if (hport->dev_addr > 0) {
        __usbh_free_devaddr(&hport->bus->devgen, hport->dev_addr);
    }
    return 0;
}

static const struct usbh_class_driver *usbh_find_class_driver(uint8_t class, uint8_t subclass, uint8_t protocol,
                                                              uint16_t vid, uint16_t pid)
{
    struct usbh_class_info *index = NULL;

    for (index = usbh_class_info_table_begin; index < usbh_class_info_table_end; index++) {
        /* First prioritize VID/PID match */
        if (index->match_flags & USB_CLASS_MATCH_VID_PID && index->id_table) {
            for (uint32_t i = 0; index->id_table[i][0] != 0x0000; i++) {
                if (index->id_table[i][0] == vid && index->id_table[i][1] == pid) {
                    return index->class_driver;
                }
            }
            continue;  // Move to the next class if VID/PID doesn't match
        }

        /* Then match based on class, subclass, and protocol */
        if ((index->match_flags & USB_CLASS_MATCH_INTF_CLASS) && (index->class != class)) {
            continue;
        }
        if ((index->match_flags & USB_CLASS_MATCH_INTF_SUBCLASS) && (index->subclass != subclass)) {
            continue;
        }
        if ((index->match_flags & USB_CLASS_MATCH_INTF_PROTOCOL) && (index->protocol != protocol)) {
            continue;
        }
        return index->class_driver;
    }
    return NULL;
}


static int parse_device_descriptor(struct usbh_hubport *hport, struct usb_device_descriptor *desc, uint16_t length)
{
    if (desc->bLength != USB_SIZEOF_DEVICE_DESC) {
        USB_LOG_ERR("invalid device bLength 0x%02x\r\n", desc->bLength);
        return -USB_ERR_INVAL;
    } else if (desc->bDescriptorType != USB_DESCRIPTOR_TYPE_DEVICE) {
        USB_LOG_ERR("unexpected device descriptor 0x%02x\r\n", desc->bDescriptorType);
        return -USB_ERR_INVAL;
    } else {
        if (length <= 8) {
            return 0;
        }
#if 0
        USB_LOG_DBG("Device Descriptor:\r\n");
        USB_LOG_DBG("bLength: 0x%02x           \r\n", desc->bLength);
        USB_LOG_DBG("bDescriptorType: 0x%02x   \r\n", desc->bDescriptorType);
        USB_LOG_DBG("bcdUSB: 0x%04x            \r\n", desc->bcdUSB);
        USB_LOG_DBG("bDeviceClass: 0x%02x      \r\n", desc->bDeviceClass);
        USB_LOG_DBG("bDeviceSubClass: 0x%02x   \r\n", desc->bDeviceSubClass);
        USB_LOG_DBG("bDeviceProtocol: 0x%02x   \r\n", desc->bDeviceProtocol);
        USB_LOG_DBG("bMaxPacketSize0: 0x%02x   \r\n", desc->bMaxPacketSize0);
        USB_LOG_DBG("idVendor: 0x%04x          \r\n", desc->idVendor);
        USB_LOG_DBG("idProduct: 0x%04x         \r\n", desc->idProduct);
        USB_LOG_DBG("bcdDevice: 0x%04x         \r\n", desc->bcdDevice);
        USB_LOG_DBG("iManufacturer: 0x%02x     \r\n", desc->iManufacturer);
        USB_LOG_DBG("iProduct: 0x%02x          \r\n", desc->iProduct);
        USB_LOG_DBG("iSerialNumber: 0x%02x     \r\n", desc->iSerialNumber);
        USB_LOG_DBG("bNumConfigurations: 0x%02x\r\n", desc->bNumConfigurations);
#endif
        hport->device_desc.bLength = desc->bLength;
        hport->device_desc.bDescriptorType = desc->bDescriptorType;
        hport->device_desc.bcdUSB = desc->bcdUSB;
        hport->device_desc.bDeviceClass = desc->bDeviceClass;
        hport->device_desc.bDeviceSubClass = desc->bDeviceSubClass;
        hport->device_desc.bDeviceProtocol = desc->bDeviceProtocol;
        hport->device_desc.bMaxPacketSize0 = desc->bMaxPacketSize0;
        hport->device_desc.idVendor = desc->idVendor;
        hport->device_desc.idProduct = desc->idProduct;
        hport->device_desc.bcdDevice = desc->bcdDevice;
        hport->device_desc.iManufacturer = desc->iManufacturer;
        hport->device_desc.iProduct = desc->iProduct;
        hport->device_desc.iSerialNumber = desc->iSerialNumber;
        hport->device_desc.bNumConfigurations = desc->bNumConfigurations;
    }
    return 0;
}

static char log_buffer[1024];

static int parse_config_descriptor(struct usbh_hubport *hport, struct usb_configuration_descriptor *desc, uint16_t length)
{
    struct usb_interface_descriptor *intf_desc;
    struct usb_endpoint_descriptor *ep_desc;
    uint8_t cur_alt_setting = 0xff;
    uint8_t cur_iface = 0xff;
    uint8_t cur_ep = 0xff;
    uint8_t cur_ep_num = 0xff;
    uint32_t desc_len = 0;
    uint8_t *p;

    if (desc->bLength != USB_SIZEOF_CONFIG_DESC) {
        // snprintf(log_buffer, sizeof(log_buffer), "\n\nInvalid config bLength 0x%02x\n\n", desc->bLength);
        // sendMessage0((uint8_t *)log_buffer, strlen(log_buffer));
        return -USB_ERR_INVAL;
    } else if (desc->bDescriptorType != USB_DESCRIPTOR_TYPE_CONFIGURATION) {
        // snprintf(log_buffer, sizeof(log_buffer), "\n\nUnexpected config descriptor 0x%02x\n\n", desc->bDescriptorType);
        // sendMessage0((uint8_t *)log_buffer, strlen(log_buffer));
        return -USB_ERR_INVAL;
    } else {
        if (length <= USB_SIZEOF_CONFIG_DESC) {
            // snprintf(log_buffer, sizeof(log_buffer), "\n\nConfiguration descriptor length too small or zero (length = %u)\n\n", length);
            // sendMessage0((uint8_t *)log_buffer, strlen(log_buffer));
            return 0;
        }

        hport->config.config_desc.bLength = desc->bLength;
        hport->config.config_desc.bDescriptorType = desc->bDescriptorType;
        hport->config.config_desc.wTotalLength = desc->wTotalLength;
        hport->config.config_desc.bNumInterfaces = desc->bNumInterfaces;
        hport->config.config_desc.bConfigurationValue = desc->bConfigurationValue;
        hport->config.config_desc.iConfiguration = desc->iConfiguration;
        hport->config.config_desc.bmAttributes = desc->bmAttributes;
        hport->config.config_desc.bMaxPower = desc->bMaxPower;

        p = (uint8_t *)desc;
        p += USB_SIZEOF_CONFIG_DESC;
        desc_len = USB_SIZEOF_CONFIG_DESC;

        memset(hport->config.intf, 0, sizeof(struct usbh_interface) * CONFIG_USBHOST_MAX_INTERFACES);

        while (p[DESC_bLength] && (desc_len <= length)) {
            // snprintf(log_buffer, sizeof(log_buffer), "\n\nProcessing descriptor at offset %lu, type 0x%02x, length 0x%02x\n\n",
            //          (unsigned long)desc_len, p[DESC_bDescriptorType], p[DESC_bLength]);
            // sendMessage0((uint8_t *)log_buffer, strlen(log_buffer));

            switch (p[DESC_bDescriptorType]) {
                case USB_DESCRIPTOR_TYPE_INTERFACE:
                    intf_desc = (struct usb_interface_descriptor *)p;
                    cur_iface = intf_desc->bInterfaceNumber;
                    cur_alt_setting = intf_desc->bAlternateSetting;
                    cur_ep_num = intf_desc->bNumEndpoints;
                    cur_ep = 0;

                    // snprintf(log_buffer, sizeof(log_buffer),
                    //          "\n\nParsed Interface Descriptor at offset %lu:\nInterface Number %u, Alternate Setting %u, Number of Endpoints %u\nClass 0x%02x, Subclass 0x%02x, Protocol 0x%02x\n\n",
                    //          (unsigned long)desc_len, intf_desc->bInterfaceNumber, intf_desc->bAlternateSetting, intf_desc->bNumEndpoints,
                    //          intf_desc->bInterfaceClass, intf_desc->bInterfaceSubClass, intf_desc->bInterfaceProtocol);
                    // sendMessage0((uint8_t *)log_buffer, strlen(log_buffer));

                    if (cur_iface >= CONFIG_USBHOST_MAX_INTERFACES) {
                        // snprintf(log_buffer, sizeof(log_buffer), "\n\nInterface number overflow at offset %lu: %u\n\n", (unsigned long)desc_len, cur_iface);
                        // sendMessage0((uint8_t *)log_buffer, strlen(log_buffer));
                        return -USB_ERR_INVAL;
                    }

                    if (cur_alt_setting >= CONFIG_USBHOST_MAX_INTF_ALTSETTINGS) {
                        // snprintf(log_buffer, sizeof(log_buffer), "\n\nInterface alt setting overflow at offset %lu: %u\n\n", (unsigned long)desc_len, cur_alt_setting);
                        // sendMessage0((uint8_t *)log_buffer, strlen(log_buffer));
                        return -USB_ERR_INVAL;
                    }

                    if (cur_ep_num > CONFIG_USBHOST_MAX_ENDPOINTS) {
                        // snprintf(log_buffer, sizeof(log_buffer), "\n\nEndpoint number overflow at offset %lu: %u\n\n", (unsigned long)desc_len, cur_ep_num);
                        // sendMessage0((uint8_t *)log_buffer, strlen(log_buffer));
                        return -USB_ERR_INVAL;
                    }

                    memcpy(&hport->config.intf[cur_iface].altsetting[cur_alt_setting].intf_desc, intf_desc, sizeof(struct usb_interface_descriptor));
                    hport->config.intf[cur_iface].altsetting_num = cur_alt_setting + 1;
                    break;

                case USB_DESCRIPTOR_TYPE_ENDPOINT:
                    ep_desc = (struct usb_endpoint_descriptor *)p;
                    // snprintf(log_buffer, sizeof(log_buffer),
                    //          "\n\nParsed Endpoint Descriptor at offset %lu:\nAddress 0x%02x, Max Packet Size %u, Interval %u\n\n",
                    //          (unsigned long)desc_len, ep_desc->bEndpointAddress, ep_desc->wMaxPacketSize, ep_desc->bInterval);
                    // sendMessage0((uint8_t *)log_buffer, strlen(log_buffer));

                    if (cur_iface >= CONFIG_USBHOST_MAX_INTERFACES || cur_alt_setting >= CONFIG_USBHOST_MAX_INTF_ALTSETTINGS || cur_ep >= CONFIG_USBHOST_MAX_ENDPOINTS) {
                        // snprintf(log_buffer, sizeof(log_buffer), "\n\nEndpoint descriptor overflow at offset %lu\n\n", (unsigned long)desc_len);
                        // sendMessage0((uint8_t *)log_buffer, strlen(log_buffer));
                        return -USB_ERR_INVAL;
                    }


                    if (ep_desc->bInterval != 1) {
                        ep_desc->bInterval = 1;
                    }


                    memcpy(&hport->config.intf[cur_iface].altsetting[cur_alt_setting].ep[cur_ep].ep_desc, ep_desc, sizeof(struct usb_endpoint_descriptor));
                    cur_ep++;
                    break;

                default:
                    // snprintf(log_buffer, sizeof(log_buffer), "\n\nSkipping unrecognized descriptor type 0x%02x at offset %lu\n\n", p[DESC_bDescriptorType], (unsigned long)desc_len);
                    // sendMessage0((uint8_t *)log_buffer, strlen(log_buffer));
                    break;
            }

            p += p[DESC_bLength];
            desc_len += p[DESC_bLength];
        }

        // snprintf(log_buffer, sizeof(log_buffer), "\n\nCompleted parsing configuration descriptor. Interfaces parsed.\n\n");
        // sendMessage0((uint8_t *)log_buffer, strlen(log_buffer));
    }

    return 0;
}






static void usbh_print_hubport_info(struct usbh_hubport *hport)
{
    USB_LOG_RAW("Device Descriptor:\r\n");
    USB_LOG_RAW("bLength: 0x%02x           \r\n", hport->device_desc.bLength);
    USB_LOG_RAW("bDescriptorType: 0x%02x   \r\n", hport->device_desc.bDescriptorType);
    USB_LOG_RAW("bcdUSB: 0x%04x            \r\n", hport->device_desc.bcdUSB);
    USB_LOG_RAW("bDeviceClass: 0x%02x      \r\n", hport->device_desc.bDeviceClass);
    USB_LOG_RAW("bDeviceSubClass: 0x%02x   \r\n", hport->device_desc.bDeviceSubClass);
    USB_LOG_RAW("bDeviceProtocol: 0x%02x   \r\n", hport->device_desc.bDeviceProtocol);
    USB_LOG_RAW("bMaxPacketSize0: 0x%02x   \r\n", hport->device_desc.bMaxPacketSize0);
    USB_LOG_RAW("idVendor: 0x%04x          \r\n", hport->device_desc.idVendor);
    USB_LOG_RAW("idProduct: 0x%04x         \r\n", hport->device_desc.idProduct);
    USB_LOG_RAW("bcdDevice: 0x%04x         \r\n", hport->device_desc.bcdDevice);
    USB_LOG_RAW("iManufacturer: 0x%02x     \r\n", hport->device_desc.iManufacturer);
    USB_LOG_RAW("iProduct: 0x%02x          \r\n", hport->device_desc.iProduct);
    USB_LOG_RAW("iSerialNumber: 0x%02x     \r\n", hport->device_desc.iSerialNumber);
    USB_LOG_RAW("bNumConfigurations: 0x%02x\r\n", hport->device_desc.bNumConfigurations);

    USB_LOG_RAW("Config Descriptor:\r\n");
    USB_LOG_RAW("bLength: 0x%02x             \r\n", hport->config.config_desc.bLength);
    USB_LOG_RAW("bDescriptorType: 0x%02x     \r\n", hport->config.config_desc.bDescriptorType);
    USB_LOG_RAW("wTotalLength: 0x%04x        \r\n", hport->config.config_desc.wTotalLength);
    USB_LOG_RAW("bNumInterfaces: 0x%02x      \r\n", hport->config.config_desc.bNumInterfaces);
    USB_LOG_RAW("bConfigurationValue: 0x%02x \r\n", hport->config.config_desc.bConfigurationValue);
    USB_LOG_RAW("iConfiguration: 0x%02x      \r\n", hport->config.config_desc.iConfiguration);
    USB_LOG_RAW("bmAttributes: 0x%02x        \r\n", hport->config.config_desc.bmAttributes);
    USB_LOG_RAW("bMaxPower: 0x%02x           \r\n", hport->config.config_desc.bMaxPower);

    for (uint8_t i = 0; i < hport->config.config_desc.bNumInterfaces; i++) {
        for (uint8_t j = 0; j < hport->config.intf[i].altsetting_num; j++) {
            USB_LOG_RAW("\tInterface Descriptor:\r\n");
            USB_LOG_RAW("\tbLength: 0x%02x            \r\n", hport->config.intf[i].altsetting[j].intf_desc.bLength);
            USB_LOG_RAW("\tbDescriptorType: 0x%02x    \r\n", hport->config.intf[i].altsetting[j].intf_desc.bDescriptorType);
            USB_LOG_RAW("\tbInterfaceNumber: 0x%02x   \r\n", hport->config.intf[i].altsetting[j].intf_desc.bInterfaceNumber);
            USB_LOG_RAW("\tbAlternateSetting: 0x%02x  \r\n", hport->config.intf[i].altsetting[j].intf_desc.bAlternateSetting);
            USB_LOG_RAW("\tbNumEndpoints: 0x%02x      \r\n", hport->config.intf[i].altsetting[j].intf_desc.bNumEndpoints);
            USB_LOG_RAW("\tbInterfaceClass: 0x%02x    \r\n", hport->config.intf[i].altsetting[j].intf_desc.bInterfaceClass);
            USB_LOG_RAW("\tbInterfaceSubClass: 0x%02x \r\n", hport->config.intf[i].altsetting[j].intf_desc.bInterfaceSubClass);
            USB_LOG_RAW("\tbInterfaceProtocol: 0x%02x \r\n", hport->config.intf[i].altsetting[j].intf_desc.bInterfaceProtocol);
            USB_LOG_RAW("\tiInterface: 0x%02x         \r\n", hport->config.intf[i].altsetting[j].intf_desc.iInterface);

            for (uint8_t k = 0; k < hport->config.intf[i].altsetting[j].intf_desc.bNumEndpoints; k++) {
                USB_LOG_RAW("\t\tEndpoint Descriptor:\r\n");
                USB_LOG_RAW("\t\tbLength: 0x%02x          \r\n", hport->config.intf[i].altsetting[j].ep[k].ep_desc.bLength);
                USB_LOG_RAW("\t\tbDescriptorType: 0x%02x  \r\n", hport->config.intf[i].altsetting[j].ep[k].ep_desc.bDescriptorType);
                USB_LOG_RAW("\t\tbEndpointAddress: 0x%02x \r\n", hport->config.intf[i].altsetting[j].ep[k].ep_desc.bEndpointAddress);
                USB_LOG_RAW("\t\tbmAttributes: 0x%02x     \r\n", hport->config.intf[i].altsetting[j].ep[k].ep_desc.bmAttributes);
                USB_LOG_RAW("\t\twMaxPacketSize: 0x%04x   \r\n", hport->config.intf[i].altsetting[j].ep[k].ep_desc.wMaxPacketSize);
                USB_LOG_RAW("\t\tbInterval: 0x%02x        \r\n", hport->config.intf[i].altsetting[j].ep[k].ep_desc.bInterval);
            }
        }
    }
}

static int usbh_get_default_mps(int speed)
{
    switch (speed) {
        case USB_SPEED_LOW: /* For low speed, we use 8 bytes */
            return 8;
        case USB_SPEED_FULL: /* For full or high speed, we use 64 bytes */
        case USB_SPEED_HIGH:
            return 64;
        case USB_SPEED_SUPER: /* For super speed , we must use 512 bytes */
        case USB_SPEED_SUPER_PLUS:
            return 512;
        default:
            return 64;
    }
}

// Shared buffer for formatted output
#define TEMP_BUFFER_SIZE 1024
char temp_buffer[TEMP_BUFFER_SIZE];

// Helper macro to send formatted strings to the queue
#define SEND_FORMATTED_STRING(format, ...)                                \
    do {                                                                 \
        int len = snprintf(temp_buffer, sizeof(temp_buffer), format, ##__VA_ARGS__); \
        if (len > 0) {                                                   \
            sendMessage0((uint8_t *)temp_buffer, (uint16_t)len);         \
        }                                                                \
    } while (0)

// Helper function to send raw bytes in hexadecimal format
void SendRawBytes(const uint8_t *data, uint16_t length) {
    uint16_t pos = 0;
    temp_buffer[0] = '\0'; // Initialize the buffer

    for (uint16_t i = 0; i < length; i++) {
        pos += snprintf(temp_buffer + pos,
                        sizeof(temp_buffer) - pos,
                        "0x%02X ", data[i]);
        if ((i + 1) % 16 == 0) {
            pos += snprintf(temp_buffer + pos,
                            sizeof(temp_buffer) - pos,
                            "\n");
        }
        // Prevent buffer overflow
        if (pos >= sizeof(temp_buffer) - 5) { // Leave space for "\n\n\0"
            break;
        }
    }
    // Add double newline at the end
    snprintf(temp_buffer + pos, sizeof(temp_buffer) - pos, "\n\n");
    sendMessage0((uint8_t *)temp_buffer, (uint16_t)strlen(temp_buffer));
}

// Function to print string descriptors as raw bytes
void PrintStringDescriptorAsHex(const uint8_t *data, size_t length, const char *descriptor_name) {
    uint16_t pos = 0;
    temp_buffer[0] = '\0'; // Initialize the buffer

    pos += snprintf(temp_buffer + pos, sizeof(temp_buffer) - pos, "%s:\n", descriptor_name);

    for (size_t i = 0; i < length; i++) {
        pos += snprintf(temp_buffer + pos, sizeof(temp_buffer) - pos, "0x%02X ", data[i]);
        if ((i + 1) % 16 == 0) {
            pos += snprintf(temp_buffer + pos, sizeof(temp_buffer) - pos, "\n");
        }
        if (pos >= sizeof(temp_buffer) - 5) { // Leave space for "\n\n\0"
            break;
        }
    }

    snprintf(temp_buffer + pos, sizeof(temp_buffer) - pos, "\n\n");
    sendMessage0((uint8_t *)temp_buffer, (uint16_t)strlen(temp_buffer));
}

// Helper function to print all parsed information
void PrintEverything(struct usbh_hubport *hport)
{
    // Format Device Descriptor
    SEND_FORMATTED_STRING(
        "===== Device Descriptor =====\n"
        "bcdUSB: 0x%04x\n"
        "bDeviceClass: 0x%02x\n"
        "bDeviceSubClass: 0x%02x\n"
        "bDeviceProtocol: 0x%02x\n"
        "idVendor: 0x%04x\n"
        "idProduct: 0x%04x\n"
        "bcdDevice: 0x%04x\n"
        "iManufacturer: %d\n"
        "iProduct: %d\n"
        "iSerialNumber: %d\n"
        "bNumConfigurations: %d\n\n",
        hport->device_desc.bcdUSB,
        hport->device_desc.bDeviceClass,
        hport->device_desc.bDeviceSubClass,
        hport->device_desc.bDeviceProtocol,
        hport->device_desc.idVendor,
        hport->device_desc.idProduct,
        hport->device_desc.bcdDevice,
        hport->device_desc.iManufacturer,
        hport->device_desc.iProduct,
        hport->device_desc.iSerialNumber,
        hport->device_desc.bNumConfigurations
    );

    // Format Configuration Descriptor
    SEND_FORMATTED_STRING(
        "===== Configuration Descriptor =====\n"
        "wTotalLength: %d\n"
        "bNumInterfaces: %d\n"
        "bConfigurationValue: %d\n"
        "iConfiguration: %d\n"
        "bmAttributes: 0x%02x\n"
        "bMaxPower: %d mA\n\n",
        hport->config.config_desc.wTotalLength,
        hport->config.config_desc.bNumInterfaces,
        hport->config.config_desc.bConfigurationValue,
        hport->config.config_desc.iConfiguration,
        hport->config.config_desc.bmAttributes,
        (hport->config.config_desc.bMaxPower * 2) // bMaxPower is in 2mA units
    );

    // Loop through each Interface Descriptor
    for (int i = 0; i < hport->config.config_desc.bNumInterfaces; i++) {
        struct usb_interface_descriptor *intf_desc = &hport->config.intf[i].altsetting[0].intf_desc;

        SEND_FORMATTED_STRING(
            "===== Interface Descriptor %d =====\n"
            "bInterfaceNumber: %d\n"
            "bAlternateSetting: %d\n"
            "bNumEndpoints: %d\n"
            "bInterfaceClass: 0x%02x\n"
            "bInterfaceSubClass: 0x%02x\n"
            "bInterfaceProtocol: 0x%02x\n"
            "iInterface: %d\n\n",
            i,
            intf_desc->bInterfaceNumber,
            intf_desc->bAlternateSetting,
            intf_desc->bNumEndpoints,
            intf_desc->bInterfaceClass,
            intf_desc->bInterfaceSubClass,
            intf_desc->bInterfaceProtocol,
            intf_desc->iInterface
        );

        // Print Endpoint Descriptors
        for (int ep = 0; ep < intf_desc->bNumEndpoints; ep++) {
            struct usb_endpoint_descriptor *ep_desc = &hport->config.intf[i].altsetting[0].ep[ep].ep_desc;

            SEND_FORMATTED_STRING(
                "----- Endpoint Descriptor %d -----\n"
                "bEndpointAddress: 0x%02x\n"
                "bmAttributes: 0x%02x\n"
                "wMaxPacketSize: %d\n"
                "bInterval: %d\n\n",
                ep,
                ep_desc->bEndpointAddress,
                ep_desc->bmAttributes,
                ep_desc->wMaxPacketSize,
                ep_desc->bInterval
            );
        }
    }

    // Format String Descriptors
    SEND_FORMATTED_STRING("===== String Descriptors =====\n");

    // Print String Descriptors using their sizes
    PrintStringDescriptorAsHex(hport->langid_str, hport->langid_str_size, "Language ID");
    PrintStringDescriptorAsHex(hport->manufacturer_str, hport->manufacturer_str_size, "Manufacturer");
    PrintStringDescriptorAsHex(hport->product_str, hport->product_str_size, "Product");
    PrintStringDescriptorAsHex(hport->serialnumber_str, hport->serialnumber_str_size, "Serial Number");

    // Print Custom Descriptors using their respective sizes
    PrintStringDescriptorAsHex(hport->custom1_str, hport->custom1_str_size, "Custom Descriptor 1");
    PrintStringDescriptorAsHex(hport->custom2_str, hport->custom2_str_size, "Custom Descriptor 2");
    PrintStringDescriptorAsHex(hport->custom3_str, hport->custom3_str_size, "Custom Descriptor 3");
    PrintStringDescriptorAsHex(hport->custom4_str, hport->custom4_str_size, "Custom Descriptor 4");
    PrintStringDescriptorAsHex(hport->custom5_str, hport->custom5_str_size, "Custom Descriptor 5");
    PrintStringDescriptorAsHex(hport->custom6_str, hport->custom6_str_size, "Custom Descriptor 6");
    PrintStringDescriptorAsHex(hport->custom7_str, hport->custom7_str_size, "Custom Descriptor 7");
    PrintStringDescriptorAsHex(hport->custom8_str, hport->custom8_str_size, "Custom Descriptor 8");

    // Format Raw Configuration Descriptor
    SendRawBytes(hport->raw_config_desc, hport->config.config_desc.wTotalLength);
}




int usbh_enumerate(struct usbh_hubport *hport)
{
    struct usb_interface_descriptor *intf_desc;
    struct usb_setup_packet *setup;
    struct usb_device_descriptor *dev_desc;
    struct usb_endpoint_descriptor *ep;
    int dev_addr;
    uint16_t ep_mps;
    uint8_t config_value;
    uint8_t config_index;
    int ret;

    hport->setup = &g_setup_buffer[hport->bus->busid][hport->parent->index - 1][hport->port - 1];
    setup = hport->setup;
    ep = &hport->ep0;

    /* Config EP0 mps from speed */
    ep->bEndpointAddress = 0x00;
    ep->bDescriptorType = USB_DESCRIPTOR_TYPE_ENDPOINT;
    ep->bmAttributes = USB_ENDPOINT_TYPE_CONTROL;
    ep->wMaxPacketSize = usbh_get_default_mps(hport->speed);
    ep->bInterval = 0;
    ep->bLength = 7;

    /* Configure EP0 with zero address */
    hport->dev_addr = 0;

    /* Read the first 8 bytes of the device descriptor */
    setup->bmRequestType = USB_REQUEST_DIR_IN | USB_REQUEST_STANDARD | USB_REQUEST_RECIPIENT_DEVICE;
    setup->bRequest = USB_REQUEST_GET_DESCRIPTOR;
    setup->wValue = (uint16_t)((USB_DESCRIPTOR_TYPE_DEVICE << 8) | 0);
    setup->wIndex = 0;
    setup->wLength = 8;

    ret = usbh_control_transfer(hport, setup, ep0_request_buffer[hport->bus->busid]);
    if (ret < 0) {
        USB_LOG_ERR("Failed to get device descriptor,errorcode:%d\r\n", ret);
        goto errout;
    }

    parse_device_descriptor(hport, (struct usb_device_descriptor *)ep0_request_buffer[hport->bus->busid], 8);

    /* Extract the correct max packetsize from the device descriptor */
    dev_desc = (struct usb_device_descriptor *)ep0_request_buffer[hport->bus->busid];
    if (dev_desc->bcdUSB >= USB_3_0) {
        ep_mps = 1 << dev_desc->bMaxPacketSize0;
    } else {
        ep_mps = dev_desc->bMaxPacketSize0;
    }

    USB_LOG_DBG("Device rev=%04x cls=%02x sub=%02x proto=%02x size=%d\r\n",
                dev_desc->bcdUSB, dev_desc->bDeviceClass, dev_desc->bDeviceSubClass,
                dev_desc->bDeviceProtocol, ep_mps);

    /* Reconfigure EP0 with the correct maximum packet size */
    ep->wMaxPacketSize = ep_mps;

    /* Assign a function address to the device connected to this port */
    dev_addr = usbh_allocate_devaddr(&hport->bus->devgen);
    if (dev_addr < 0) {
        USB_LOG_ERR("Failed to allocate devaddr,errorcode:%d\r\n", ret);
        goto errout;
    }

    /* Set the USB device address */
    setup->bmRequestType = USB_REQUEST_DIR_OUT | USB_REQUEST_STANDARD | USB_REQUEST_RECIPIENT_DEVICE;
    setup->bRequest = USB_REQUEST_SET_ADDRESS;
    setup->wValue = dev_addr;
    setup->wIndex = 0;
    setup->wLength = 0;

    ret = usbh_control_transfer(hport, setup, NULL);
    if (ret < 0) {
        USB_LOG_ERR("Failed to set devaddr,errorcode:%d\r\n", ret);
        goto errout;
    }

    /* Wait device set address completely */
    usb_osal_msleep(2);

    /*Reconfigure EP0 with the correct address */
    hport->dev_addr = dev_addr;

    /* Read the full device descriptor */
    setup->bmRequestType = USB_REQUEST_DIR_IN | USB_REQUEST_STANDARD | USB_REQUEST_RECIPIENT_DEVICE;
    setup->bRequest = USB_REQUEST_GET_DESCRIPTOR;
    setup->wValue = (uint16_t)((USB_DESCRIPTOR_TYPE_DEVICE << 8) | 0);
    setup->wIndex = 0;
    setup->wLength = USB_SIZEOF_DEVICE_DESC;

    ret = usbh_control_transfer(hport, setup, ep0_request_buffer[hport->bus->busid]);
    if (ret < 0) {
        USB_LOG_ERR("Failed to get full device descriptor,errorcode:%d\r\n", ret);
        goto errout;
    }

    parse_device_descriptor(hport, (struct usb_device_descriptor *)ep0_request_buffer[hport->bus->busid], USB_SIZEOF_DEVICE_DESC);
    USB_LOG_INFO("New device found,idVendor:%04x,idProduct:%04x,bcdDevice:%04x\r\n",
                 ((struct usb_device_descriptor *)ep0_request_buffer[hport->bus->busid])->idVendor,
                 ((struct usb_device_descriptor *)ep0_request_buffer[hport->bus->busid])->idProduct,
                 ((struct usb_device_descriptor *)ep0_request_buffer[hport->bus->busid])->bcdDevice);

    USB_LOG_INFO("The device has %d bNumConfigurations\r\n", ((struct usb_device_descriptor *)ep0_request_buffer[hport->bus->busid])->bNumConfigurations);

    config_index = 0;
    USB_LOG_DBG("The device selects config %d\r\n", config_index);

    /* Read the first 9 bytes of the config descriptor */
    setup->bmRequestType = USB_REQUEST_DIR_IN | USB_REQUEST_STANDARD | USB_REQUEST_RECIPIENT_DEVICE;
    setup->bRequest = USB_REQUEST_GET_DESCRIPTOR;
    setup->wValue = (uint16_t)((USB_DESCRIPTOR_TYPE_CONFIGURATION << 8) | config_index);
    setup->wIndex = 0;
    setup->wLength = USB_SIZEOF_CONFIG_DESC;

    ret = usbh_control_transfer(hport, setup, ep0_request_buffer[hport->bus->busid]);
    if (ret < 0) {
        USB_LOG_ERR("Failed to get config descriptor,errorcode:%d\r\n", ret);
        goto errout;
    }

    parse_config_descriptor(hport, (struct usb_configuration_descriptor *)ep0_request_buffer[hport->bus->busid], USB_SIZEOF_CONFIG_DESC);

    /* Read the full size of the configuration data */
    uint16_t wTotalLength = ((struct usb_configuration_descriptor *)ep0_request_buffer[hport->bus->busid])->wTotalLength;

    if (wTotalLength > CONFIG_USBHOST_REQUEST_BUFFER_LEN) {
        ret = -USB_ERR_NOMEM;
        USB_LOG_ERR("wTotalLength %d is overflow, default is %d\r\n", wTotalLength, CONFIG_USBHOST_REQUEST_BUFFER_LEN);
        goto errout;
    }

    setup->bmRequestType = USB_REQUEST_DIR_IN | USB_REQUEST_STANDARD | USB_REQUEST_RECIPIENT_DEVICE;
    setup->bRequest = USB_REQUEST_GET_DESCRIPTOR;
    setup->wValue = (uint16_t)((USB_DESCRIPTOR_TYPE_CONFIGURATION << 8) | config_index);
    setup->wIndex = 0;
    setup->wLength = wTotalLength;

    ret = usbh_control_transfer(hport, setup, ep0_request_buffer[hport->bus->busid]);
    if (ret < 0) {
        USB_LOG_ERR("Failed to get full config descriptor,errorcode:%d\r\n", ret);
        goto errout;
    }

    /* Parse the configuration descriptor from ep0_request_buffer */
ret = parse_config_descriptor(hport, (struct usb_configuration_descriptor *)ep0_request_buffer[hport->bus->busid], wTotalLength);
if (ret < 0) {
    USB_LOG_ERR("Parse config fail\r\n");
    goto errout;
}
USB_LOG_INFO("The device has %d interfaces\r\n", ((struct usb_configuration_descriptor *)ep0_request_buffer[hport->bus->busid])->bNumInterfaces);

/* Log the full raw bytes of the configuration descriptor */
//USB_LOG_INFO("Configuration descriptor raw bytes (%d bytes):\r\n", wTotalLength);
//for (int i = 0; i < wTotalLength; i++) {
//    USB_LOG_INFO("0x%02X ", ep0_request_buffer[hport->bus->busid][i]);
//    if ((i + 1) % 16 == 0) {
//        USB_LOG_INFO("\r\n");  // New line every 16 bytes for readability
//    }
//}
//if (wTotalLength % 16 != 0) {
//    USB_LOG_INFO("\r\n");  // Ensure final newline if the last line is incomplete
//}

/* Allocate memory for raw_config_desc and copy the data */
hport->raw_config_desc = usb_osal_malloc(wTotalLength);
if (hport->raw_config_desc == NULL) {
    ret = -USB_ERR_NOMEM;
    USB_LOG_ERR("No memory to alloc for raw_config_desc\r\n");
    goto errout;
}

config_value = ((struct usb_configuration_descriptor *)ep0_request_buffer[hport->bus->busid])->bConfigurationValue;

memcpy(hport->raw_config_desc, ep0_request_buffer[hport->bus->busid], wTotalLength);
if (!config_finalized) {
    memcpy(hport->config_desc, ep0_request_buffer[hport->bus->busid], wTotalLength);
    config_finalized = true;
}

/* Null-terminate raw_config_desc, if necessary */
hport->raw_config_desc[wTotalLength] = '\0';

/* Print the configuration descriptor bytes from config_desc */
// USB_LOG_INFO("Configuration descriptor from config_desc, %d bytes):\r\n", wTotalLength);
// for (int i = 0; i < wTotalLength; i++) {
//     USB_LOG_INFO("0x%02X ", hport->config_desc[i]);
//     if ((i + 1) % 16 == 0) {
//         USB_LOG_INFO("\r\n"); // New line after every 16 bytes for readability
//     }
// }
// if (wTotalLength % 16 != 0) {
//     USB_LOG_INFO("\r\n"); // Ensure final newline if the last line wasn't a full 16 bytes
// }




#define GET_STRING_DESC_AND_STORE(hport, index, field, field_size)    \
    memset(hport->field, 0, sizeof(hport->field));                    \
    hport->field_size = 0;                                           \
    ret = usbh_get_string_desc(hport, index, hport->field, &hport->field_size); \
    if (ret < 0) {                                                    \
        memset(hport->field, 0, sizeof(hport->field));  /* Set to 0x00 */  \
        hport->field_size = 0;                                        \
    }

/* Updated macro calls with field_size */
GET_STRING_DESC_AND_STORE(hport, USB_STRING_LANGID_INDEX, langid_str, langid_str_size);
GET_STRING_DESC_AND_STORE(hport, USB_STRING_MFC_INDEX, manufacturer_str, manufacturer_str_size);
GET_STRING_DESC_AND_STORE(hport, USB_STRING_PRODUCT_INDEX, product_str, product_str_size);
GET_STRING_DESC_AND_STORE(hport, USB_STRING_SERIAL_INDEX, serialnumber_str, serialnumber_str_size);
GET_STRING_DESC_AND_STORE(hport, USB_STRING_CONFIG_INDEX, config_str, config_str_size);
GET_STRING_DESC_AND_STORE(hport, USB_STRING_INTERFACE_INDEX, interface_str, interface_str_size);
GET_STRING_DESC_AND_STORE(hport, USB_STRING_OS_INDEX, os_str, os_str_size);

GET_STRING_DESC_AND_STORE(hport, USB_STRING_CUSTOM1_INDEX, custom1_str, custom1_str_size);
GET_STRING_DESC_AND_STORE(hport, USB_STRING_CUSTOM2_INDEX, custom2_str, custom2_str_size);
GET_STRING_DESC_AND_STORE(hport, USB_STRING_CUSTOM3_INDEX, custom3_str, custom3_str_size);
GET_STRING_DESC_AND_STORE(hport, USB_STRING_CUSTOM4_INDEX, custom4_str, custom4_str_size);
GET_STRING_DESC_AND_STORE(hport, USB_STRING_CUSTOM5_INDEX, custom5_str, custom5_str_size);
GET_STRING_DESC_AND_STORE(hport, USB_STRING_CUSTOM6_INDEX, custom6_str, custom6_str_size);
GET_STRING_DESC_AND_STORE(hport, USB_STRING_CUSTOM7_INDEX, custom7_str, custom7_str_size);
GET_STRING_DESC_AND_STORE(hport, USB_STRING_CUSTOM8_INDEX, custom8_str, custom8_str_size);


/* Setup USB SET_CONFIGURATION request for the device */
setup->bmRequestType = USB_REQUEST_DIR_OUT | USB_REQUEST_STANDARD | USB_REQUEST_RECIPIENT_DEVICE;
setup->bRequest = USB_REQUEST_SET_CONFIGURATION;
setup->wValue = config_value;  // Configuration value (e.g., the configuration ID you want to set)
setup->wIndex = 0;             // Index for the configuration (usually 0)
setup->wLength = 0;            // No data to be transferred in this request


ret = usbh_control_transfer(hport, setup, NULL);
if (ret < 0) {
    USB_LOG_ERR("Failed to set configuration, error code: %d\r\n", ret);
    //goto errout; RIP
}


    /* Select device configuration 1 */
    setup->bmRequestType = USB_REQUEST_DIR_OUT | USB_REQUEST_STANDARD | USB_REQUEST_RECIPIENT_DEVICE;
    setup->bRequest = USB_REQUEST_SET_CONFIGURATION;
    setup->wValue = config_value;
    setup->wIndex = 0;
    setup->wLength = 0;

    ret = usbh_control_transfer(hport, setup, NULL);
    if (ret < 0) {
        USB_LOG_ERR("Failed to set configuration,errorcode:%d\r\n", ret);
        goto errout;
    }


    setup->bmRequestType = USB_REQUEST_DIR_IN | USB_REQUEST_VENDOR | USB_REQUEST_RECIPIENT_DEVICE;
    setup->bRequest = CONFIG_USBHOST_MSOS_VENDOR_CODE;
    setup->wValue = 0;
    setup->wIndex = 0x0004;
    setup->wLength = 16;

    ret = usbh_control_transfer(hport, setup, ep0_request_buffer[hport->bus->busid]);
    if (ret < 0 && (ret != -USB_ERR_STALL)) {
        USB_LOG_ERR("Failed to get msosv1 compat id,errorcode:%d\r\n", ret);
        goto errout;
    }

    //PrintEverything(hport);

    USB_LOG_INFO("Enumeration success, start loading class driver\r\n");

/* Search supported class driver */
for (uint8_t i = 0; i < hport->config.config_desc.bNumInterfaces; i++) {
    intf_desc = &hport->config.intf[i].altsetting[0].intf_desc;

    /* Log the interface's class, subclass, and protocol */
    USB_LOG_DBG("Checking interface %d: Class 0x%02x, Subclass 0x%02x, Protocol 0x%02x\r\n",
                i, intf_desc->bInterfaceClass, intf_desc->bInterfaceSubClass, intf_desc->bInterfaceProtocol);

const struct usbh_class_driver *class_driver = usbh_find_class_driver(
    intf_desc->bInterfaceClass,
    intf_desc->bInterfaceSubClass,
    intf_desc->bInterfaceProtocol,
    hport->device_desc.idVendor,
    hport->device_desc.idProduct);

    if (class_driver == NULL) {
        USB_LOG_ERR("Do not support Class:0x%02x, Subclass:0x%02x, Protocol:0x%02x\r\n",
                    intf_desc->bInterfaceClass,
                    intf_desc->bInterfaceSubClass,
                    intf_desc->bInterfaceProtocol);
        continue;
    }

    /* Log if the class driver found is the Xbox class driver */
    if (class_driver == &xbox_class_driver) {
        USB_LOG_INFO("Found Xbox class driver for interface %d\r\n", i);
    }

    hport->config.intf[i].class_driver = class_driver;
    USB_LOG_INFO("Loading %s class driver\r\n", class_driver->driver_name);
    ret = CLASS_CONNECT(hport, i);
}

    //xTaskNotifyGive(deviceMonitorTaskHandle);

errout:
    if (hport->raw_config_desc) {
        usb_osal_free(hport->raw_config_desc);
        hport->raw_config_desc = NULL;
    }
    return ret;
}


void usbh_hubport_release(struct usbh_hubport *hport)
{
    if (hport->connected) {
        hport->connected = false;
        usbh_free_devaddr(hport);
        for (uint8_t i = 0; i < hport->config.config_desc.bNumInterfaces; i++) {
            if (hport->config.intf[i].class_driver && hport->config.intf[i].class_driver->disconnect) {
                CLASS_DISCONNECT(hport, i);
            }
        }
        hport->config.config_desc.bNumInterfaces = 0;
        usbh_kill_urb(&hport->ep0_urb);
        if (hport->mutex) {
            usb_osal_mutex_delete(hport->mutex);
        }
    }
}

static void usbh_bus_init(struct usbh_bus *bus, uint8_t busid, uintptr_t reg_base)
{
    memset(bus, 0, sizeof(struct usbh_bus));
    bus->busid = busid;
    bus->hcd.hcd_id = busid;
    bus->hcd.reg_base = reg_base;

    /* devaddr 1 is for roothub */
    bus->devgen.next = 2;

    usb_slist_add_tail(&g_bus_head, &bus->list);
}

int usbh_initialize(uint8_t busid, uintptr_t reg_base)
{
    struct usbh_bus *bus;

    if (busid >= CONFIG_USBHOST_MAX_BUS) {
        USB_LOG_ERR("bus overflow\r\n");
        while (1) {
        }
    }

    bus = &g_usbhost_bus[busid];

    usbh_bus_init(bus, busid, reg_base);

    extern uint32_t __usbh_class_info_start__;
    extern uint32_t __usbh_class_info_end__;
    usbh_class_info_table_begin = (struct usbh_class_info *)&__usbh_class_info_start__;
    usbh_class_info_table_end = (struct usbh_class_info *)&__usbh_class_info_end__;

    usbh_hub_initialize(bus);
    return 0;
}


int usbh_deinitialize(uint8_t busid)
{
    struct usbh_bus *bus;

    bus = &g_usbhost_bus[busid];

    usbh_hub_deinitialize(bus);

    usb_slist_remove(&g_bus_head, &bus->list);

    return 0;
}

int usbh_control_transfer(struct usbh_hubport *hport, struct usb_setup_packet *setup, uint8_t *buffer)
{
    struct usbh_urb *urb;
    int ret;

    urb = &hport->ep0_urb;

    usb_osal_mutex_take(hport->mutex);

    usbh_control_urb_fill(urb, hport, setup, buffer, setup->wLength, CONFIG_USBHOST_CONTROL_TRANSFER_TIMEOUT, NULL, NULL);
    ret = usbh_submit_urb(urb);
    if (ret == 0) {
        ret = urb->actual_length;
    }

    usb_osal_mutex_give(hport->mutex);
    return ret;
}

int usbh_get_string_desc(struct usbh_hubport *hport, uint8_t index, uint8_t *output, uint16_t *size) {
    struct usb_setup_packet *setup = hport->setup;
    int ret;
    uint8_t *src;
    uint8_t *dst;
    uint16_t len;

    /* Setup request for string descriptor */
    setup->bmRequestType = USB_REQUEST_DIR_IN | USB_REQUEST_STANDARD | USB_REQUEST_RECIPIENT_DEVICE;
    setup->bRequest = USB_REQUEST_GET_DESCRIPTOR;
    setup->wValue = (uint16_t)((USB_DESCRIPTOR_TYPE_STRING << 8) | index);
    setup->wIndex = 0x0000;  // Language ID
    setup->wLength = 255;    // Request up to 255 bytes

    // Perform the control transfer to retrieve the descriptor
    ret = usbh_control_transfer(hport, setup, ep0_request_buffer[hport->bus->busid]);
    if (ret < 0) {
        return ret;  // Return error if control transfer fails
    }

    // Copy all bytes exactly as received
    src = ep0_request_buffer[hport->bus->busid];
    dst = output;
    len = src[0];  // First byte specifies the descriptor's total length

    if (len > 255) {  // Sanity check to avoid buffer overflow
        return -EINVAL;
    }

    for (uint16_t i = 0; i < len; i++) {
        dst[i] = src[i];
    }

    if (size) {
        *size = len;
    }

    return 0;
}



int usbh_set_interface(struct usbh_hubport *hport, uint8_t intf, uint8_t altsetting)
{
    struct usb_setup_packet *setup = hport->setup;

    setup->bmRequestType = USB_REQUEST_DIR_OUT | USB_REQUEST_STANDARD | USB_REQUEST_RECIPIENT_INTERFACE;
    setup->bRequest = USB_REQUEST_SET_INTERFACE;
    setup->wValue = altsetting;
    setup->wIndex = intf;
    setup->wLength = 0;

    return usbh_control_transfer(hport, setup, NULL);
}

static void *usbh_list_all_interface_name(struct usbh_hub *hub, const char *devname)
{
    struct usbh_hubport *hport;
    struct usbh_hub *hub_next;
    void *priv;

    for (uint8_t port = 0; port < hub->nports; port++) {
        hport = &hub->child[port];
        if (hport->connected) {
            for (uint8_t itf = 0; itf < hport->config.config_desc.bNumInterfaces; itf++) {
                if (hport->config.intf[itf].class_driver && hport->config.intf[itf].class_driver->driver_name) {
                    if ((strncmp(hport->config.intf[itf].devname, devname, CONFIG_USBHOST_DEV_NAMELEN) == 0) && hport->config.intf[itf].priv)
                        return hport->config.intf[itf].priv;

                    if (strcmp(hport->config.intf[itf].class_driver->driver_name, "hub") == 0) {
                        hub_next = hport->config.intf[itf].priv;

                        if (hub_next && hub_next->connected) {
                            priv = usbh_list_all_interface_name(hub_next, devname);
                            if (priv) {
                                return priv;
                            }
                        }
                    }
                }
            }
        }
    }
    return NULL;
}

static void usbh_list_all_interface_driver(struct usbh_hub *hub)
{
    struct usbh_hubport *hport;
    struct usbh_hub *hub_next;
    const char *speed_table[] = { "error-speed", "low-speed", "full-speed", "high-speed", "wireless-speed", "super-speed", "superplus-speed" };

    for (uint8_t port = 0; port < hub->nports; port++) {
        hport = &hub->child[port];
        if (hport->connected) {
            for (uint8_t itf = 0; itf < hport->config.config_desc.bNumInterfaces; itf++) {
                if (hport->config.intf[itf].class_driver && hport->config.intf[itf].class_driver->driver_name) {
                    for (uint8_t j = 0; j < hub->index; j++) {
                        USB_LOG_RAW("\t");
                    }

                    USB_LOG_RAW("|__Port %u, dev addr:0x%02x, If %u, ClassDriver=%s, %s\r\n",
                                hport->port,
                                hport->dev_addr,
                                itf,
                                hport->config.intf[itf].class_driver->driver_name,
                                speed_table[hport->speed]);

                    if (strcmp(hport->config.intf[itf].class_driver->driver_name, "hub") == 0) {
                        hub_next = hport->config.intf[itf].priv;

                        if (hub_next && hub_next->connected) {
                            usbh_list_all_interface_driver(hub_next);
                        }
                    }
                }
            }
        }
    }
}

static void usbh_list_all_interface_desc(struct usbh_bus *bus, struct usbh_hub *hub)
{
    struct usbh_hubport *hport;
    struct usbh_hub *hub_next;

    for (uint8_t port = 0; port < hub->nports; port++) {
        hport = &hub->child[port];
        if (hport->connected) {
            USB_LOG_RAW("\r\nBus %u, Hub %u, Port %u, dev addr:0x%02x, VID:PID 0x%04x:0x%04x\r\n",
                        bus->busid,
                        hub->index,
                        hport->port,
                        hport->dev_addr,
                        hport->device_desc.idVendor,
                        hport->device_desc.idProduct);
            usbh_print_hubport_info(hport);

            for (uint8_t itf = 0; itf < hport->config.config_desc.bNumInterfaces; itf++) {
                if (hport->config.intf[itf].class_driver && hport->config.intf[itf].class_driver->driver_name) {
                    if (strcmp(hport->config.intf[itf].class_driver->driver_name, "hub") == 0) {
                        hub_next = hport->config.intf[itf].priv;

                        if (hub_next && hub_next->connected) {
                            usbh_list_all_interface_desc(bus, hub_next);
                        }
                    }
                }
            }
        }
    }
}

void *usbh_find_class_instance(const char *devname)
{
    usb_slist_t *bus_list;
    struct usbh_hub *hub;
    struct usbh_bus *bus;
    void *priv;
    size_t flags;

    flags = usb_osal_enter_critical_section();
    usb_slist_for_each(bus_list, &g_bus_head)
    {
        bus = usb_slist_entry(bus_list, struct usbh_bus, list);
        hub = &bus->hcd.roothub;

        priv = usbh_list_all_interface_name(hub, devname);
        if (priv) {
            usb_osal_leave_critical_section(flags);
            return priv;
        }
    }
    usb_osal_leave_critical_section(flags);
    return NULL;
}

int lsusb(int argc, char **argv)
{
    usb_slist_t *bus_list;
    struct usbh_hub *hub;
    struct usbh_bus *bus;
    size_t flags;

    if (argc < 2) {
        USB_LOG_RAW("Usage: lsusb [options]...\r\n");
        USB_LOG_RAW("List USB devices\r\n");
        USB_LOG_RAW("  -v, --verbose\r\n");
        USB_LOG_RAW("      Increase verbosity (show descriptors)\r\n");
        // USB_LOG_RAW("  -s [[bus]:[devnum]]\r\n");
        // USB_LOG_RAW("      Show only devices with specified device and/or bus numbers (in decimal)\r\n");
        // USB_LOG_RAW("  -d vendor:[product]\r\n");
        // USB_LOG_RAW("      Show only devices with the specified vendor and product ID numbers (in hexadecimal)\r\n");
        USB_LOG_RAW("  -t, --tree\r\n");
        USB_LOG_RAW("      Dump the physical USB device hierachy as a tree\r\n");
        USB_LOG_RAW("  -V, --version\r\n");
        USB_LOG_RAW("      Show version of program\r\n");
        USB_LOG_RAW("  -h, --help\r\n");
        USB_LOG_RAW("      Show usage and help\r\n");
        return 0;
    }
    if (argc > 3) {
        return 0;
    }

    flags = usb_osal_enter_critical_section();

    if (strcmp(argv[1], "-V") == 0) {
        USB_LOG_RAW("CherryUSB Version %s\r\n", CHERRYUSB_VERSION_STR);
    }

    if (strcmp(argv[1], "-t") == 0) {
        usb_slist_for_each(bus_list, &g_bus_head)
        {
            bus = usb_slist_entry(bus_list, struct usbh_bus, list);
            hub = &bus->hcd.roothub;

            USB_LOG_RAW("/: Bus %u, Hub %u, ports=%u, is roothub\r\n",
                        bus->busid,
                        hub->index,
                        hub->nports);
            usbh_list_all_interface_driver(hub);
        }
    }

    if (strcmp(argv[1], "-v") == 0) {
        usb_slist_for_each(bus_list, &g_bus_head)
        {
            bus = usb_slist_entry(bus_list, struct usbh_bus, list);
            hub = &bus->hcd.roothub;

            usbh_list_all_interface_desc(bus, hub);
        }
    }

    usb_osal_leave_critical_section(flags);
    return 0;
}
