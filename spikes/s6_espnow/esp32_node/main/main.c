/* The other side for spike S6, for any ESP32 with Wi-Fi. Speaks what the P4's espnow_test speaks:
 *  - once a second a packet to all, and one straight to every board it has heard (so it shows which of the two arrive);
 *  - "P..." comes back as "R..." to its sender, "H" as "R" to all and to its sender.
 * Everything is on the serial monitor. Channel: CONFIG below. */
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_now.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs_flash.h"

#define CHANNEL 1

typedef struct { uint8_t mac[6]; bool all; int8_t rssi; int len; uint8_t d[ESP_NOW_MAX_DATA_LEN_V2]; } pkt_t;
static const uint8_t ALL[6] = { 255, 255, 255, 255, 255, 255 };
static QueueHandle_t q;
static uint8_t heard[8][6];
static int nheard;
static volatile unsigned ok, noack;

static void on_recv(const esp_now_recv_info_t *i, const uint8_t *d, int len)
{
    static pkt_t p;                              /* always called from the Wi-Fi task */
    memcpy(p.mac, i->src_addr, 6);
    p.all = !memcmp(i->des_addr, ALL, 6);
    p.rssi = i->rx_ctrl->rssi;
    p.len = len;
    memcpy(p.d, d, len);
    xQueueSend(q, &p, 0);
}
static void on_sent(const esp_now_send_info_t *i, esp_now_send_status_t s)
{
    if (memcmp(i->des_addr, ALL, 6)) { if (s == ESP_NOW_SEND_SUCCESS) ok++; else noack++; }
}
static void peer(const uint8_t *mac)
{
    esp_now_peer_info_t p = { .channel = 0, .ifidx = WIFI_IF_STA };
    memcpy(p.peer_addr, mac, 6);
    if (!esp_now_is_peer_exist(mac)) ESP_ERROR_CHECK_WITHOUT_ABORT(esp_now_add_peer(&p));
}

void app_main(void)
{
    static pkt_t p;
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    uint8_t mac[6];
    unsigned n = 0;
    char m[48];
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    ESP_ERROR_CHECK(esp_wifi_set_channel(CHANNEL, WIFI_SECOND_CHAN_NONE));
    q = xQueueCreate(8, sizeof(pkt_t));
    ESP_ERROR_CHECK(esp_now_init());
    ESP_ERROR_CHECK(esp_now_register_recv_cb(on_recv));
    ESP_ERROR_CHECK(esp_now_register_send_cb(on_sent));
    peer(ALL);
    esp_wifi_get_mac(WIFI_IF_STA, mac);
    printf("ESP-NOW node, address " MACSTR ", channel %d\n", MAC2STR(mac), CHANNEL);
    TickType_t next = xTaskGetTickCount();
    for (;;) {
        TickType_t now = xTaskGetTickCount();
        if ((int32_t)(now - next) >= 0) {
            next = now + pdMS_TO_TICKS(1000);
            int k = snprintf(m, sizeof m, "node to all %u", ++n);
            esp_now_send(ALL, (uint8_t *)m, k);
            for (int i = 0; i < nheard; i++) {
                k = snprintf(m, sizeof m, "node to you %u", n);
                esp_now_send(heard[i], (uint8_t *)m, k);
            }
            if (n % 10 == 0) printf("sent to one address: %u acknowledged, %u not\n", ok, noack);
            continue;
        }
        if (!xQueueReceive(q, &p, next - now)) continue;
        int i = 0;
        while (i < nheard && memcmp(heard[i], p.mac, 6)) i++;
        if (i == nheard && nheard < 8) { memcpy(heard[nheard++], p.mac, 6); peer(p.mac); }
        if (p.len < 1) continue;
        if (p.d[0] == 'P' && i < 8) { p.d[0] = 'R'; esp_now_send(p.mac, p.d, p.len); continue; }
        printf(MACSTR " %s %d dBm %d bytes \"%.*s\"\n", MAC2STR(p.mac), p.all ? "to all" : "to us", p.rssi, p.len, p.len > 40 ? 40 : p.len, p.d);
        if (p.d[0] == 'H' && p.len == 1) { esp_now_send(ALL, (uint8_t *)"R", 1); if (i < 8) esp_now_send(p.mac, (uint8_t *)"R", 1); }
    }
}
