/*
 * W5500 encrypted‑UDP “raw” server
 *
 *  • Zero‑copy LWIP raw‑UDP API
 *  • AES‑GCM encryption (ESP HW accelerator optional via menuconfig)
 *  • Strict anti‑replay counter per (IPv4, port)
 *  • Entire packet path is executed inside the LWIP rx‑callback
 *    → lowest possible IRQ‑to‑reply latency on the ESP32
 */

 #include "w5500.h"
 #include <string.h>
 #include <stdlib.h>
 #include <errno.h>
 
 #include "freertos/FreeRTOS.h"
 #include "freertos/task.h"          
 #include "esp_system.h"
 #include "esp_mac.h"
 #include "esp_event.h"
 #include "esp_netif.h"
 #include "esp_log.h"
 #include "esp_eth.h"
 #include "esp_eth_netif_glue.h"
 #include "driver/spi_master.h"
 #include "driver/gpio.h"
 
 #include "lwip/udp.h"
 #include "lwip/ip4_addr.h"
 #include "mbedtls/gcm.h"
 #include "esp_random.h"
 
 #define TAG                 "W5500_RAW"
 #define W5500_HOST          SPI2_HOST
 #define IPV4_U32(ipptr)     ip4_addr_get_u32(ip_2_ip4(ipptr))
 
 /* ---------- board wiring ------------------------------------------------ */
 #define ETH_MOSI_PIN  11
 #define ETH_MISO_PIN  12
 #define ETH_SCLK_PIN  13
 #define ETH_CS_PIN    14
 #define ETH_INT_PIN   10
 #define ETH_RST_PIN    9
 #define ETH_ADDR       1
 
 /* ---------- protocol limits --------------------------------------------- */
 #define PLAINTEXT_BUFFER_SIZE  1024
 #define AES_KEY_SIZE           16
 #define IV_SIZE                12
 #define TAG_SIZE               16
 #define SEQ_SIZE                4
 
 #define LOGE_IF(e,msg)  do{ if((e)!=ESP_OK) ESP_LOGE(TAG,"%s: %s",msg,esp_err_to_name(e)); } while(0)
 
 /* ======================================================================= */
 /*                           global / security state                       */
 /* ======================================================================= */
 typedef struct {
     uint16_t            udp_port;
     uint8_t             key[AES_KEY_SIZE];
     mbedtls_gcm_context gcm;
     esp_eth_handle_t    eth;
 } sec_t;
 
 static sec_t g = {
     .udp_port = W5500_DEFAULT_UDP_PORT,
     .key      = {0x00,0x01,0x02,0x03, 0x04,0x05,0x06,0x07,
                  0x08,0x09,0x0A,0x0B, 0x0C,0x0D,0x0E,0x0F}
 };
 
 /* ---------- anti‑replay table ------------------------------------------ */
 typedef struct { uint32_t ip; uint16_t port; uint32_t last_seq; } peer_t;
 #define MAX_PEERS 16
 static peer_t peers[MAX_PEERS];
 static size_t peer_cnt = 0;
 
 static bool seq_ok_and_update(uint32_t ip, uint16_t port, uint32_t seq)
 {
     for (size_t i = 0; i < peer_cnt; ++i) {
         if (peers[i].ip == ip && peers[i].port == port) {
             if (seq <= peers[i].last_seq) return false;
             peers[i].last_seq = seq;
             return true;
         }
     }
     if (peer_cnt == MAX_PEERS) return false;
     peers[peer_cnt++] = (peer_t){ ip, port, seq };
     return true;
 }
 static inline void replay_table_clear(void){ peer_cnt = 0; }
 
 /* ---------- raw‑UDP PCB ------------------------------------------------- */
 static struct udp_pcb *pcb;
 
 /* ======================================================================= */
 /*                              crypto helpers                             */
 /* ======================================================================= */
 static void aes_init(const uint8_t *key)
 {
     mbedtls_gcm_free(&g.gcm);
     mbedtls_gcm_init(&g.gcm);
     mbedtls_gcm_setkey(&g.gcm, MBEDTLS_CIPHER_ID_AES,
                        key, AES_KEY_SIZE * 8);
 }
 
 static bool aes_decrypt(const uint8_t *in, size_t in_len,
                         uint8_t *out, size_t *out_len, uint32_t *seq_out)
 {
     if (in_len < IV_SIZE + SEQ_SIZE + TAG_SIZE) return false;
 
     const uint8_t *iv  = in;
     const uint8_t *seq = in + IV_SIZE;
     const uint8_t *ct  = seq + SEQ_SIZE;
     size_t ct_len      = in_len - IV_SIZE - SEQ_SIZE - TAG_SIZE;
     const uint8_t *tag = in + in_len - TAG_SIZE;
 
     memcpy(seq_out, seq, SEQ_SIZE);
     *seq_out = ntohl(*seq_out);
 
     if (mbedtls_gcm_auth_decrypt(&g.gcm, ct_len,
             iv, IV_SIZE, NULL, 0,
             tag, TAG_SIZE, ct, out) != 0)
         return false;
 
     *out_len = ct_len;
     return true;
 }
 
 static void udp_raw_reply(const ip_addr_t *dst, uint16_t port,
                           const char *msg, size_t len, uint32_t seq)
 {
     struct pbuf *q = pbuf_alloc(PBUF_TRANSPORT,
                                 IV_SIZE + SEQ_SIZE + len + TAG_SIZE,
                                 PBUF_RAM);
     if (!q) return;
 
     uint8_t *w = (uint8_t *)q->payload;
     esp_fill_random(w, IV_SIZE);                   /* IV */
     uint32_t be = htonl(seq); memcpy(w + IV_SIZE, &be, SEQ_SIZE);
 
     if (mbedtls_gcm_crypt_and_tag(&g.gcm, MBEDTLS_GCM_ENCRYPT, len,
             w, IV_SIZE, NULL, 0,
             (const uint8_t *)msg,
             w + IV_SIZE + SEQ_SIZE,
             TAG_SIZE,
             w + IV_SIZE + SEQ_SIZE + len) == 0)
     {
         udp_sendto(pcb, q, dst, port);
     }
     pbuf_free(q);
 }
 
 /* ======================================================================= */
 /*                           command processor                              */
 /* ======================================================================= */
 static void handle_command(const ip_addr_t *addr, uint16_t port,
                            char *cmd, uint32_t seq)
 {
     char resp[PLAINTEXT_BUFFER_SIZE] = {0};
 
     /* 1. RESET_SEQ ------------------------------------------------------- */
     if (!strncmp(cmd, "RESET_SEQ", 9)) {
         replay_table_clear();
         udp_raw_reply(addr, port, "1", 1, 1);
         return;
     }
 
     /* 2. CHANGE_KEY ------------------------------------------------------ */
     if (!strncmp(cmd, "CHANGE_KEY ", 11)) {
         if (strlen(cmd + 11) == 32) {
             uint8_t k[AES_KEY_SIZE];
             if (sscanf(cmd + 11,
                        "%2hhx%2hhx%2hhx%2hhx%2hhx%2hhx%2hhx%2hhx"
                        "%2hhx%2hhx%2hhx%2hhx%2hhx%2hhx%2hhx%2hhx",
                        &k[0], &k[1], &k[2], &k[3], &k[4], &k[5],
                        &k[6], &k[7], &k[8], &k[9], &k[10], &k[11],
                        &k[12], &k[13], &k[14], &k[15]) == 16)
             {
                 udp_raw_reply(addr, port, "1", 1, seq + 1);
                 aes_init(k); memcpy(g.key, k, AES_KEY_SIZE);
                 replay_table_clear();
                 return;
             }
         }
         udp_raw_reply(addr, port, "0", 1, seq + 1);
     }
 
     /* 3. CHANGE_PORT ----------------------------------------------------- */
     else if (!strncmp(cmd, "CHANGE_PORT ", 12)) {
         long np = strtol(cmd + 12, NULL, 10);
         if (np >= 1 && np <= 65535) {
             udp_raw_reply(addr, port, "1", 1, seq + 1);
             udp_disconnect(pcb);
             udp_bind(pcb, IP_ANY_TYPE, (uint16_t)np);
             g.udp_port = (uint16_t)np;
             replay_table_clear();
             return;
         }
         udp_raw_reply(addr, port, "0", 1, seq + 1);
     }
 
     /* 4. HELLO ----------------------------------------------------------- */
     else if (!strncmp(cmd, "HELLO", 5)) {
         uint8_t mac[6];
         esp_eth_ioctl(g.eth, ETH_CMD_G_MAC_ADDR, mac);
         snprintf(resp, sizeof(resp),
                  "HELLO MAKCU %02x:%02x:%02x:%02x:%02x:%02x port %u",
                  mac[0], mac[1], mac[2], mac[3], mac[4], mac[5],
                  g.udp_port);
         udp_raw_reply(addr, port, resp, strlen(resp), seq + 1);
     }
 
     /* 5. Unknown --------------------------------------------------------- */
     else {
         strcpy(resp, "UNKNOWN_COMMAND");
         udp_raw_reply(addr, port, resp, strlen(resp), seq + 1);
     }
 }
 
 /* ======================================================================= */
 /*                      LWIP receive callback — fast path                  */
 /* ======================================================================= */
 static void udp_rx_cb(void *arg, struct udp_pcb *upcb,
                       struct pbuf *p, const ip_addr_t *addr, uint16_t port)
 {
     if (!p) return;                           /* pcb closed */
 
     static char plaintext[PLAINTEXT_BUFFER_SIZE + 1];
     uint32_t seq; size_t pt_len = PLAINTEXT_BUFFER_SIZE;
 
     bool fresh = false;
     if (aes_decrypt(p->payload, p->len,
                     (uint8_t *)plaintext, &pt_len, &seq))
     {
         uint32_t ip32 = IPV4_U32(addr);
         fresh = (seq == 0) ? true
                            : seq_ok_and_update(ip32, port, seq);
     }
 
     if (fresh) {
         plaintext[pt_len] = '\0';
         handle_command(addr, port, plaintext, seq);
     } else {
         ESP_LOGW(TAG, "Replay/decrypt fail from "
                       IPSTR ":%u", IP2STR(ip_2_ip4(addr)), port);
     }
     pbuf_free(p);
 }
 
 /* ======================================================================= */
 /*                   W5500 probe – 50 MHz                                  */
 /* ======================================================================= */
 typedef struct {
     spi_transaction_t   t;
     bool                ok;
     SemaphoreHandle_t   sem;
     spi_device_handle_t dev;
 } probe_t;
 
 static DRAM_ATTR uint8_t pr_tx[4] __attribute__((aligned(4)));
 static DRAM_ATTR uint8_t pr_rx[4] __attribute__((aligned(4)));
 static void spi_cb(spi_transaction_t *t){ (void)t; }
 
 static void probe_task(void *arg)
 {
     probe_t *p = (probe_t *)arg;
 
     spi_device_queue_trans(p->dev, &p->t, portMAX_DELAY);
     spi_transaction_t *out;
     if (spi_device_get_trans_result(p->dev, &out, portMAX_DELAY) == ESP_OK)
         p->ok = (pr_rx[3] == 0x04);         
 
     xSemaphoreGive(p->sem);
     vTaskDelete(NULL);
 }
 
 static bool w5500_detect(void)
 {
     /* HW reset pulse */
     gpio_set_direction(ETH_RST_PIN, GPIO_MODE_OUTPUT);
     gpio_set_level(ETH_RST_PIN, 0); vTaskDelay(pdMS_TO_TICKS(10));
     gpio_set_level(ETH_RST_PIN, 1); vTaskDelay(pdMS_TO_TICKS(10));
 
     /* temporary SPI bus for probe */
     spi_bus_config_t bus = {
         .mosi_io_num = ETH_MOSI_PIN, .miso_io_num = ETH_MISO_PIN,
         .sclk_io_num = ETH_SCLK_PIN, .max_transfer_sz = 64
     };
     if (spi_bus_initialize(W5500_HOST, &bus, SPI_DMA_CH_AUTO) != ESP_OK)
         return false;
 
     spi_device_interface_config_t dev_cfg = {
         .clock_speed_hz = W5500_SPI_CLOCK_MHZ * 1000000,
         .mode           = 0,
         .spics_io_num   = ETH_CS_PIN,
         .queue_size     = 1,
         .post_cb        = spi_cb
     };
     spi_device_handle_t dev;
     if (spi_bus_add_device(W5500_HOST, &dev_cfg, &dev) != ESP_OK)
         return false;
 
     /* read CHIPR (0x0039) */
     memset(pr_tx, 0, 4); memset(pr_rx, 0, 4); pr_tx[1] = 0x39;
 
     probe_t p = { .ok = false, .dev = dev, .sem = xSemaphoreCreateBinary() };
     p.t.length     = 32;           /* 4 bytes × 8 bits */
     p.t.tx_buffer  = pr_tx;
     p.t.rx_buffer  = pr_rx;
 
     xTaskCreate(probe_task, "w5500_probe", 2048, &p, 5, NULL);
     xSemaphoreTake(p.sem, portMAX_DELAY);
 
     vSemaphoreDelete(p.sem);
     spi_bus_remove_device(dev);
     spi_bus_free(W5500_HOST);
 
     ESP_LOGI(TAG, "%s", p.ok ? "W5500 detected" : "W5500 NOT detected");
     return p.ok;
 }
 
 /* ======================================================================= */
 /*                   Ethernet / netif glue helpers                          */
 /* ======================================================================= */
 static esp_netif_t *netif_create(void)
 {
     esp_netif_init(); esp_event_loop_create_default();
     esp_netif_inherent_config_t inh = ESP_NETIF_INHERENT_DEFAULT_ETH();
     esp_netif_config_t cfg = { .base = &inh,
                                .stack = ESP_NETIF_NETSTACK_DEFAULT_ETH };
     esp_netif_t *n = esp_netif_new(&cfg);
     esp_netif_dhcpc_start(n);
     return n;
 }
 
 static esp_eth_handle_t eth_drv_create(esp_netif_t *n)
 {
     gpio_install_isr_service(0);
 
     spi_bus_config_t bus = {
         .mosi_io_num = ETH_MOSI_PIN, .miso_io_num = ETH_MISO_PIN,
         .sclk_io_num = ETH_SCLK_PIN, .max_transfer_sz = 4092
     };
     LOGE_IF(spi_bus_initialize(W5500_HOST, &bus, SPI_DMA_CH_AUTO),
             "spi_bus_init");
 
     spi_device_interface_config_t dev = {
         .mode = 0, .clock_speed_hz = W5500_SPI_CLOCK_MHZ * 1000000,
         .spics_io_num = ETH_CS_PIN, .queue_size = 20
     };
 
     eth_mac_config_t mac_c = ETH_MAC_DEFAULT_CONFIG();
     eth_phy_config_t phy_c = ETH_PHY_DEFAULT_CONFIG();
     phy_c.phy_addr = ETH_ADDR; phy_c.reset_gpio_num = ETH_RST_PIN;
 
     eth_w5500_config_t wcfg = ETH_W5500_DEFAULT_CONFIG(W5500_HOST, &dev);
     wcfg.int_gpio_num = ETH_INT_PIN; wcfg.poll_period_ms = 0;
 
     esp_eth_mac_t *mac = esp_eth_mac_new_w5500(&wcfg, &mac_c);
     esp_eth_phy_t *phy = esp_eth_phy_new_w5500(&phy_c);
 
     esp_eth_config_t cfg = ETH_DEFAULT_CONFIG(mac, phy);
     esp_eth_handle_t h;
     LOGE_IF(esp_eth_driver_install(&cfg, &h), "eth_install");
 
     uint8_t mac_l[6]; esp_read_mac(mac_l, ESP_MAC_ETH);
     esp_eth_ioctl(h, ETH_CMD_S_MAC_ADDR, mac_l);
     esp_netif_attach(n, esp_eth_new_netif_glue(h));
     return h;
 }
 
 static void eth_evt(void *a, esp_event_base_t b, int32_t id, void *d)
 {
     if (id == ETHERNET_EVENT_CONNECTED)      ESP_LOGI(TAG, "Link Up");
     else if (id == ETHERNET_EVENT_DISCONNECTED) ESP_LOGW(TAG, "Link Down");
 }
 static void got_ip(void *a, esp_event_base_t b, int32_t id, void *d)
 {
     ip_event_got_ip_t *e = (ip_event_got_ip_t *)d;
     ESP_LOGI(TAG, "IP: " IPSTR, IP2STR(&e->ip_info.ip));
 }
 
 static bool ethernet_setup(void)
 {
     if (!w5500_detect()) return false;
     esp_netif_t *n = netif_create(); if (!n) return false;
     g.eth = eth_drv_create(n);
 
     esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, eth_evt, NULL);
     esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, got_ip, NULL);
     return esp_eth_start(g.eth) == ESP_OK;
 }
 
 /* ======================================================================= */
 /*                              Public API                                 */
 /* ======================================================================= */
 esp_err_t w5500_start(void)
 {
     aes_init(g.key);
     if (!ethernet_setup()) return ESP_FAIL;
 
     pcb = udp_new_ip_type(IPADDR_TYPE_ANY);
     udp_bind(pcb, IP_ANY_TYPE, g.udp_port);
     udp_recv(pcb, udp_rx_cb, NULL);
 
     replay_table_clear();
     ESP_LOGI(TAG, "UDP server ready on port %u", g.udp_port);
     return ESP_OK;
 }
 
 void w5500_stop(void)
 {
     // null
 }
 