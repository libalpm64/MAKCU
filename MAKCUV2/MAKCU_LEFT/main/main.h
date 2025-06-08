#ifndef MAIN_H
#define MAIN_H

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "storage.h"
#include "parse.h"
#include "d_usb.h"
#include "e_fuse.h"
#include "Commands.h"

#define DEV_FW 0x02

extern void initialize_click();
extern void FrameBuilder_Init(void);
#endif // MAIN_H
