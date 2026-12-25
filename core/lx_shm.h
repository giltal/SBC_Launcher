/* Memory lx-core and the app's process share: a ring per sound stream, and the state of pads, keys and mouse. */
#pragma once
#include "papp_abi.h"
#include <stdint.h>

#define LX_MAX_STREAMS  8
#define LX_MAX_RING     384000               /* frames: 2 s at 192 kHz */
#define LX_EVENTS       256                  /* a power of two */

/* -- one sound stream: made and sealed by lx-run, S16 stereo at the stream's own rate --
 * head and tail run freely. lx-core keeps its own tail and never believes this one. */
typedef struct {
	uint32_t head;                       /* app: frames written */
	uint32_t paused, gain;               /* app: gain 0..256 */
	uint32_t clear_at, clear_req;        /* app: drop everything before clear_at; done when clear_ack == clear_req */
	uint32_t pad0[11];
	uint32_t tail;                       /* core: frames consumed; a futex */
	uint32_t underruns, clear_ack, pad1;
	uint64_t played;
	uint32_t pad2[10];
	int16_t  pcm[][2];
} lx_ring_t;

/* -- input: made by lx-core, the app can only read it -- */
typedef struct {
	papp_gamepad_t  g;
	papp_joystick_t j;
	papp_motion_t   m;
	uint8_t         has_motion, has_rumble, reserved[2];
} lx_player_t;
typedef struct {
	lx_player_t p[PAPP_MAX_PLAYERS];
	uint8_t  key[32];                    /* bit = HID usage */
	uint16_t mods;
	uint8_t  keyboard, mouse, mouse_buttons, reserved[3];
	uint32_t clicks[8];                  /* counters and sums; a reader keeps what it saw last */
	uint32_t dx, dy, wheel, hwheel;
} lx_input_state_t;
typedef struct {
	uint32_t seq;                        /* odd while s changes */
	lx_input_state_t s;
	uint32_t ev_head;                    /* events ever written */
	papp_input_event_t ev[LX_EVENTS];
} lx_input_shm_t;
