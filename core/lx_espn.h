/* lx-espnow <-> lx-run: one SOCK_SEQPACKET packet per message, the head and then the data. lx-espnow trusts nothing in it. */
#pragma once
#include <stdint.h>

enum {                               /* from the app's side */
	ESPN_INFO = 1,               /* answered by ESPN_INFO */
	ESPN_START,                  /* channel 1..13, 0 = any. Answered by ESPN_INFO, once it is on */
	ESPN_STOP,                   /* answered by ESPN_INFO */
	ESPN_ONLY,                   /* ok: 1 = off the Wi-Fi network, for as long as the app runs. Answered by ESPN_INFO */
	ESPN_SEND,                   /* id, mac, data. Answered by ESPN_SENT */
	/* from lx-espnow */
	ESPN_RX,                     /* mac, all, rssi, channel, data */
	ESPN_SENT,                   /* id, mac, ok: PAPP_ESPN_SENT_* */
};
typedef struct {
	uint8_t  type, ok, channel, joined, started, all;      /* ok, in INFO: 0 = there is no ESP-NOW here, 1 = done, 2 = the radio refused */
	uint8_t  mac[6];
	int8_t   rssi;
	uint8_t  only;
	uint16_t len;                /* of the data that follows */
	uint32_t id;                 /* in INFO: the largest packet, 0 = PAPP_ESPN_MAX_LEN */
} espn_msg_t;
