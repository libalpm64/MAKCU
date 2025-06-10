#include "uart_protocol.h"
#include "esp_log.h"
#include "storage.h"

extern void storage_init(void);

void app_main(void)
{
    led_init();
    storage_init();
    uart_protocol_init();
    usbh_initialize(0, ESP_USBH_BASE);


}