#ifndef MAIN_H
#define MAIN_H


#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "storage.h"
#include "esp_log.h"
#include "usbh_core.h"
#include "usbh_hid.h"
#include "Serial.h"
#include "e_fuse.h"
#include "RGB.h"
#include "log1.h"

#define DEV_FW 0x02

// Function Prototypes
void usbh_hid_poll(void *arg, int nbytes);
void setupSerial(void);
void burnEfuses(void);
void app_main(void);

#endif // MAIN_H
