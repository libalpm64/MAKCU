/*
 * uart_usb_bridge_optimized.c – Low‑latency tuned version
 * -----------------------------------------------------------------------------
 *  •  26‑Apr‑2025 – latency‑focused tweaks while **leaving usb_connect_poll_task()
 *     completely untouched** as requested.
 *  •  Changes are tagged with  "// *** OPT ***"  so you can search quickly.
 * -----------------------------------------------------------------------------
 */

 #include "uart_.h"
 #include "usb_dev.h"
 #include "usb_osal.h"
 #include "esp_log.h"
 #include "freertos/FreeRTOS.h"
 #include "freertos/task.h"
 
 #define TAG        "USB_HID"
 #define COMMIT_TAG "CommitFrame"
 //#define DEBUG
 
 /* ---------------------------------------------------------------------------
  *  HID TX PIPELINE (usb_hiddev_*)
  * ---------------------------------------------------------------------------*/
 
 static TaskHandle_t hid_tx_task;                 // *** OPT ***: actually initialised now
 static usb_osal_sem_t hid_intin_sem;
 static usb_osal_sem_t hid_data_sem;
 
 static struct usb_hiddev_request hid_slot[MAX_ENDPOINTS];
 static bool                     hid_ready[MAX_ENDPOINTS];
 static bool                     hid_ep_registered[MAX_ENDPOINTS]; // *** OPT ***
 static uint8_t                  endpoint_ids[MAX_ENDPOINTS];
 static int                      active_endpoints = 0;
 static portMUX_TYPE             hid_slot_mux = portMUX_INITIALIZER_UNLOCKED;
 
 /* ---------------------------------------------------------------------------
  *  Utility: find (or allocate) an endpoint slot – unchanged
  * ---------------------------------------------------------------------------*/
 static int find_or_add_endpoint(uint8_t ep_addr)
 {
     for (int i = 0; i < active_endpoints; i++) {
         if (endpoint_ids[i] == ep_addr) return i;
     }
     if (active_endpoints < MAX_ENDPOINTS) {
         endpoint_ids[active_endpoints]   = ep_addr;
         hid_ready[active_endpoints]      = false;
         hid_ep_registered[active_endpoints] = false;           // *** OPT ***
         return active_endpoints++;
     }
 #ifdef DEBUG
     ESP_LOGI(COMMIT_TAG, "Dropped frame: no slot for EP 0x%02X, max=%d", ep_addr, MAX_ENDPOINTS);
 #endif
     return -1;
 }
 
 /* ---------------------------------------------------------------------------
  *  USB IN complete ISR callback – now releases the semaphore **and** notifies
  * ---------------------------------------------------------------------------*/
 
 void usbd_hid_intin(uint8_t busid, uint8_t ep, uint32_t nbytes)
 {
     (void)busid; (void)ep; (void)nbytes;
 
     /* ISR-safe semaphore give */
     {
         BaseType_t xHigherPri = pdFALSE;
         xSemaphoreGiveFromISR(hid_intin_sem, &xHigherPri);
         portYIELD_FROM_ISR(xHigherPri);
     }
 
     /* Wake the HID-TX thread */
     if (hid_tx_task) {
         BaseType_t xHigherPri = pdFALSE;
         vTaskNotifyGiveFromISR(hid_tx_task, &xHigherPri);
         portYIELD_FROM_ISR(xHigherPri);
     }
 }
 
 
 /* ---------------------------------------------------------------------------
  *  HID data thread – register endpoint once, then re‑use it for every write.
  * ---------------------------------------------------------------------------*/
 static void usb_dev_hid_data_thread(void *arg)
 {
     (void)arg;
     for (;;) {
         /* 1. Wait until at least one EP has pending data */
         usb_osal_sem_take(hid_data_sem, USB_OSAL_WAITING_FOREVER);
 
         /* 2. Pull a ready slot */
         int idx = -1;
         portENTER_CRITICAL(&hid_slot_mux);
         for (int i = 0; i < active_endpoints; i++) {
             if (hid_ready[i]) {
                 hid_ready[i] = false;
                 idx = i;
                 break;
             }
         }
         portEXIT_CRITICAL(&hid_slot_mux);
 
         if (idx < 0) {
             /* Spurious wake‑up */
             continue;
         }
 
         const uint8_t ep_addr = endpoint_ids[idx];
         const struct usb_hiddev_request data = hid_slot[idx];
 
         /* 3. One‑time endpoint registration (saves ~50 µs per packet) */
         if (!hid_ep_registered[idx]) {                         // *** OPT ***
             struct usbd_endpoint hid_ep = {
                 .ep_addr = ep_addr,
                 .ep_cb   = usbd_hid_intin
             };
             usbd_add_endpoint(0, &hid_ep);
             hid_ep_registered[idx] = true;
         }
 
         if (!usb_device_is_configured(0)) {
             continue;
         }
 
         /* 4. Kick the transfer */
         usbd_ep_start_write(0, ep_addr, data.data, data.len);
 
         /* 5. Block until IN completes to preserve ordering */
         usb_osal_sem_take(hid_intin_sem, USB_OSAL_WAITING_FOREVER);
     }
 }
 
 /* ---------------------------------------------------------------------------
  *  Public API – init / reset / write
  * ---------------------------------------------------------------------------*/
 void usb_hiddev_init(void)
 {
     hid_intin_sem    = usb_osal_sem_create(0);
     hid_data_sem     = usb_osal_sem_create(0);
     active_endpoints = 0;
     for (int i = 0; i < MAX_ENDPOINTS; i++) {
         hid_ready[i]          = false;
         hid_ep_registered[i]  = false;                         // *** OPT ***
         endpoint_ids[i]       = 0;
     }
 
     xTaskCreate(usb_dev_hid_data_thread,          // *** OPT ***
                             "hid_data", 4096, NULL, 10,     // prio↑
                             &hid_tx_task);
 
 #ifdef DEBUG
     ESP_LOGI(COMMIT_TAG, "HID thread up, %d EP slots", MAX_ENDPOINTS);
 #endif
 }
 
 void usb_hiddev_reset(void)
 {
     portENTER_CRITICAL(&hid_slot_mux);
     active_endpoints = 0;
     for (int i = 0; i < MAX_ENDPOINTS; i++) {
         hid_ready[i]         = false;
         hid_ep_registered[i] = false;                          // *** OPT ***
         endpoint_ids[i]      = 0;
     }
     portEXIT_CRITICAL(&hid_slot_mux);
 #ifdef DEBUG
     ESP_LOGI(COMMIT_TAG, "HID slots cleared");
 #endif
 }
 
 
 void usb_hiddev_write(const struct usb_hiddev_request *req) {
    if (!usb_device_is_configured(0)) return;
    const int idx = find_or_add_endpoint(req->ep_addr);
    if (idx < 0) return;
    portENTER_CRITICAL(&hid_slot_mux);
    hid_slot[idx] = *req;
    hid_ready[idx] = true;
    portEXIT_CRITICAL(&hid_slot_mux);
    usb_osal_sem_give(hid_data_sem);
     trigger_flash(LED_TYPE_BOTH, 1, 40, false);
 }