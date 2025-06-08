#ifndef LOG1_H
#define LOG1_H

#include <stdint.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "Serial.h"
#include "ctype.h"

#define DEFAULT_LOG_LEVEL       NONE // Now correctly recognized

typedef enum {
    NONE = 0,      
    ERROR = 1,     
    WARNING = 2,   
    INFO = 3,      
    DEBUG = 4,     
    RAW = 5        
} LogLevel;


// Logger structure
typedef struct {
    LogLevel current_level;
    SemaphoreHandle_t mutex;
    bool is_initialized;
} Logging;

extern Logging *logger;

extern int global_log_level;

// Function declarations
void log_init(void);
void set_log_level(LogLevel level);
void log_message(LogLevel level, const char *function, const uint8_t *data, uint16_t size);
void toggle_host_logging(const uint8_t *response, uint16_t response_size);
void handle_host_log(const uint8_t *payload, uint16_t payload_size);

extern void reset_Device_mcu();
extern void initiate_log();

#endif // LOG1_H
