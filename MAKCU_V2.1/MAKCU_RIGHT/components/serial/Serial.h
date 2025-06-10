#ifndef SERIAL_H
#define SERIAL_H

#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"
#include "driver/uart.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include <stdint.h>
#include "sdkconfig.h"
#include "log1.h"




// ========================================
// Constants and Definitions
// ========================================

#define MAX_FRAME_SIZE     508  
#define FRAME_HEADER_SIZE  2
#define KM_HEADER_SIZE     3 
#define KM_FOOTER_SIZE     6 
#define LENGTH_SIZE        2      
#define HEADER_SIZE        (FRAME_HEADER_SIZE + LENGTH_SIZE) 
#define BUTTON_GPIO GPIO_NUM_0
#define DEBOUNCE_TIME 650
#define RX_BUFFER_SIZE 2048


extern const uint8_t STANDARD_HEADER[FRAME_HEADER_SIZE];
extern const uint8_t LEGACY_HEADER[FRAME_HEADER_SIZE];
extern const uint8_t EP0_HEADER[FRAME_HEADER_SIZE];


typedef struct {
    uint8_t data[MAX_FRAME_SIZE];
    uint16_t length;
    bool is_ep0;
} uart1_fixed_message_t;

typedef struct {
    uint8_t data[MAX_FRAME_SIZE];
    uint16_t length;
    bool is_api;
} uart0_fixed_message_t;

#define FRAME_QUEUE_LENGTH 10  // Adjust length as needed

typedef struct {
    uint16_t length;
    uint8_t data[MAX_FRAME_SIZE];
} uart0_frame_t;

typedef enum {
    UART1_FRAME_EP0,
    UART1_FRAME_STANDARD
} uart1_frame_type_t;

typedef struct {
    uart1_frame_type_t type;
    uint16_t length;
    uint8_t data[MAX_FRAME_SIZE];
} uart1_frame_t;


// ========================================
// Function Prototypes
// ========================================

void Serial0_RX(const uint8_t *data, uint16_t size);
void Serial1_RX(const uint8_t *data, uint16_t size);
void triggerLedFlash(void);
void controlLedTask(void *pvParameters);
void buttonIsrHandler(void *arg);
void setupButtonISR(void);
void uart0_Send(void *pvParameters);
void uart1_Send(void *pvParameters);
void sendMessage1_EP0(const uint8_t *data, uint16_t length);
void uart0_in(void *pvParameters);
void uart1_in(void *pvParameters);
void flushSendQueue_UART0(void);
void flushSendQueue_UART1(void);
void flushSendQueue(void);

void setupSerial(void);
void Change_Serial0(uint32_t baud_rate);
void sendMessage0(const uint8_t *data, uint16_t length, bool use_header);
void sendMessage1(const uint8_t *data, uint16_t length);

extern void EP0_commands(const uint8_t *data, uint16_t size);
extern void triggerLedFlash(void);
extern void rgb_led_flash();
extern esp_err_t nvs_set_baud_rate(const uint8_t *data);
extern bool is_115k;


#endif  // SERIAL_H
