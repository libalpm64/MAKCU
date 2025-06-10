// main.h

#ifndef MAIN_H
#define MAIN_H

#include "uart_.h"
#include "storage.h"
#include "parse.h"
#include "e_fuse.h"
#include "Commands.h"
#include "w5500.h"


// Function prototypes
void app_main(void);
void burnEfuses(void);
void uart1_protocol_init(void);
void storage_init(void);
void led_init(void);
void setupUart0(void);
void log_init(void);
void FrameBuilder_Init(void);
extern void init_commit_sync(void);
extern void initialize_mouse_commit_task();
extern void initialize_endpoint_descriptors(void);
#endif // MAIN_H
